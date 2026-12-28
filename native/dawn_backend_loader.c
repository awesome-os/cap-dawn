/**
 * @file native/dawn_backend_loader.c
 * @description Real dynamic backend selector for io.github.awesome-os.cap-dawn.
 *
 * Probes an upstream WebGPU/Dawn shared library (`libwebgpu_dawn.so` or
 * `webgpu_dawn.dll`, or an explicit path via `--lib <path>` / `AWESOME_DAWN_LIB`)
 * using LoadLibraryA/GetProcAddress on Windows and dlopen/dlsym on POSIX.
 *
 * Reports `isUpstreamGpu: true` ONLY when a real library loads and exports
 * `wgpuCreateInstance`. Otherwise honestly falls back to `backend: "abi-shard"`
 * (`isUpstreamGpu: false`) and invokes the linked freestanding `dawn_abi_shard`
 * entrypoints directly.
 */

#if defined(_WIN32)
#define _CRT_SECURE_NO_WARNINGS 1
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define AWESOME_DAWN_IMPORT __declspec(dllimport)
#else
#define AWESOME_DAWN_IMPORT
#endif

AWESOME_DAWN_IMPORT uint32_t awesome_dawn_abi_version(void);
AWESOME_DAWN_IMPORT uint32_t awesome_dawn_select_backend(uint32_t mask);
AWESOME_DAWN_IMPORT uint64_t awesome_dawn_align_buffer(uint64_t bytes);

typedef struct probe_result {
  bool library_loaded;
  bool has_create_instance;
  bool has_get_instance_capabilities;
  bool is_upstream_gpu;
  const char *loaded_library;
} probe_result_t;

static void print_json_string(const char *s) {
  if (s == NULL) {
    fputs("null", stdout);
    return;
  }
  fputc('"', stdout);
  for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
    switch (*p) {
      case '"':
        fputs("\\\"", stdout);
        break;
      case '\\':
        fputs("\\\\", stdout);
        break;
      case '\b':
        fputs("\\b", stdout);
        break;
      case '\f':
        fputs("\\f", stdout);
        break;
      case '\n':
        fputs("\\n", stdout);
        break;
      case '\r':
        fputs("\\r", stdout);
        break;
      case '\t':
        fputs("\\t", stdout);
        break;
      default:
        if (*p < 0x20u) {
          fprintf(stdout, "\\u%04x", (unsigned int)*p);
        } else {
          fputc((int)*p, stdout);
        }
        break;
    }
  }
  fputc('"', stdout);
}

static bool probe_candidate(const char *path, probe_result_t *out) {
  if (path == NULL || path[0] == '\0') {
    return false;
  }

#if defined(_WIN32)
  HMODULE handle = LoadLibraryA(path);
  if (handle == NULL) {
    return false;
  }
  FARPROC create_sym = GetProcAddress(handle, "wgpuCreateInstance");
  FARPROC caps_sym = GetProcAddress(handle, "wgpuGetInstanceCapabilities");
  out->library_loaded = true;
  out->has_create_instance = (create_sym != NULL);
  out->has_get_instance_capabilities = (caps_sym != NULL);
  out->is_upstream_gpu = out->has_create_instance;
  out->loaded_library = path;
  FreeLibrary(handle);
  return out->is_upstream_gpu;
#else
  void *handle = dlopen(path, RTLD_LAZY | RTLD_LOCAL);
  if (handle == NULL) {
    return false;
  }
  void *create_sym = dlsym(handle, "wgpuCreateInstance");
  void *caps_sym = dlsym(handle, "wgpuGetInstanceCapabilities");
  out->library_loaded = true;
  out->has_create_instance = (create_sym != NULL);
  out->has_get_instance_capabilities = (caps_sym != NULL);
  out->is_upstream_gpu = out->has_create_instance;
  out->loaded_library = path;
  dlclose(handle);
  return out->is_upstream_gpu;
#endif
}

