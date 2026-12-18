# Awesome-OS Shared WebGPU/Dawn Capability (`io.github.awesome-os.cap-dawn`)

Shared-component **WebGPU/Dawn** and **Tint WGSL** native ABI capability for Osmium / Awesome-OS.

## Overview

`io.github.awesome-os.cap-dawn` builds Dawn once in **shared-component** mode (`BUILD_SHARED_LIBS=ON` for CMake / `is_component_build=true` for GN) with the Vulkan + Wayland backend enabled and desktop GL / OpenGLES / tests / samples disabled.

The resulting shared libraries (`libwebgpu_dawn.so`, `libdawn_native.so`, `libdawn_proc.so`, `libtint.so`) are packaged as a SemVer-Triplet OCI-CAS prebuilt capability so they can be reused without duplication by:

- **`cap-chromium-content`** (Blink/Chromium WebGPU & Skia Graphite)
- **Osmium compositor** (GPU-accelerated Wayland compositing & WGSL shaders)
- **Future ChromeOS/Ash extensions** and native WebGPU apps

## Configuration (`dawn.config.json`)

- **Upstream**: `https://dawn.googlesource.com/dawn` (`chromium/stable`)
- **Build mode**: `shared-component` (`BUILD_SHARED_LIBS=ON` / `is_component_build=true`)
- **Backends**: Vulkan (`DAWN_ENABLE_VULKAN=ON`), Wayland (`DAWN_USE_WAYLAND=ON`)
- **ABI exports**: `webgpu.device`, `webgpu.queue`, `dawn.native`, `tint.wgsl`

## Scripts

```bash
# Compute SemVer-Triplet, sync manifest.json/package.json, and pack OCI prebuilt
npm run build:prebuilt

# Run unit tests
npm test

# Check upstream Dawn ref (supports AWESOME_SYNC_DRY_RUN=true)
npm run sync:upstream
```

## License

Apache-2.0
