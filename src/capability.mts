/**
 * @file src/capability.mts
 * @description Awesome-OS Capability entrypoint (`io.github.awesome-os.cap-dawn`).
 */
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  computeDawnShardPlan,
  DAWN_CONFIG,
  formatDawnBuildFlags,
  loadDawnConfig,
  planIncrementalRebuild,
  type BuildFlagOptions,
  type DawnConfig,
  type DawnShardPlan,
} from './index.mts';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');

export const capabilityManifest = JSON.parse(
  readFileSync(join(root, 'manifest.json'), 'utf8'),
) as Record<string, unknown>;

export {
  computeDawnShardPlan,
  DAWN_CONFIG,
  formatDawnBuildFlags,
  loadDawnConfig,
  planIncrementalRebuild,
};

export function createDawnCapability(config: DawnConfig = DAWN_CONFIG) {
  return {
    'dawn.shared': () => ({
      buildMode: config.buildMode,
      sharedLibraries: [...config.sharedLibraries],
      abiExports: [...config.abiExports],
    }),
    'webgpu.device': () => ({
      provider: 'io.github.awesome-os.cap-dawn',
      library: 'libwebgpu_dawn.so',
      backend: 'vulkan',
      windowSystem: 'wayland',
    }),
    'tint.wgsl': () => ({
      provider: 'io.github.awesome-os.cap-dawn',
      library: 'libtint.so',
      ir: 'wgsl',
    }),
    'dawn.cmakeFlags': (options?: BuildFlagOptions) => formatDawnBuildFlags(config, options),
    'dawn.shardPlan': (cachedPlan?: DawnShardPlan | null, options?: BuildFlagOptions) => {
      const currentPlan = computeDawnShardPlan(config, options);
      return {
        plan: currentPlan,
        incremental: planIncrementalRebuild(currentPlan, cachedPlan),
      };
    },
  };
}
