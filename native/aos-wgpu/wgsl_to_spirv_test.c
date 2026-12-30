/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Pure strict ISO C11 smoke test for aos_wgsl_compile_to_spirv().
 * Compiles a WGSL @compute shader to SPIR-V 1.0 in memory and verifies
 * header magic, version, bound, entry point, and workgroup metadata.
 */

#include "wgsl_to_spirv.h"

#include <stdio.h>
#include <string.h>

static int test_shader(const char *label,
                       const char *wgsl,
                       const char *expected_entry,
                       uint32_t exp_wg_x) {
  uint32_t words[512];
  aos_wgsl_result res;
  if (aos_wgsl_compile_to_spirv(wgsl, words, 512u, &res) != 0) {
    fprintf(stderr, "FAIL [%s]: %s\n", label, res.error);
    return 1;
  }
  if (!res.ok || words[0] != 0x07230203u || words[1] != 0x00010000u ||
      words[3] < 24u || res.word_count < 40u ||
      strcmp(res.entry_point, expected_entry) != 0 ||
      res.workgroup_x != exp_wg_x) {
    fprintf(stderr, "FAIL [%s]: invalid SPIR-V header/metadata\n", label);
    return 1;
  }
  printf("PASS [%s]: entry=%s wg=%ux%ux%u group=%u binding=%u words=%u bytes=%u bound=%u\n",
         label, res.entry_point, res.workgroup_x, res.workgroup_y, res.workgroup_z,
         res.binding_group, res.binding_index, res.word_count,
         res.word_count * 4u, words[3]);
  return 0;
}

int main(void) {
  const char *s_double =
      "@group(0) @binding(0) var<storage, read_write> data: array<f32>;\n"
      "@compute @workgroup_size(64)\n"
      "fn main(@builtin(global_invocation_id) gid: vec3<u32>) {\n"
      "  let x = data[gid.x];\n"
      "  data[gid.x] = x + x;\n"
      "}\n";

  const char *s_affine =
      "// Affine transform kernel\n"
      "@group(0) @binding(0) var<storage, read_write> buf: array<f32>;\n"
      "@compute @workgroup_size(128, 1, 1)\n"
      "fn affine(@builtin(global_invocation_id) id: vec3<u32>) {\n"
      "  let v = buf[id.x];\n"
      "  buf[id.x] = (v * 2.5f) - 1.0f;\n"
      "}\n";

  int rc = 0;
  rc |= test_shader("hello-double", s_double, "main", 64u);
  rc |= test_shader("affine-f32", s_affine, "affine", 128u);
  if (rc == 0) {
    printf("{\"schema\":\"awesome-os/aos-wgsl-smoke/v1\",\"passed\":2,\"failed\":0,\"zeroLlvm\":true,\"zeroRust\":true}\n");
  }
  return rc;
}
