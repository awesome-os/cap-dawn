#!/usr/bin/env node
/**
 * @file scripts/build-native.mts
 * @description Compiles `dist/libawesome_dawn_abi.so` as a real ELF64 shared
 * library using Clang + LLD (and `ccache` when available), verifies the ELF64
 * magic header (`0x7F 'E' 'L' 'F'`), and prints the SHA-256 digest.
 */
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { mkdirSync, readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const srcPath = join(root, 'native', 'dawn_abi_shard.c');
const distDir = join(root, 'dist');
const outFile = 'libawesome_dawn_abi.so';
const outPath = join(distDir, outFile);

function hasTool(cmd: string): boolean {
  const res = spawnSync(cmd, ['--version'], { stdio: 'ignore' });
  return res.status === 0;
}

mkdirSync(distDir, { recursive: true });

const compiler = process.env.CC || 'clang';
const useCcache = hasTool('ccache');
const useLld = hasTool('ld.lld');

const clangArgs = [
  '-std=c11',
  '-O3',
  '-fPIC',
  '-shared',
  '-Wall',
  '-Wextra',
  '-Werror',
  '-fvisibility=hidden',
  ...(useLld ? ['-fuse-ld=lld'] : []),
  '-o',
  outPath,
  srcPath,
];

const cmd = useCcache ? 'ccache' : compiler;
const args = useCcache ? [compiler, ...clangArgs] : clangArgs;

const build = spawnSync(cmd, args, { cwd: root, stdio: 'inherit' });
if (build.error) {
  throw new Error(`Failed to execute ${cmd}: ${build.error.message}`);
}
if (build.status !== 0) {
  throw new Error(`Native build failed with exit code ${build.status}`);
}

const bytes = readFileSync(outPath);
const isElf64 =
  bytes.byteLength >= 64 &&
  bytes[0] === 0x7f &&
  bytes[1] === 0x45 && // 'E'
  bytes[2] === 0x4c && // 'L'
  bytes[3] === 0x46 && // 'F'
  bytes[4] === 0x02; // ELFCLASS64

if (!isElf64) {
  throw new Error(`${outFile} is not a valid ELF64 binary (missing 0x7F 'E' 'L' 'F' + ELFCLASS64 header)`);
}

const sha256 = createHash('sha256').update(bytes).digest('hex');

console.log(
  JSON.stringify({
    ok: true,
    file: outFile,
    path: `dist/${outFile}`,
    elf64: true,
    bytes: bytes.byteLength,
    compiler,
    ccache: useCcache,
    lld: useLld,
    sha256,
  }),
);