static probe_result_t select_dawn_backend(const char *explicit_lib) {
  probe_result_t result;
  memset(&result, 0, sizeof(result));

  if (explicit_lib != NULL && explicit_lib[0] != '\0') {
    (void)probe_candidate(explicit_lib, &result);
    return result;
  }

#if defined(_WIN32)
  static const char *const candidates[] = {
      "webgpu_dawn.dll",
      "libwebgpu_dawn.so",
  };
#else
  static const char *const candidates[] = {
      "libwebgpu_dawn.so",
      "webgpu_dawn.dll",
  };
#endif

  const size_t count = sizeof(candidates) / sizeof(candidates[0]);
  for (size_t i = 0; i < count; ++i) {
    probe_result_t attempt;
    memset(&attempt, 0, sizeof(attempt));
    if (probe_candidate(candidates[i], &attempt)) {
      return attempt;
    }
    if (attempt.library_loaded && !result.library_loaded) {
      result = attempt;
    }
  }
  return result;
}

static const char *platform_loader_name(void) {
#if defined(_WIN32)
  return "LoadLibraryA";
#else
  return "dlopen";
#endif
}

static void emit_json(const probe_result_t *probe, bool selftest) {
  const uint32_t abi_version = awesome_dawn_abi_version();
  const uint32_t selected_backend = awesome_dawn_select_backend(0x1fu);
  const uint64_t aligned_buffer = awesome_dawn_align_buffer(100ull);
  const char *backend_name = probe->is_upstream_gpu ? "upstream-dawn" : "abi-shard";

  fputs("{\n", stdout);
  fputs("  \"ok\": true,\n", stdout);
  fprintf(stdout, "  \"selftest\": %s,\n", selftest ? "true" : "false");
  fprintf(stdout, "  \"loader\": \"%s\",\n", platform_loader_name());
  fprintf(stdout, "  \"backend\": \"%s\",\n", backend_name);
  fprintf(stdout, "  \"isUpstreamGpu\": %s,\n", probe->is_upstream_gpu ? "true" : "false");
  fprintf(stdout, "  \"libraryLoaded\": %s,\n", probe->library_loaded ? "true" : "false");
  fputs("  \"loadedLibrary\": ", stdout);
  print_json_string(probe->loaded_library);
  fputs(",\n", stdout);
  fputs("  \"symbols\": {\n", stdout);
  fprintf(stdout, "    \"wgpuCreateInstance\": %s,\n",
          probe->has_create_instance ? "true" : "false");
  fprintf(stdout, "    \"wgpuGetInstanceCapabilities\": %s\n",
          probe->has_get_instance_capabilities ? "true" : "false");
  fputs("  },\n", stdout);
  fputs("  \"abiShard\": {\n", stdout);
  fprintf(stdout, "    \"abiVersion\": %" PRIu32 ",\n", abi_version);
  fprintf(stdout, "    \"selectedBackendMask\": %" PRIu32 ",\n", selected_backend);
  fprintf(stdout, "    \"alignedBuffer100\": %" PRIu64 "\n", aligned_buffer);
  fputs("  }\n", stdout);
  fputs("}\n", stdout);
}

int main(int argc, char **argv) {
  const char *lib_arg = NULL;
  bool selftest = false;

  for (int i = 1; i < argc; ++i) {
    if (strcmp(argv[i], "--selftest") == 0) {
      selftest = true;
    } else if (strcmp(argv[i], "--lib") == 0) {
      if (i + 1 >= argc) {
        fputs("error: --lib requires a library path argument\n", stderr);
        return 2;
      }
      lib_arg = argv[++i];
    } else {
      fprintf(stderr, "error: unknown argument: %s\n", argv[i]);
      return 2;
    }
  }

  const char *explicit_lib = lib_arg;
  if (explicit_lib == NULL) {
    const char *env_lib = getenv("AWESOME_DAWN_LIB");
    if (env_lib != NULL && env_lib[0] != '\0') {
      explicit_lib = env_lib;
    }
  }

  const probe_result_t probe = select_dawn_backend(explicit_lib);
  emit_json(&probe, selftest);
  return 0;
}
