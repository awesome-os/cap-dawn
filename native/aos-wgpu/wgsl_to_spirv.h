/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * aos_wgsl — Pure strict ISO C11 WGSL -> SPIR-V 1.0 compiler (Phase 3a).
 * Zero LLVM, zero Rust, zero Python, zero external shader compiler.
 */
#ifndef AOS_WGSL_TO_SPIRV_H
#define AOS_WGSL_TO_SPIRV_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct aos_wgsl_result {
  int         ok;
  char        error[128];
  char        entry_point[64];
  uint32_t    workgroup_x;
  uint32_t    workgroup_y;
  uint32_t    workgroup_z;
  uint32_t    binding_group;
  uint32_t    binding_index;
  uint32_t    word_count;
} aos_wgsl_result;

/*
 * Compiles a core WGSL @compute shader into SPIR-V 1.0 words.
 * Returns 0 on success (words written to out_words, length in res->word_count).
 */
int aos_wgsl_compile_to_spirv(const char *src,
                              uint32_t *out_words,
                              size_t out_cap_words,
                              aos_wgsl_result *res);

#ifdef __cplusplus
}
#endif

#endif /* AOS_WGSL_TO_SPIRV_H */
