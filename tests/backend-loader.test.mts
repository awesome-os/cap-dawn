import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { existsSync } from 'node:fs';
import { dirname, join } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const exeName = process.platform === 'win32' ? 'dawn_backend_loader.exe' : 'dawn_backend_loader';
const loaderPath = join(root, 'dist', exeName);

test('dawn_backend_loader --selftest reports honest backend and invokes abi-shard', {
  skip: !existsSync(loaderPath),
}, () => {
  const stdout = execFileSync(loaderPath, ['--selftest'], {
    cwd: root,
    encoding: 'utf8',
    env: { ...process.env, AWESOME_DAWN_LIB: '' },
  });

  const report = JSON.parse(stdout) as {
    ok: boolean;
    selftest: boolean;
    loader: string;
    backend: string;
    isUpstreamGpu: boolean;
    libraryLoaded: boolean;
    loadedLibrary: string | null;
    symbols: {
      wgpuCreateInstance: boolean;
      wgpuGetInstanceCapabilities: boolean;
    };
    abiShard: {
      abiVersion: number;
      selectedBackendMask: number;
      alignedBuffer100: number;
    };
  };

  assert.equal(report.ok, true);
  assert.equal(report.selftest, true);
  assert.ok(report.loader === 'LoadLibraryA' || report.loader === 'dlopen');
  assert.equal(report.isUpstreamGpu, report.symbols.wgpuCreateInstance && report.libraryLoaded);
  if (report.isUpstreamGpu) {
    assert.equal(report.backend, 'upstream-dawn');
  } else {
    assert.equal(report.backend, 'abi-shard');
  }
  assert.equal(report.abiShard.abiVersion, 1);
  assert.equal(report.abiShard.selectedBackendMask, 1);
  assert.equal(report.abiShard.alignedBuffer100, 256);
});

test('dawn_backend_loader falls back honestly when --lib points to a missing library', {
  skip: !existsSync(loaderPath),
}, () => {
  const missing = join(root, 'dist', 'definitely_missing_webgpu_dawn.dll');
  const stdout = execFileSync(loaderPath, ['--lib', missing, '--selftest'], {
    cwd: root,
    encoding: 'utf8',
  });

  const report = JSON.parse(stdout) as {
    ok: boolean;
    backend: string;
    isUpstreamGpu: boolean;
    libraryLoaded: boolean;
    loadedLibrary: string | null;
    symbols: {
      wgpuCreateInstance: boolean;
      wgpuGetInstanceCapabilities: boolean;
    };
    abiShard: {
      abiVersion: number;
      selectedBackendMask: number;
      alignedBuffer100: number;
    };
  };

  assert.equal(report.ok, true);
  assert.equal(report.backend, 'abi-shard');
  assert.equal(report.isUpstreamGpu, false);
  assert.equal(report.libraryLoaded, false);
  assert.equal(report.loadedLibrary, null);
  assert.equal(report.symbols.wgpuCreateInstance, false);
  assert.equal(report.symbols.wgpuGetInstanceCapabilities, false);
  assert.equal(report.abiShard.abiVersion, 1);
  assert.equal(report.abiShard.selectedBackendMask, 1);
  assert.equal(report.abiShard.alignedBuffer100, 256);
});
