/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * aos_wgsl — Pure strict ISO C11 WGSL -> SPIR-V 1.0 compiler (Phase 3a).
 * Supports core @compute storage-buffer kernels:
 *   @group(G) @binding(B) var<storage, read_write> NAME: array<f32>;
 *   @compute @workgroup_size(X[, Y[, Z]])
 *   fn ENTRY(@builtin(global_invocation_id) GID: vec3<u32>) {
 *     let v = NAME[GID.x];
 *     NAME[GID.x] = <f32-expr with +, -, *, /, parens, literals, v, NAME[GID.x]>;
 *   }
 */

#include "wgsl_to_spirv.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --- Lexer --- */

typedef enum TokKind {
  TOK_EOF = 0,
  TOK_IDENT,
  TOK_INT,
  TOK_FLOAT,
  TOK_AT,
  TOK_LPAREN,
  TOK_RPAREN,
  TOK_LBRACE,
  TOK_RBRACE,
  TOK_LBRACK,
  TOK_RBRACK,
  TOK_LANGLE,
  TOK_RANGLE,
  TOK_COLON,
  TOK_SEMI,
  TOK_COMMA,
  TOK_DOT,
  TOK_EQ,
  TOK_PLUS,
  TOK_MINUS,
  TOK_STAR,
  TOK_SLASH
} TokKind;

typedef struct Tok {
  TokKind  kind;
  char     text[64];
  uint32_t uval;
  float    fval;
} Tok;

typedef struct Lexer {
  const char *p;
  Tok         cur;
} Lexer;

static void lex_skip_ws(Lexer *l) {
  for (;;) {
    while (*l->p && isspace((unsigned char)*l->p)) l->p++;
    if (l->p[0] == '/' && l->p[1] == '/') {
      while (*l->p && *l->p != '\n') l->p++;
      continue;
    }
    if (l->p[0] == '/' && l->p[1] == '*') {
      l->p += 2;
      while (*l->p && !(l->p[0] == '*' && l->p[1] == '/')) l->p++;
      if (*l->p) l->p += 2;
      continue;
    }
    break;
  }
}

static void lex_next(Lexer *l) {
  lex_skip_ws(l);
  Tok t;
  memset(&t, 0, sizeof(t));

  if (*l->p == '\0') { t.kind = TOK_EOF; l->cur = t; return; }

  char c = *l->p;
  if (isalpha((unsigned char)c) || c == '_') {
    size_t n = 0;
    while (*l->p && (isalnum((unsigned char)*l->p) || *l->p == '_')) {
      if (n < sizeof(t.text) - 1u) t.text[n++] = *l->p;
      l->p++;
    }
    t.kind = TOK_IDENT;
    l->cur = t;
    return;
  }
  if (isdigit((unsigned char)c)) {
    const char *start = l->p;
    int is_flt = 0;
    while (*l->p && isdigit((unsigned char)*l->p)) l->p++;
    if (*l->p == '.' && isdigit((unsigned char)l->p[1])) {
      is_flt = 1;
      l->p++;
      while (*l->p && isdigit((unsigned char)*l->p)) l->p++;
    }
    size_t len = (size_t)(l->p - start);
    if (len >= sizeof(t.text)) len = sizeof(t.text) - 1u;
    memcpy(t.text, start, len);
    if (*l->p == 'f' || *l->p == 'u' || *l->p == 'i') {
      if (*l->p == 'f') is_flt = 1;
      l->p++;
    }
    if (is_flt) {
      t.kind = TOK_FLOAT;
      t.fval = (float)strtod(t.text, NULL);
    } else {
      t.kind = TOK_INT;
      t.uval = (uint32_t)strtoul(t.text, NULL, 10);
    }
    l->cur = t;
    return;
  }

  l->p++;
  switch (c) {
    case '@': t.kind = TOK_AT; break;
    case '(': t.kind = TOK_LPAREN; break;
    case ')': t.kind = TOK_RPAREN; break;
    case '{': t.kind = TOK_LBRACE; break;
    case '}': t.kind = TOK_RBRACE; break;
    case '[': t.kind = TOK_LBRACK; break;
    case ']': t.kind = TOK_RBRACK; break;
    case '<': t.kind = TOK_LANGLE; break;
    case '>': t.kind = TOK_RANGLE; break;
    case ':': t.kind = TOK_COLON; break;
    case ';': t.kind = TOK_SEMI; break;
    case ',': t.kind = TOK_COMMA; break;
    case '.': t.kind = TOK_DOT; break;
    case '=': t.kind = TOK_EQ; break;
    case '+': t.kind = TOK_PLUS; break;
    case '-': t.kind = TOK_MINUS; break;
    case '*': t.kind = TOK_STAR; break;
    case '/': t.kind = TOK_SLASH; break;
    default:  t.kind = TOK_EOF; break;
  }
  l->cur = t;
}

