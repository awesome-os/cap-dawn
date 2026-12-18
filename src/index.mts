/**
 * @file src/index.mts
 * @description Shared-component WebGPU/Dawn build configuration, CMake/GN flag
 * formatting, shard content hashing, and incremental rebuild planning for
 * Awesome-OS (`io.github.awesome-os.cap-dawn`).
 */
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

export interface DawnConfig {
  schemaVersion: number;
  upstreamRepo: string;
  channel: string;
  upstreamRef?: string;
  upstreamCommit?: string;
  buildMode: 'shared-component' | 'static';
  cmakeFlags: Record<string, string>;
  sharedLibraries: string[];
  abiExports: string[];
}

export interface BuildFlagOptions {
  targetArch?: string;
  optFlags?: string;
  extraCmakeFlags?: Record<string, string>;
}

export interface FormattedDawnBuildFlags {
  buildMode: DawnConfig['buildMode'];
  cmakeFlags: Record<string, string>;
  cmakeArgs: string[];
  gnArgs: Record<string, string | boolean>;
  gnArgsList: string[];
}

export interface DawnShard {
  name: string;
  library: string;
  abiExports: string[];
  contentHash: string;
}

export interface DawnShardPlan {
  buildMode: DawnConfig['buildMode'];
  channel: string;
  upstreamRef: string;
  targetArch: string;
  planHash: string;
  shards: DawnShard[];
}

export interface IncrementalRebuildDecision {
  rebuildNeeded: boolean;
  cacheHit: boolean;
  reason: string;
  changedShards: string[];
  unchangedShards: string[];
  currentPlanHash: string;
  cachedPlanHash: string | null;
}

const root = join(dirname(fileURLToPath(import.meta.url)), '..');

export function loadDawnConfig(configPath = join(root, 'dawn.config.json')): DawnConfig {
  return JSON.parse(readFileSync(configPath, 'utf8')) as DawnConfig;
}

export const DAWN_CONFIG: DawnConfig = loadDawnConfig();

function isOn(value: string | undefined): boolean {
  return (value ?? '').trim().toUpperCase() === 'ON';
}

function stableJson(value: unknown): string {
  if (Array.isArray(value)) {
    return `[${value.map((item) => stableJson(item)).join(',')}]`;
  }
  if (value !== null && typeof value === 'object') {
    const entries = Object.entries(value as Record<string, unknown>).sort(([a], [b]) =>
      a.localeCompare(b),
    );
    return `{${entries.map(([k, v]) => `${JSON.stringify(k)}:${stableJson(v)}`).join(',')}}`;
  }
  return JSON.stringify(value);
}

function sha256Hex(input: string): string {
  return createHash('sha256').update(input, 'utf8').digest('hex');
}

/**
 * Formats CMake (`-DKEY=VALUE`) and GN (`key=value`) flags from `dawn.config.json`
 * ensuring shared-component build mode (`BUILD_SHARED_LIBS=ON` / `is_component_build=true`).
 */
export function formatDawnBuildFlags(
  config: DawnConfig = DAWN_CONFIG,
  options: BuildFlagOptions = {},
): FormattedDawnBuildFlags {
  const mergedCmakeFlags: Record<string, string> = {
    ...config.cmakeFlags,
    ...(options.extraCmakeFlags ?? {}),
  };

  if (options.optFlags) {
    mergedCmakeFlags.CMAKE_CXX_FLAGS = options.optFlags;
  }

  const cmakeKeys = Object.keys(mergedCmakeFlags).sort();
  const cmakeArgs = cmakeKeys.map((key) => `-D${key}=${mergedCmakeFlags[key]}`);

  const isComponentBuild =
    config.buildMode === 'shared-component' || isOn(mergedCmakeFlags.BUILD_SHARED_LIBS);

  const gnArgs: Record<string, string | boolean> = {
    is_component_build: isComponentBuild,
    dawn_enable_vulkan: isOn(mergedCmakeFlags.DAWN_ENABLE_VULKAN),
    dawn_enable_desktop_gl: isOn(mergedCmakeFlags.DAWN_ENABLE_DESKTOP_GL),
    dawn_enable_opengles: isOn(mergedCmakeFlags.DAWN_ENABLE_OPENGLES),
    dawn_use_wayland: isOn(mergedCmakeFlags.DAWN_USE_WAYLAND),
    dawn_build_samples: isOn(mergedCmakeFlags.DAWN_BUILD_SAMPLES),
    dawn_build_tests: isOn(mergedCmakeFlags.DAWN_BUILD_TESTS),
    tint_build_tests: isOn(mergedCmakeFlags.TINT_BUILD_TESTS),
  };

  if (options.targetArch) {
    gnArgs.target_cpu = options.targetArch;
  }

  const gnArgsList = Object.keys(gnArgs)
    .sort()
    .map((key) => {
      const val = gnArgs[key];
      return typeof val === 'string' ? `${key}=${JSON.stringify(val)}` : `${key}=${String(val)}`;
    });

  return {
    buildMode: config.buildMode,
    cmakeFlags: mergedCmakeFlags,
    cmakeArgs,
    gnArgs,
    gnArgsList,
  };
}

