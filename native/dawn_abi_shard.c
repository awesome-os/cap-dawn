/**
 * @file native/dawn_abi_shard.c
 * @description Freestanding C11 ELF64 shared-library ABI shard for
 * io.github.awesome-os.cap-dawn (schemaVersion 1).
 *
 * Exports deterministic C ABI entrypoints matching manifest.json:
 *   - awesome_dawn_abi_version()
 *   - awesome_dawn_select_backend(mask)
 *   - awesome_dawn_align_buffer(bytes)
 */
#include <stdint.h>

#if defined(_WIN32)
#define AWESOME_DAWN_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#define AWESOME_DAWN_EXPORT __attribute__((visibility("default")))
#else
#define AWESOME_DAWN_EXPORT
#endif

/** Matches manifest.json schemaVersion (1) and native-abi isolation. */
#define AWESOME_DAWN_ABI_VERSION 1u

/** WebGPU/Dawn backend preference bitmask (ordered by priority). */
#define AWESOME_DAWN_BACKEND_VULKAN  (1u << 0u)
#define AWESOME_DAWN_BACKEND_WAYLAND (1u << 1u)
#define AWESOME_DAWN_BACKEND_METAL   (1u << 2u)
#define AWESOME_DAWN_BACKEND_D3D12   (1u << 3u)
#define AWESOME_DAWN_BACKEND_NULL    (1u << 4u)

/** Mandatory WebGPU uniform/storage buffer alignment (256 bytes). */
#define AWESOME_DAWN_BUFFER_ALIGN 256ull

AWESOME_DAWN_EXPORT uint32_t awesome_dawn_abi_version(void) {
  return AWESOME_DAWN_ABI_VERSION;
}

/**
 * Selects the highest-priority WebGPU/Dawn backend bit present in `mask`.
 * Prefers Vulkan > Wayland > Metal > D3D12 > Null, returning 0 if unsupported.
 */
AWESOME_DAWN_EXPORT uint32_t awesome_dawn_select_backend(uint32_t mask) {
  if ((mask & AWESOME_DAWN_BACKEND_VULKAN) != 0u) {
    return AWESOME_DAWN_BACKEND_VULKAN;
  }
  if ((mask & AWESOME_DAWN_BACKEND_WAYLAND) != 0u) {
    return AWESOME_DAWN_BACKEND_WAYLAND;
  }
  if ((mask & AWESOME_DAWN_BACKEND_METAL) != 0u) {
    return AWESOME_DAWN_BACKEND_METAL;
  }
  if ((mask & AWESOME_DAWN_BACKEND_D3D12) != 0u) {
    return AWESOME_DAWN_BACKEND_D3D12;
  }
  if ((mask & AWESOME_DAWN_BACKEND_NULL) != 0u) {
    return AWESOME_DAWN_BACKEND_NULL;
  }
  return 0u;
}

/**
 * Aligns a WebGPU/Dawn buffer byte size up to the 256-byte uniform/storage
 * alignment boundary. Returns 0 on zero-length input or 64-bit overflow.
 */
AWESOME_DAWN_EXPORT uint64_t awesome_dawn_align_buffer(uint64_t bytes) {
  if (bytes == 0ull) {
    return 0ull;
  }
  if (bytes > UINT64_MAX - (AWESOME_DAWN_BUFFER_ALIGN - 1ull)) {
    return 0ull;
  }
  return (bytes + (AWESOME_DAWN_BUFFER_ALIGN - 1ull)) & ~(AWESOME_DAWN_BUFFER_ALIGN - 1ull);
}