static int lex_is_ident(const Lexer *l, const char *s) {
  return l->cur.kind == TOK_IDENT && strcmp(l->cur.text, s) == 0;
}

/* --- Minimal AST for expression -> SPIR-V SSA --- */

typedef enum ExprKind {
  EX_LIT = 0,
  EX_BUF_LOAD,
  EX_LET_REF,
  EX_ADD,
  EX_SUB,
  EX_MUL,
  EX_DIV,
  EX_NEG
} ExprKind;

typedef struct Expr {
  ExprKind kind;
  float    fval;
  uint32_t let_idx;
  int      lhs;
  int      rhs;
} Expr;

#define MAX_EXPRS 64
#define MAX_LETS  16

typedef struct LetBind {
  char name[64];
  int  expr_id;
} LetBind;

typedef struct Compiler {
  Lexer   lex;
  char    err[128];
  char    buf_name[64];
  char    entry_name[64];
  char    gid_name[64];
  uint32_t group;
  uint32_t binding;
  uint32_t wg_x, wg_y, wg_z;
  Expr    exprs[MAX_EXPRS];
  int     expr_count;
  LetBind lets[MAX_LETS];
  int     let_count;
  int     store_expr;
  uint32_t gid_component; /* 0=x, 1=y, 2=z */
} Compiler;

static int fail(Compiler *c, const char *msg) {
  if (!c->err[0]) {
    snprintf(c->err, sizeof(c->err), "%s", msg);
  }
  return -1;
}

static int new_expr(Compiler *c, Expr e) {
  if (c->expr_count >= MAX_EXPRS) return fail(c, "expr-pool-full");
  int id = c->expr_count++;
  c->exprs[id] = e;
  return id;
}

static int expect(Compiler *c, TokKind k, const char *msg) {
  if (c->lex.cur.kind != k) return fail(c, msg);
  lex_next(&c->lex);
  return 0;
}

static int parse_expr(Compiler *c);

static int parse_primary(Compiler *c) {
  if (c->lex.cur.kind == TOK_MINUS) {
    lex_next(&c->lex);
    int inner = parse_primary(c);
    if (inner < 0) return -1;
    Expr e = { .kind = EX_NEG, .lhs = inner, .rhs = -1 };
    return new_expr(c, e);
  }
  if (c->lex.cur.kind == TOK_FLOAT) {
    Expr e = { .kind = EX_LIT, .fval = c->lex.cur.fval, .lhs = -1, .rhs = -1 };
    lex_next(&c->lex);
    return new_expr(c, e);
  }
  if (c->lex.cur.kind == TOK_INT) {
    Expr e = { .kind = EX_LIT, .fval = (float)c->lex.cur.uval, .lhs = -1, .rhs = -1 };
    lex_next(&c->lex);
    return new_expr(c, e);
  }
  if (c->lex.cur.kind == TOK_LPAREN) {
    lex_next(&c->lex);
    int inner = parse_expr(c);
    if (inner < 0) return -1;
    if (expect(c, TOK_RPAREN, "expected ')'") < 0) return -1;
    return inner;
  }
  if (c->lex.cur.kind == TOK_IDENT) {
    char name[64];
    memcpy(name, c->lex.cur.text, sizeof(name));
    lex_next(&c->lex);
    if (strcmp(name, c->buf_name) == 0 && c->lex.cur.kind == TOK_LBRACK) {
      lex_next(&c->lex);
      /* Expect gid.x / gid.y / gid.z */
      if (!lex_is_ident(&c->lex, c->gid_name)) return fail(c, "expected gid index");
      lex_next(&c->lex);
      if (expect(c, TOK_DOT, "expected '.' in gid swizzle") < 0) return -1;
      if (lex_is_ident(&c->lex, "x")) c->gid_component = 0u;
      else if (lex_is_ident(&c->lex, "y")) c->gid_component = 1u;
      else if (lex_is_ident(&c->lex, "z")) c->gid_component = 2u;
      else return fail(c, "unsupported gid component");
      lex_next(&c->lex);
      if (expect(c, TOK_RBRACK, "expected ']'") < 0) return -1;
      Expr e = { .kind = EX_BUF_LOAD, .lhs = -1, .rhs = -1 };
      return new_expr(c, e);
    }
    for (int i = 0; i < c->let_count; i++) {
      if (strcmp(name, c->lets[i].name) == 0) {
        Expr e = { .kind = EX_LET_REF, .let_idx = (uint32_t)i, .lhs = -1, .rhs = -1 };
        return new_expr(c, e);
      }
    }
    return fail(c, "unknown identifier in expr");
  }
  return fail(c, "unexpected token in expr");
}

