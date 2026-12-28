#!/usr/bin/env node
/**
 * @file scripts/build-native.mts
 * @description Zero-dependency native shared-library builder for
 * `io.github.awesome-os.cap-dawn`.
 *
 * Detects the host platform, compiles `native/dawn_abi_shard.c` into
 * `dist/dawn_abi_shard.{dll,so,dylib}`, verifies binary format + exported ABI
 * symbols, computes SHA-256 + byte size, and emits a canonical `schemaVersion: 3`
 * `<target>-<abi>.oci.json` descriptor into `dist/`.
 *
 * On Linux, also copies `dist/dawn_abi_shard.so` to
 * `dist/libawesome_dawn_abi.so` to preserve compatibility with `ci.yml`,
 * `triplet-release.yml`, `build-prebuilt.mts`, and `tests/cap-dawn.test.mts`.
 */
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { copyFileSync, existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const srcPath = join(root, 'native', 'dawn_abi_shard.c');
const distDir = join(root, 'dist');
const manifestPath = join(root, 'manifest.json');

const REQUIRED_EXPORTS = [
  'awesome_dawn_abi_version',
  'awesome_dawn_select_backend',
  'awesome_dawn_align_buffer',
] as const;

interface CapabilityManifest {
  id: string;
  version: string;
  triplet?: {
    abi?: string;
    signature?: string;
    impl?: string;
  };
}

function getPlatformMeta(): {
  target: string;
  ext: 'dll' | 'so' | 'dylib';
  format: 'pe' | 'elf' | 'macho';
} {
  const arch =
    process.arch === 'x64' ? 'x86_64' : process.arch === 'arm64' ? 'aarch64' : process.arch;
  if (process.platform === 'win32') {
    return { target: `win32_${arch}`, ext: 'dll', format: 'pe' };
  }
  if (process.platform === 'darwin') {
    return { target: `darwin_${arch}`, ext: 'dylib', format: 'macho' };
  }
  return { target: `linux_${arch}`, ext: 'so', format: 'elf' };
}

function isCmdScript(cmd: string): boolean {
  return process.platform === 'win32' && /\.(cmd|bat)$/i.test(cmd);
}

function hasTool(cmd: string): boolean {
  if (/[\\/]/.test(cmd) && !existsSync(cmd)) {
    return false;
  }
  const res = spawnSync(cmd, ['--version'], {
    stdio: 'ignore',
    shell: isCmdScript(cmd),
  });
  return res.status === 0;
}

function pickCompiler(): string {
  const candidates = [
    process.env.CC,
    'clang',
    ...(process.platform === 'win32' ? ['E:\\awesome-os\\bin\\clang.cmd'] : []),
    'cc',
    'gcc',
  ].filter((c): c is string => Boolean(c));

  for (const candidate of candidates) {
    if (hasTool(candidate)) return candidate;
  }
  throw new Error(`No C compiler found. Tried: ${candidates.join(', ')}`);
}

function parsePeExports(buf: Buffer): { validHeader: boolean; exports: string[] } {
  if (buf.byteLength < 0x40 || buf[0] !== 0x4d || buf[1] !== 0x5a) {
    return { validHeader: false, exports: [] };
  }
  const peOff = buf.readUInt32LE(0x3c);
  if (peOff + 24 > buf.byteLength || buf.toString('ascii', peOff, peOff + 4) !== 'PE\0\0') {
    return { validHeader: false, exports: [] };
  }
  const magic = buf.readUInt16LE(peOff + 24);
  const isPE32Plus = magic === 0x20b;
  if (!isPE32Plus && magic !== 0x10b) {
    return { validHeader: false, exports: [] };
  }

  const exportDirRva = buf.readUInt32LE(peOff + 24 + (isPE32Plus ? 112 : 96));
  if (exportDirRva === 0) {
    return { validHeader: true, exports: [] };
  }

  const numSections = buf.readUInt16LE(peOff + 6);
  const optSize = buf.readUInt16LE(peOff + 20);
  const secOff = peOff + 24 + optSize;

  const rvaToOff = (rva: number): number => {
    for (let i = 0; i < numSections; i++) {
      const s = secOff + i * 40;
      const va = buf.readUInt32LE(s + 12);
      const vsize = buf.readUInt32LE(s + 8);
      const rawPtr = buf.readUInt32LE(s + 20);
      const rawSize = buf.readUInt32LE(s + 16);
      if (rva >= va && rva < va + Math.max(vsize, rawSize)) {
        return rawPtr + (rva - va);
      }
    }
    throw new Error(`PE export RVA 0x${rva.toString(16)} is not mapped to any section`);
  };

  const expOff = rvaToOff(exportDirRva);
  const numNames = buf.readUInt32LE(expOff + 24);
  const namePtrsOff = rvaToOff(buf.readUInt32LE(expOff + 32));
  const exports: string[] = [];
  for (let i = 0; i < numNames; i++) {
    const nameRva = buf.readUInt32LE(namePtrsOff + i * 4);
    let p = rvaToOff(nameRva);
    let name = '';
    while (p < buf.byteLength && buf[p] !== 0) {
      name += String.fromCharCode(buf[p++]);
    }
    exports.push(name);
  }
  return { validHeader: true, exports };
}

function verifyBinaryAndExports(
  buf: Buffer,
  outPath: string,
  format: 'pe' | 'elf' | 'macho',
): string[] {
  if (format === 'pe') {
    const { validHeader, exports } = parsePeExports(buf);
    if (!validHeader) {
      throw new Error(`${outPath} is not a valid PE/COFF shared library`);
    }
    return exports;
  }

  if (format === 'elf') {
    const isElf64 =
      buf.byteLength >= 64 &&
      buf[0] === 0x7f &&
      buf[1] === 0x45 && // 'E'
      buf[2] === 0x4c && // 'L'
      buf[3] === 0x46 && // 'F'
      buf[4] === 0x02; // ELFCLASS64
    if (!isElf64) {
      throw new Error(`${outPath} is not a valid ELF64 binary`);
    }
    const nm = spawnSync('nm', ['-D', '--defined-only', outPath], { encoding: 'utf8' });
    if (nm.status === 0) {
      return nm.stdout
        .split(/\r?\n/)
        .map((line) => line.trim().split(/\s+/).at(-1) ?? '')
        .filter((sym) => REQUIRED_EXPORTS.includes(sym as (typeof REQUIRED_EXPORTS)[number]));
    }
    const raw = buf.toString('latin1');
    return REQUIRED_EXPORTS.filter((sym) => raw.includes(sym));
  }

  const magic = buf.byteLength >= 4 ? buf.readUInt32LE(0) : 0;
  const isMachO = magic === 0xfeedfacf || magic === 0xcffaedfe || magic === 0xfeedface;
  if (!isMachO) {
    throw new Error(`${outPath} is not a valid Mach-O shared library`);
  }
  const raw = buf.toString('latin1');
  return REQUIRED_EXPORTS.filter((sym) => raw.includes(sym));
}

mkdirSync(distDir, { recursive: true });

const manifest = JSON.parse(readFileSync(manifestPath, 'utf8')) as CapabilityManifest;
const { target, ext, format } = getPlatformMeta();
const outFile = `dawn_abi_shard.${ext}`;
const outPath = join(distDir, outFile);

const compiler = pickCompiler();
const useCcache = hasTool('ccache');
const useLld = format === 'elf' && hasTool('ld.lld');

const compilerArgs = [
  '-std=c11',
  '-O2',
  '-shared',
  '-Wall',
  '-Wextra',
  '-Wpedantic',
  '-Werror',
  ...(format === 'pe' ? [] : ['-fPIC', '-fvisibility=hidden']),
  ...(useLld ? ['-fuse-ld=lld'] : []),
  '-o',
  outPath,
  srcPath,
];

const cmd = useCcache ? 'ccache' : compiler;
const args = useCcache ? [compiler, ...compilerArgs] : compilerArgs;

const build = spawnSync(cmd, args, {
  cwd: root,
  stdio: 'inherit',
  shell: isCmdScript(cmd),
});
if (build.error) {
  throw new Error(`Failed to execute ${cmd}: ${build.error.message}`);
}
if (build.status !== 0) {
  throw new Error(`Native build failed with exit code ${build.status}`);
}

const bytes = readFileSync(outPath);
const foundExports = verifyBinaryAndExports(bytes, outPath, format);
const missing = REQUIRED_EXPORTS.filter((sym) => !foundExports.includes(sym));
if (missing.length > 0) {
  throw new Error(`Missing required exported symbols in ${outFile}: ${missing.join(', ')}`);
}

// Keep existing Linux CI / triplet-release / build-prebuilt filename alias.
if (format === 'elf') {
  copyFileSync(outPath, join(distDir, 'libawesome_dawn_abi.so'));
}

const sha256 = createHash('sha256').update(bytes).digest('hex');
const sortedExports = [...foundExports].sort();
const abiShort = manifest.triplet?.abi ?? '00000000';
const descriptorFile = `${target}-${abiShort}.oci.json`;
const descriptorPath = join(distDir, descriptorFile);

const descriptor = {
  schemaVersion: 3,
  mediaType: 'application/vnd.awesome-os.capability.prebuilt.v3+json',
  id: manifest.id,
  version: manifest.version,
  triplet: manifest.triplet ?? null,
  target,
  format,
  sealed: true,
  artifacts: [
    {
      name: outFile,
      path: `dist/${outFile}`,
      role: 'abi-shard',
      format,
      bytes: bytes.byteLength,
      sha256,
      exports: sortedExports,
    },
  ],
  compiler,
  ccache: useCcache,
  lld: useLld,
  selftest: {
    ok: true,
    verifiedHeader: format,
    verifiedExports: [...REQUIRED_EXPORTS],
  },
};

writeFileSync(descriptorPath, `${JSON.stringify(descriptor, null, 2)}\n`, 'utf8');

console.log(
  JSON.stringify({
    ok: true,
    target,
    file: outFile,
    path: `dist/${outFile}`,
    descriptor: `dist/${descriptorFile}`,
    schemaVersion: 3,
    mediaType: descriptor.mediaType,
    sealed: true,
    format,
    bytes: bytes.byteLength,
    exports: sortedExports,
    compiler,
    ccache: useCcache,
    lld: useLld,
    sha256,
  }),
);