/**
 * Computes deterministic content hashes for each Dawn shared-library shard and
 * the overall build plan so unchanged shards can reuse cached OCI-CAS triplets.
 */
export function computeDawnShardPlan(
  config: DawnConfig = DAWN_CONFIG,
  options: BuildFlagOptions = {},
): DawnShardPlan {
  const targetArch = options.targetArch ?? process.env.AWESOME_TARGET_ARCH ?? 'x86_64';
  const optFlags = options.optFlags ?? process.env.AWESOME_OPT_FLAGS;
  const formatted = formatDawnBuildFlags(config, { ...options, targetArch, optFlags });
  const upstreamRef = config.upstreamCommit || config.upstreamRef || config.channel;

  const shards: DawnShard[] = config.sharedLibraries.map((library) => {
    const name = library.replace(/^lib/, '').replace(/\.so$/, '');
    const matchingExports = config.abiExports.filter((exp) => {
      if (name.includes('tint')) return exp.startsWith('tint.');
      if (name.includes('webgpu')) return exp.startsWith('webgpu.');
      if (name.includes('dawn')) return exp.startsWith('dawn.') || exp.startsWith('webgpu.');
      return true;
    });

    const shardInput = stableJson({
      name,
      library,
      buildMode: config.buildMode,
      upstreamRepo: config.upstreamRepo,
      channel: config.channel,
      upstreamRef,
      targetArch,
      cmakeFlags: formatted.cmakeFlags,
      abiExports: matchingExports,
    });

    return {
      name,
      library,
      abiExports: matchingExports,
      contentHash: sha256Hex(shardInput),
    };
  });

  const planHash = sha256Hex(
    stableJson({
      buildMode: config.buildMode,
      channel: config.channel,
      upstreamRef,
      targetArch,
      shards: shards.map((s) => ({ name: s.name, contentHash: s.contentHash })),
    }),
  );

  return {
    buildMode: config.buildMode,
    channel: config.channel,
    upstreamRef,
    targetArch,
    planHash,
    shards,
  };
}

/**
 * Determines whether an incremental rebuild is needed or whether the cached
 * SemVer-Triplet OCI-CAS artifact can be reused without recompiling Dawn.
 */
export function planIncrementalRebuild(
  currentPlan: DawnShardPlan,
  cachedPlan?: DawnShardPlan | null,
): IncrementalRebuildDecision {
  if (!cachedPlan) {
    return {
      rebuildNeeded: true,
      cacheHit: false,
      reason: 'No cached Dawn shard plan found; full shared-component build required.',
      changedShards: currentPlan.shards.map((s) => s.name),
      unchangedShards: [],
      currentPlanHash: currentPlan.planHash,
      cachedPlanHash: null,
    };
  }

  if (currentPlan.planHash === cachedPlan.planHash) {
    return {
      rebuildNeeded: false,
      cacheHit: true,
      reason: 'All Dawn shard content hashes match cached triplet; skipping rebuild.',
      changedShards: [],
      unchangedShards: currentPlan.shards.map((s) => s.name),
      currentPlanHash: currentPlan.planHash,
      cachedPlanHash: cachedPlan.planHash,
    };
  }

  const cachedByName = new Map(cachedPlan.shards.map((s) => [s.name, s.contentHash]));
  const changedShards: string[] = [];
  const unchangedShards: string[] = [];

  for (const shard of currentPlan.shards) {
    if (cachedByName.get(shard.name) === shard.contentHash) {
      unchangedShards.push(shard.name);
    } else {
      changedShards.push(shard.name);
    }
  }

  return {
    rebuildNeeded: true,
    cacheHit: false,
    reason: `Detected ${changedShards.length} changed Dawn shard(s): ${changedShards.join(', ')}.`,
    changedShards,
    unchangedShards,
    currentPlanHash: currentPlan.planHash,
    cachedPlanHash: cachedPlan.planHash,
  };
}