static int parse_mul(Compiler *c) {
  int left = parse_primary(c);
  if (left < 0) return -1;
  while (c->lex.cur.kind == TOK_STAR || c->lex.cur.kind == TOK_SLASH) {
    ExprKind k = c->lex.cur.kind == TOK_STAR ? EX_MUL : EX_DIV;
    lex_next(&c->lex);
    int right = parse_primary(c);
    if (right < 0) return -1;
    Expr e = { .kind = k, .lhs = left, .rhs = right };
    left = new_expr(c, e);
    if (left < 0) return -1;
  }
  return left;
}

static int parse_expr(Compiler *c) {
  int left = parse_mul(c);
  if (left < 0) return -1;
  while (c->lex.cur.kind == TOK_PLUS || c->lex.cur.kind == TOK_MINUS) {
    ExprKind k = c->lex.cur.kind == TOK_PLUS ? EX_ADD : EX_SUB;
    lex_next(&c->lex);
    int right = parse_mul(c);
    if (right < 0) return -1;
    Expr e = { .kind = k, .lhs = left, .rhs = right };
    left = new_expr(c, e);
    if (left < 0) return -1;
  }
  return left;
}

static int parse_module(Compiler *c) {
  int got_buf = 0, got_fn = 0;
  c->wg_x = 1u; c->wg_y = 1u; c->wg_z = 1u;

  while (c->lex.cur.kind != TOK_EOF) {
    if (c->lex.cur.kind == TOK_AT) {
      lex_next(&c->lex);
      if (lex_is_ident(&c->lex, "group")) {
        lex_next(&c->lex);
        if (expect(c, TOK_LPAREN, "expected '(' after @group") < 0) return -1;
        if (c->lex.cur.kind != TOK_INT) return fail(c, "expected group int");
        c->group = c->lex.cur.uval;
        lex_next(&c->lex);
        if (expect(c, TOK_RPAREN, "expected ')' after @group") < 0) return -1;
        continue;
      }
      if (lex_is_ident(&c->lex, "binding")) {
        lex_next(&c->lex);
        if (expect(c, TOK_LPAREN, "expected '(' after @binding") < 0) return -1;
        if (c->lex.cur.kind != TOK_INT) return fail(c, "expected binding int");
        c->binding = c->lex.cur.uval;
        lex_next(&c->lex);
        if (expect(c, TOK_RPAREN, "expected ')' after @binding") < 0) return -1;
        continue;
      }
      if (lex_is_ident(&c->lex, "compute")) {
        lex_next(&c->lex);
        continue;
      }
      if (lex_is_ident(&c->lex, "workgroup_size")) {
        lex_next(&c->lex);
        if (expect(c, TOK_LPAREN, "expected '(' after @workgroup_size") < 0) return -1;
        if (c->lex.cur.kind != TOK_INT) return fail(c, "expected workgroup_size x");
        c->wg_x = c->lex.cur.uval; lex_next(&c->lex);
        if (c->lex.cur.kind == TOK_COMMA) {
          lex_next(&c->lex);
          if (c->lex.cur.kind != TOK_INT) return fail(c, "expected workgroup_size y");
          c->wg_y = c->lex.cur.uval; lex_next(&c->lex);
        }
        if (c->lex.cur.kind == TOK_COMMA) {
          lex_next(&c->lex);
          if (c->lex.cur.kind != TOK_INT) return fail(c, "expected workgroup_size z");
          c->wg_z = c->lex.cur.uval; lex_next(&c->lex);
        }
        if (expect(c, TOK_RPAREN, "expected ')' after @workgroup_size") < 0) return -1;
        continue;
      }
      return fail(c, "unsupported attribute");
    }

    if (lex_is_ident(&c->lex, "var")) {
      lex_next(&c->lex);
      if (expect(c, TOK_LANGLE, "expected '<' after var") < 0) return -1;
      if (!lex_is_ident(&c->lex, "storage")) return fail(c, "only var<storage> supported");
      lex_next(&c->lex);
      if (c->lex.cur.kind == TOK_COMMA) {
        lex_next(&c->lex);
        if (c->lex.cur.kind != TOK_IDENT) return fail(c, "expected access mode");
        lex_next(&c->lex);
      }
      if (expect(c, TOK_RANGLE, "expected '>' after var<storage>") < 0) return -1;
      if (c->lex.cur.kind != TOK_IDENT) return fail(c, "expected buffer name");
      memcpy(c->buf_name, c->lex.cur.text, sizeof(c->buf_name));
      lex_next(&c->lex);
      if (expect(c, TOK_COLON, "expected ':' after var name") < 0) return -1;
      if (!lex_is_ident(&c->lex, "array")) return fail(c, "only array<f32> supported");
      lex_next(&c->lex);
      if (expect(c, TOK_LANGLE, "expected '<' after array") < 0) return -1;
      if (!lex_is_ident(&c->lex, "f32")) return fail(c, "only array<f32> supported");
      lex_next(&c->lex);
      if (expect(c, TOK_RANGLE, "expected '>' after f32") < 0) return -1;
      if (expect(c, TOK_SEMI, "expected ';' after var decl") < 0) return -1;
      got_buf = 1;
      continue;
    }

    if (lex_is_ident(&c->lex, "fn")) {
      lex_next(&c->lex);
      if (c->lex.cur.kind != TOK_IDENT) return fail(c, "expected fn name");
      memcpy(c->entry_name, c->lex.cur.text, sizeof(c->entry_name));
      lex_next(&c->lex);
      if (expect(c, TOK_LPAREN, "expected '(' after fn name") < 0) return -1;
      if (c->lex.cur.kind == TOK_AT) {
        lex_next(&c->lex);
        if (!lex_is_ident(&c->lex, "builtin")) return fail(c, "expected @builtin");
        lex_next(&c->lex);
        if (expect(c, TOK_LPAREN, "expected '(' after @builtin") < 0) return -1;
        if (!lex_is_ident(&c->lex, "global_invocation_id")) {
          return fail(c, "only global_invocation_id builtin supported");
        }
        lex_next(&c->lex);
        if (expect(c, TOK_RPAREN, "expected ')' after @builtin") < 0) return -1;
      }
      if (c->lex.cur.kind != TOK_IDENT) return fail(c, "expected gid param name");
      memcpy(c->gid_name, c->lex.cur.text, sizeof(c->gid_name));
      lex_next(&c->lex);
      if (expect(c, TOK_COLON, "expected ':' in param") < 0) return -1;
      /* Expect vec3<u32> */
      if (!lex_is_ident(&c->lex, "vec3")) return fail(c, "expected vec3<u32>");
      lex_next(&c->lex);
      if (expect(c, TOK_LANGLE, "expected '<' in vec3<u32>") < 0) return -1;
      if (!lex_is_ident(&c->lex, "u32")) return fail(c, "expected u32 in vec3<u32>");
      lex_next(&c->lex);
      if (expect(c, TOK_RANGLE, "expected '>' in vec3<u32>") < 0) return -1;
      if (expect(c, TOK_RPAREN, "expected ')' after params") < 0) return -1;
      if (expect(c, TOK_LBRACE, "expected '{' for fn body") < 0) return -1;

      while (c->lex.cur.kind != TOK_RBRACE && c->lex.cur.kind != TOK_EOF) {
        if (lex_is_ident(&c->lex, "let") || lex_is_ident(&c->lex, "const")) {
          lex_next(&c->lex);
          if (c->lex.cur.kind != TOK_IDENT) return fail(c, "expected let name");
          if (c->let_count >= MAX_LETS) return fail(c, "too many let bindings");
          LetBind lb;
          memset(&lb, 0, sizeof(lb));
          memcpy(lb.name, c->lex.cur.text, sizeof(lb.name));
          lex_next(&c->lex);
          if (expect(c, TOK_EQ, "expected '=' in let") < 0) return -1;
          lb.expr_id = parse_expr(c);
          if (lb.expr_id < 0) return -1;
          if (expect(c, TOK_SEMI, "expected ';' after let") < 0) return -1;
          c->lets[c->let_count++] = lb;
        } else if (lex_is_ident(&c->lex, c->buf_name)) {
          lex_next(&c->lex);
          if (expect(c, TOK_LBRACK, "expected '[' on store lhs") < 0) return -1;
          if (!lex_is_ident(&c->lex, c->gid_name)) return fail(c, "expected gid on store lhs");
          lex_next(&c->lex);
          if (expect(c, TOK_DOT, "expected '.' on store lhs") < 0) return -1;
          if (lex_is_ident(&c->lex, "x")) c->gid_component = 0u;
          else if (lex_is_ident(&c->lex, "y")) c->gid_component = 1u;
          else if (lex_is_ident(&c->lex, "z")) c->gid_component = 2u;
          else return fail(c, "unsupported store gid component");
          lex_next(&c->lex);
          if (expect(c, TOK_RBRACK, "expected ']' on store lhs") < 0) return -1;
          if (expect(c, TOK_EQ, "expected '=' on store") < 0) return -1;
          c->store_expr = parse_expr(c);
          if (c->store_expr < 0) return -1;
          if (expect(c, TOK_SEMI, "expected ';' after store") < 0) return -1;
        } else {
          return fail(c, "unsupported statement in fn body");
        }
      }
      if (expect(c, TOK_RBRACE, "expected '}' closing fn") < 0) return -1;
      got_fn = 1;
      continue;
    }

    return fail(c, "unexpected top-level token");
  }

  if (!got_buf) return fail(c, "missing storage buffer declaration");
  if (!got_fn) return fail(c, "missing compute entry point");
  if (c->store_expr < 0) return fail(c, "missing store statement");
  return 0;
}

