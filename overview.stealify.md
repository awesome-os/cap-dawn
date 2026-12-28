# Sovereign Notebook: `@awesome-os/cap-dawn`

| Field | Value |
| --- | --- |
| **URN** | `urn:b8g:nb:awesome-os/cap-dawn` |
| **Package** | `@awesome-os/cap-dawn` |
| **Capability ID** | `io.github.awesome-os.cap-dawn` |
| **SemVer-Triplet** | `0.0.0-t6dd2e6f7.c9a425c5.84b6dba8.0` |
| **Commit** | `dcbb9fc` |
| **Default Profile** | `x86_64-v3-b8g_v1@dispatch` |
| **Companion Script** | [`overview.stealify.ts`](./overview.stealify.ts) |

This notebook is **100% standalone** (zero external imports from `infra`, zero npm dependencies). Run the executable counterpart directly:

```sh
node overview.stealify.ts
```

## 1. Shared-Component WebGPU/Dawn Capability

- Isolation: `native-abi` (`zone: runtime`, `plane: drivers`).
- Shared libraries: `libwebgpu_dawn.so`, `libdawn_native.so`, `libdawn_proc.so`, `libtint.so` built with `BUILD_SHARED_LIBS=ON` (`is_component_build=true`).
- Backends: Vulkan (`DAWN_ENABLE_VULKAN=ON`) and Wayland (`DAWN_USE_WAYLAND=ON`).
- Provides: `dawn.shared`, `webgpu.device`, `tint.wgsl`, `dawn.cmakeFlags`.

## 2. Native C11 ABI Shard (3 Exports)

Implemented in [`native/dawn_abi_shard.c`](./native/dawn_abi_shard.c):

- `awesome_dawn_abi_version()` — returns `1` (`schemaVersion`).
- `awesome_dawn_select_backend(mask)` — selects highest-priority backend (`Vulkan > Wayland > Metal > D3D12 > Null`).
- `awesome_dawn_align_buffer(bytes)` — aligns uniform/storage buffers up to `256` bytes (`AWESOME_DAWN_BUFFER_ALIGN`).

## 3. Opt-In Upstream Dawn Build Workflow

- [`.github/workflows/build-upstream-dawn.yml`](./.github/workflows/build-upstream-dawn.yml) is a `workflow_dispatch` job on `ubuntu-24.04` that resolves `dawn.config.json` (`upstreamRepo`, `upstreamCommit`, `cmakeFlags`) and builds `libwebgpu_dawn` in shared-component mode (`Release` or `RelWithDebInfo`).

## 4. Public Exports

- `.` — `./src/index.mts`
- `./capability` — `./src/capability.mts`

## 5. Verification

```sh
npm test
```

Runs `node --test tests/cap-dawn.test.mts`.
