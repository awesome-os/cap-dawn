/**
 * @file overview.stealify.ts
 * @description Self-contained, zero-dependency sovereign notebook for `@awesome-os/cap-dawn`.
 *
 * URN:     urn:b8g:nb:awesome-os/cap-dawn
 * Triplet: 0.0.0-t6dd2e6f7.c9a425c5.84b6dba8.0
 * Commit:  dcbb9fc
 *
 * Run directly with:
 *   node overview.stealify.ts
 */

export const NOTEBOOK_META = {
  urn: 'urn:b8g:nb:awesome-os/cap-dawn',
  package: '@awesome-os/cap-dawn',
  capabilityId: 'io.github.awesome-os.cap-dawn',
  triplet: '0.0.0-t6dd2e6f7.c9a425c5.84b6dba8.0',
  commit: 'dcbb9fc',
  abiVersion: 1,
  bufferAlignBytes: 256,
  isolation: 'native-abi',
  zone: 'runtime',
  plane: 'drivers',
  defaultProfile: 'x86_64-v3-b8g_v1@dispatch',
  sharedLibraries: ['libwebgpu_dawn.so', 'libdawn_native.so', 'libdawn_proc.so', 'libtint.so'],
  upstreamWorkflow: '.github/workflows/build-upstream-dawn.yml',
} as const;

export const BACKEND_BITS = {
  vulkan: 1 << 0,
  wayland: 1 << 1,
  metal: 1 << 2,
  d3d12: 1 << 3,
  null: 1 << 4,
} as const;

export const NATIVE_ABI_EXPORTS = [
  'awesome_dawn_abi_version',
  'awesome_dawn_select_backend',
  'awesome_dawn_align_buffer',
] as const;

export interface NotebookSummary {
  urn: string;
  triplet: string;
  commit: string;
  abiVersion: number;
  bufferAlignBytes: number;
  selectedBackendMask: number;
  alignedBuffer100Bytes: number;
  alignedBuffer256Bytes: number;
  nativeExportCount: number;
  nativeExports: readonly string[];
  sharedLibraries: readonly string[];
  upstreamWorkflow: string;
  exports: readonly string[];
}

function selectBackend(mask: number): number {
  if (mask & BACKEND_BITS.vulkan) return BACKEND_BITS.vulkan;
  if (mask & BACKEND_BITS.wayland) return BACKEND_BITS.wayland;
  if (mask & BACKEND_BITS.metal) return BACKEND_BITS.metal;
  if (mask & BACKEND_BITS.d3d12) return BACKEND_BITS.d3d12;
  if (mask & BACKEND_BITS.null) return BACKEND_BITS.null;
  return 0;
}

function alignBuffer(bytes: number): number {
  if (bytes <= 0) return 0;
  const align = NOTEBOOK_META.bufferAlignBytes;
  return Math.ceil(bytes / align) * align;
}

export function runNotebook(): NotebookSummary {
  const mask = BACKEND_BITS.wayland | BACKEND_BITS.vulkan | BACKEND_BITS.null;
  return {
    urn: NOTEBOOK_META.urn,
    triplet: NOTEBOOK_META.triplet,
    commit: NOTEBOOK_META.commit,
    abiVersion: NOTEBOOK_META.abiVersion,
    bufferAlignBytes: NOTEBOOK_META.bufferAlignBytes,
    selectedBackendMask: selectBackend(mask),
    alignedBuffer100Bytes: alignBuffer(100),
    alignedBuffer256Bytes: alignBuffer(256),
    nativeExportCount: NATIVE_ABI_EXPORTS.length,
    nativeExports: NATIVE_ABI_EXPORTS,
    sharedLibraries: NOTEBOOK_META.sharedLibraries,
    upstreamWorkflow: NOTEBOOK_META.upstreamWorkflow,
    exports: ['.', './capability'],
  };
}

const summary = runNotebook();
console.log(JSON.stringify(summary, null, 2));