/* --- SPIR-V 1.0 Emitter --- */

#define SPV_OP(wc, op) (((uint32_t)(wc) << 16u) | (uint32_t)(op))

typedef struct SpvWriter {
  uint32_t *words;
  size_t    cap;
  size_t    len;
  uint32_t  next_id;
  int       overflow;
} SpvWriter;

static void w_u32(SpvWriter *w, uint32_t v) {
  if (w->len < w->cap) w->words[w->len++] = v;
  else w->overflow = 1;
}

static uint32_t w_str_words(const char *s) {
  return (uint32_t)(strlen(s) / 4u + 1u);
}

static void w_str(SpvWriter *w, const char *s) {
  size_t n = strlen(s) + 1u; /* include NUL */
  size_t i = 0;
  while (i < n) {
    uint32_t word = 0u;
    for (size_t b = 0; b < 4u && i < n; b++, i++) {
      word |= ((uint32_t)(unsigned char)s[i]) << (b * 8u);
    }
    w_u32(w, word);
  }
}

typedef struct LitEntry {
  uint32_t bits;
  uint32_t id;
} LitEntry;

static uint32_t get_or_add_lit(LitEntry *lits, int *lit_count, uint32_t *next_id, float f) {
  uint32_t bits = 0u;
  memcpy(&bits, &f, sizeof(bits));
  for (int i = 0; i < *lit_count; i++) {
    if (lits[i].bits == bits) return lits[i].id;
  }
  uint32_t id = (*next_id)++;
  if (*lit_count < 64) {
    lits[*lit_count].bits = bits;
    lits[*lit_count].id = id;
    (*lit_count)++;
  }
  return id;
}

