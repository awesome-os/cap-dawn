import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import {
  computeDawnShardPlan,
  DAWN_CONFIG,
  formatDawnBuildFlags,
  loadDawnConfig,
  planIncrementalRebuild,
} from '../src/index.mts';
import { capabilityManifest, createDawnCapability } from '../src/capability.mts';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');

test('dawn.config.json enforces shared-component mode with BUILD_SHARED_LIBS=ON', () => {
  const config = loadDawnConfig();
  assert.equal(config.buildMode, 'shared-component');
  assert.equal(config.cmakeFlags.BUILD_SHARED_LIBS, 'ON');
  assert.deepEqual(config.sharedLibraries, [
    'libwebgpu_dawn.so',
    'libdawn_native.so',
    'libdawn_proc.so',
    'libtint.so',
  ]);
  assert.deepEqual(config.abiExports, [
    'webgpu.device',
    'webgpu.queue',
    'dawn.native',
    'tint.wgsl',
  ]);

  const formatted = formatDawnBuildFlags(config);
  assert.ok(formatted.cmakeArgs.includes('-DBUILD_SHARED_LIBS=ON'));
  assert.equal(formatted.gnArgs.is_component_build, true);
  assert.ok(formatted.gnArgsList.includes('is_component_build=true'));
});

test('Vulkan and Wayland backends are enabled while GL, samples, and tests are disabled', () => {
  const formatted = formatDawnBuildFlags(DAWN_CONFIG);
  assert.equal(formatted.cmakeFlags.DAWN_ENABLE_VULKAN, 'ON');
  assert.equal(formatted.cmakeFlags.DAWN_USE_WAYLAND, 'ON');
  assert.equal(formatted.cmakeFlags.DAWN_ENABLE_DESKTOP_GL, 'OFF');
  assert.equal(formatted.cmakeFlags.DAWN_ENABLE_OPENGLES, 'OFF');
  assert.equal(formatted.cmakeFlags.DAWN_BUILD_SAMPLES, 'OFF');
  assert.equal(formatted.cmakeFlags.DAWN_BUILD_TESTS, 'OFF');
  assert.equal(formatted.cmakeFlags.TINT_BUILD_TESTS, 'OFF');

  assert.equal(formatted.gnArgs.dawn_enable_vulkan, true);
  assert.equal(formatted.gnArgs.dawn_use_wayland, true);
  assert.equal(formatted.gnArgs.dawn_enable_desktop_gl, false);
  assert.equal(formatted.gnArgs.dawn_enable_opengles, false);
  assert.equal(formatted.gnArgs.dawn_build_samples, false);
  assert.equal(formatted.gnArgs.dawn_build_tests, false);
  assert.equal(formatted.gnArgs.tint_build_tests, false);
});

test('incremental rebuild skips rebuild when shard hashes match and triggers when changed', () => {
  const planA = computeDawnShardPlan(DAWN_CONFIG, { targetArch: 'x86_64_v3' });
  const planB = computeDawnShardPlan(DAWN_CONFIG, { targetArch: 'x86_64_v3' });

  assert.equal(planA.planHash, planB.planHash);
  assert.equal(planA.shards.length, 4);

  const cacheHit = planIncrementalRebuild(planA, planB);
  assert.equal(cacheHit.rebuildNeeded, false);
  assert.equal(cacheHit.cacheHit, true);
  assert.deepEqual(cacheHit.changedShards, []);
  assert.equal(cacheHit.unchangedShards.length, 4);

  const modifiedConfig = {
    ...DAWN_CONFIG,
    upstreamCommit: 'deadbeef1234567890',
  };
  const planChanged = computeDawnShardPlan(modifiedConfig, { targetArch: 'x86_64_v3' });
  const cacheMiss = planIncrementalRebuild(planChanged, planA);
  assert.equal(cacheMiss.rebuildNeeded, true);
  assert.equal(cacheMiss.cacheHit, false);
  assert.equal(cacheMiss.changedShards.length, 4);

  const coldBuild = planIncrementalRebuild(planA, null);
  assert.equal(coldBuild.rebuildNeeded, true);
  assert.equal(coldBuild.cachedPlanHash, null);
});

test('capability manifest and entrypoint expose expected Dawn ABI providers', () => {
  assert.equal(capabilityManifest.id, 'io.github.awesome-os.cap-dawn');
  assert.equal(capabilityManifest.isolation, 'native-abi');

  const cap = createDawnCapability();
  const shared = cap['dawn.shared']();
  assert.equal(shared.buildMode, 'shared-component');
  assert.ok(shared.sharedLibraries.includes('libwebgpu_dawn.so'));
  assert.ok(shared.sharedLibraries.includes('libtint.so'));

  const device = cap['webgpu.device']();
  assert.equal(device.backend, 'vulkan');
  assert.equal(device.windowSystem, 'wayland');

  const tint = cap['tint.wgsl']();
  assert.equal(tint.library, 'libtint.so');
});

test('sync-upstream.mts supports AWESOME_SYNC_DRY_RUN=true and emits JSON summary', () => {
  const out = execFileSync(process.execPath, [join(root, 'scripts', 'sync-upstream.mts')], {
    cwd: root,
    encoding: 'utf8',
    env: { ...process.env, AWESOME_SYNC_DRY_RUN: 'true' },
  }).trim();

  const summary = JSON.parse(out) as {
    ok: boolean;
    changed: boolean;
    upstreamRef: string;
    rebuildNeeded: boolean;
  };
  assert.equal(summary.ok, true);
  assert.equal(summary.changed, false);
  assert.equal(summary.rebuildNeeded, false);
  assert.ok(typeof summary.upstreamRef === 'string' && summary.upstreamRef.length > 0);
});

test('native/dawn_abi_shard.c exports required freestanding C11 ABI entrypoints', () => {
  const cSource = readFileSync(join(root, 'native', 'dawn_abi_shard.c'), 'utf8');
  assert.ok(cSource.includes('awesome_dawn_abi_version'));
  assert.ok(cSource.includes('awesome_dawn_select_backend'));
  assert.ok(cSource.includes('awesome_dawn_align_buffer'));
  const buildNative = readFileSync(join(root, 'scripts', 'build-native.mts'), 'utf8');
  assert.ok(buildNative.includes('libawesome_dawn_abi.so'));
});