static uint32_t emit_expr(SpvWriter *w,
                          const Compiler *c,
                          int expr_id,
                          uint32_t id_f32,
                          uint32_t id_loaded_val,
                          const uint32_t *let_ids,
                          LitEntry *lits,
                          int lit_count) {
  const Expr *e = &c->exprs[expr_id];
  switch (e->kind) {
    case EX_LIT: {
      uint32_t bits = 0u;
      memcpy(&bits, &e->fval, sizeof(bits));
      for (int i = 0; i < lit_count; i++) {
        if (lits[i].bits == bits) return lits[i].id;
      }
      return 0u;
    }
    case EX_BUF_LOAD:
      return id_loaded_val;
    case EX_LET_REF:
      return let_ids[e->let_idx];
    case EX_NEG: {
      uint32_t inner = emit_expr(w, c, e->lhs, id_f32, id_loaded_val, let_ids, lits, lit_count);
      uint32_t res = w->next_id++;
      w_u32(w, SPV_OP(4, 127)); /* OpFNegate */
      w_u32(w, id_f32);
      w_u32(w, res);
      w_u32(w, inner);
      return res;
    }
    case EX_ADD:
    case EX_SUB:
    case EX_MUL:
    case EX_DIV: {
      uint32_t l = emit_expr(w, c, e->lhs, id_f32, id_loaded_val, let_ids, lits, lit_count);
      uint32_t r = emit_expr(w, c, e->rhs, id_f32, id_loaded_val, let_ids, lits, lit_count);
      uint32_t op =
          e->kind == EX_ADD ? 129u : /* OpFAdd */
          e->kind == EX_SUB ? 131u : /* OpFSub */
          e->kind == EX_MUL ? 133u : /* OpFMul */
                              136u;  /* OpFDiv */
      uint32_t res = w->next_id++;
      w_u32(w, SPV_OP(5, op));
      w_u32(w, id_f32);
      w_u32(w, res);
      w_u32(w, l);
      w_u32(w, r);
      return res;
    }
  }
  return 0u;
}

int aos_wgsl_compile_to_spirv(const char *src,
                              uint32_t *out_words,
                              size_t out_cap_words,
                              aos_wgsl_result *res) {
  memset(res, 0, sizeof(*res));
  if (!src || !out_words || out_cap_words < 64u) {
    snprintf(res->error, sizeof(res->error), "invalid-args");
    return -1;
  }

  Compiler c;
  memset(&c, 0, sizeof(c));
  c.store_expr = -1;
  c.lex.p = src;
  lex_next(&c.lex);

  if (parse_module(&c) < 0) {
    snprintf(res->error, sizeof(res->error), "%s", c.err[0] ? c.err : "parse-error");
    return -1;
  }

  /* Assign fixed core IDs */
  enum {
    ID_MAIN = 1, ID_GLSL450, ID_VOID, ID_FN_VOID, ID_F32, ID_U32, ID_I32,
    ID_VU3, ID_RT_F32, ID_BUF_ST, ID_PTR_BUF, ID_BUF_VAR, ID_PTR_IN_VU3,
    ID_GID_VAR, ID_PTR_IN_U32, ID_PTR_U_F32, ID_I32_0, ID_U32_COMP,
    ID_LABEL, ID_GID_COMP_PTR, ID_GID_COMP, ID_ELEM_PTR, ID_VAL,
    ID_FIRST_FREE
  };

  /* Pre-allocate literal constant IDs */
  LitEntry lits[64];
  int lit_count = 0;
  uint32_t next_id = ID_FIRST_FREE;
  for (int i = 0; i < c.expr_count; i++) {
    if (c.exprs[i].kind == EX_LIT) {
      get_or_add_lit(lits, &lit_count, &next_id, c.exprs[i].fval);
    }
  }

  SpvWriter w = { .words = out_words, .cap = out_cap_words, .len = 0, .next_id = next_id, .overflow = 0 };

  /* Header (bound patched at end) */
  w_u32(&w, 0x07230203u);
  w_u32(&w, 0x00010000u);
  w_u32(&w, 0x00000000u);
  w_u32(&w, 0u); /* bound placeholder */
  w_u32(&w, 0x00000000u);

  /* OpCapability Shader */
  w_u32(&w, SPV_OP(2, 17)); w_u32(&w, 1u);

  /* OpExtInstImport "GLSL.std.450" */
  w_u32(&w, SPV_OP(2u + w_str_words("GLSL.std.450"), 11));
  w_u32(&w, ID_GLSL450);
  w_str(&w, "GLSL.std.450");

  /* OpMemoryModel Logical GLSL450 */
  w_u32(&w, SPV_OP(3, 14)); w_u32(&w, 0u); w_u32(&w, 1u);

  /* OpEntryPoint GLCompute %main "<entry>" %gid */
  w_u32(&w, SPV_OP(4u + w_str_words(c.entry_name), 15));
  w_u32(&w, 5u);
  w_u32(&w, ID_MAIN);
  w_str(&w, c.entry_name);
  w_u32(&w, ID_GID_VAR);

  /* OpExecutionMode %main LocalSize X Y Z */
  w_u32(&w, SPV_OP(6, 16));
  w_u32(&w, ID_MAIN); w_u32(&w, 17u);
  w_u32(&w, c.wg_x); w_u32(&w, c.wg_y); w_u32(&w, c.wg_z);

  /* Decorations */
  w_u32(&w, SPV_OP(4, 71)); w_u32(&w, ID_RT_F32); w_u32(&w, 6u); w_u32(&w, 4u);            /* ArrayStride 4 */
  w_u32(&w, SPV_OP(5, 72)); w_u32(&w, ID_BUF_ST); w_u32(&w, 0u); w_u32(&w, 35u); w_u32(&w, 0u); /* Offset 0 */
  w_u32(&w, SPV_OP(3, 71)); w_u32(&w, ID_BUF_ST); w_u32(&w, 3u);                           /* BufferBlock */
  w_u32(&w, SPV_OP(4, 71)); w_u32(&w, ID_BUF_VAR); w_u32(&w, 34u); w_u32(&w, c.group);     /* DescriptorSet */
  w_u32(&w, SPV_OP(4, 71)); w_u32(&w, ID_BUF_VAR); w_u32(&w, 33u); w_u32(&w, c.binding);   /* Binding */
  w_u32(&w, SPV_OP(4, 71)); w_u32(&w, ID_GID_VAR); w_u32(&w, 11u); w_u32(&w, 28u);         /* GlobalInvocationId */

  /* Types & Variables */
  w_u32(&w, SPV_OP(2, 19)); w_u32(&w, ID_VOID);
  w_u32(&w, SPV_OP(3, 33)); w_u32(&w, ID_FN_VOID); w_u32(&w, ID_VOID);
  w_u32(&w, SPV_OP(3, 22)); w_u32(&w, ID_F32); w_u32(&w, 32u);
  w_u32(&w, SPV_OP(4, 21)); w_u32(&w, ID_U32); w_u32(&w, 32u); w_u32(&w, 0u);
  w_u32(&w, SPV_OP(4, 21)); w_u32(&w, ID_I32); w_u32(&w, 32u); w_u32(&w, 1u);
  w_u32(&w, SPV_OP(4, 23)); w_u32(&w, ID_VU3); w_u32(&w, ID_U32); w_u32(&w, 3u);
  w_u32(&w, SPV_OP(3, 29)); w_u32(&w, ID_RT_F32); w_u32(&w, ID_F32);
  w_u32(&w, SPV_OP(3, 30)); w_u32(&w, ID_BUF_ST); w_u32(&w, ID_RT_F32);
  w_u32(&w, SPV_OP(4, 32)); w_u32(&w, ID_PTR_BUF); w_u32(&w, 2u); w_u32(&w, ID_BUF_ST);
  w_u32(&w, SPV_OP(4, 59)); w_u32(&w, ID_PTR_BUF); w_u32(&w, ID_BUF_VAR); w_u32(&w, 2u);
  w_u32(&w, SPV_OP(4, 32)); w_u32(&w, ID_PTR_IN_VU3); w_u32(&w, 1u); w_u32(&w, ID_VU3);
  w_u32(&w, SPV_OP(4, 59)); w_u32(&w, ID_PTR_IN_VU3); w_u32(&w, ID_GID_VAR); w_u32(&w, 1u);
  w_u32(&w, SPV_OP(4, 32)); w_u32(&w, ID_PTR_IN_U32); w_u32(&w, 1u); w_u32(&w, ID_U32);
  w_u32(&w, SPV_OP(4, 32)); w_u32(&w, ID_PTR_U_F32); w_u32(&w, 2u); w_u32(&w, ID_F32);

  /* Constants */
  w_u32(&w, SPV_OP(4, 43)); w_u32(&w, ID_I32); w_u32(&w, ID_I32_0); w_u32(&w, 0u);
  w_u32(&w, SPV_OP(4, 43)); w_u32(&w, ID_U32); w_u32(&w, ID_U32_COMP); w_u32(&w, c.gid_component);
  for (int i = 0; i < lit_count; i++) {
    w_u32(&w, SPV_OP(4, 43)); w_u32(&w, ID_F32); w_u32(&w, lits[i].id); w_u32(&w, lits[i].bits);
  }

  /* Function body */
  w_u32(&w, SPV_OP(5, 54)); w_u32(&w, ID_VOID); w_u32(&w, ID_MAIN); w_u32(&w, 0u); w_u32(&w, ID_FN_VOID);
  w_u32(&w, SPV_OP(2, 248)); w_u32(&w, ID_LABEL);

  /* gid.<comp> */
  w_u32(&w, SPV_OP(5, 65)); w_u32(&w, ID_PTR_IN_U32); w_u32(&w, ID_GID_COMP_PTR); w_u32(&w, ID_GID_VAR); w_u32(&w, ID_U32_COMP);
  w_u32(&w, SPV_OP(4, 61)); w_u32(&w, ID_U32); w_u32(&w, ID_GID_COMP); w_u32(&w, ID_GID_COMP_PTR);

  /* &buf[gid.<comp>] and load */
  w_u32(&w, SPV_OP(6, 65)); w_u32(&w, ID_PTR_U_F32); w_u32(&w, ID_ELEM_PTR); w_u32(&w, ID_BUF_VAR); w_u32(&w, ID_I32_0); w_u32(&w, ID_GID_COMP);
  w_u32(&w, SPV_OP(4, 61)); w_u32(&w, ID_F32); w_u32(&w, ID_VAL); w_u32(&w, ID_ELEM_PTR);

  /* Evaluate let bindings */
  uint32_t let_ids[MAX_LETS];
  memset(let_ids, 0, sizeof(let_ids));
  for (int i = 0; i < c.let_count; i++) {
    let_ids[i] = emit_expr(&w, &c, c.lets[i].expr_id, ID_F32, ID_VAL, let_ids, lits, lit_count);
  }

  /* Evaluate store rhs and emit OpStore */
  uint32_t store_id = emit_expr(&w, &c, c.store_expr, ID_F32, ID_VAL, let_ids, lits, lit_count);
  w_u32(&w, SPV_OP(3, 62)); w_u32(&w, ID_ELEM_PTR); w_u32(&w, store_id);

  w_u32(&w, SPV_OP(1, 253)); /* OpReturn */
  w_u32(&w, SPV_OP(1, 56));  /* OpFunctionEnd */

  if (w.overflow) {
    snprintf(res->error, sizeof(res->error), "spirv-output-overflow");
    return -1;
  }

  /* Patch ID bound */
  out_words[3] = w.next_id;

  res->ok = 1;
  snprintf(res->entry_point, sizeof(res->entry_point), "%s", c.entry_name);
  res->workgroup_x = c.wg_x;
  res->workgroup_y = c.wg_y;
  res->workgroup_z = c.wg_z;
  res->binding_group = c.group;
  res->binding_index = c.binding;
  res->word_count = (uint32_t)w.len;
  return 0;
}
