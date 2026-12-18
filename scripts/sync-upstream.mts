#!/usr/bin/env node
/**
 * @file scripts/sync-upstream.mts
 * @description Checks the upstream Dawn Git ref against `dawn.config.json`.
 * Supports offline / dry-run mode via `AWESOME_SYNC_DRY_RUN=true`.
 */
import { execFileSync } from 'node:child_process';
import { writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { computeDawnShardPlan, loadDawnConfig, planIncrementalRebuild } from '../src/index.mts';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const configPath = join(root, 'dawn.config.json');
const config = loadDawnConfig(configPath);

const dryRun =
  process.env.AWESOME_SYNC_DRY_RUN === 'true' || process.argv.includes('--dry-run');
const upstreamRepo = process.env.AWESOME_UPSTREAM_URL || config.upstreamRepo;
const targetRef = process.env.AWESOME_UPSTREAM_REF || config.upstreamRef || 'refs/heads/main';

function resolveUpstreamCommit(repoUrl: string, ref: string): string | null {
  try {
    const out = execFileSync('git', ['ls-remote', repoUrl, ref], {
      encoding: 'utf8',
      timeout: 15000,
      stdio: ['ignore', 'pipe', 'ignore'],
    }).trim();
    if (!out) return null;
    const firstLine = out.split(/\r?\n/)[0] ?? '';
    const [commit] = firstLine.split(/\s+/);
    return commit && /^[0-9a-f]{7,40}$/i.test(commit) ? commit : null;
  } catch {
    return null;
  }
}

const currentPlan = computeDawnShardPlan(config);
const previousRef = config.upstreamCommit || config.upstreamRef || targetRef;

let resolvedCommit: string | null = null;
if (!dryRun) {
  resolvedCommit = resolveUpstreamCommit(upstreamRepo, targetRef);
}

const upstreamRef = resolvedCommit ?? previousRef;
const changed = Boolean(resolvedCommit && resolvedCommit !== config.upstreamCommit);

const nextConfig = changed ? { ...config, upstreamCommit: resolvedCommit ?? undefined } : config;
const nextPlan = computeDawnShardPlan(nextConfig);
const rebuildDecision = planIncrementalRebuild(nextPlan, currentPlan);

if (changed && !dryRun) {
  writeFileSync(configPath, `${JSON.stringify(nextConfig, null, 2)}\n`, 'utf8');
}

console.log(
  JSON.stringify({
    ok: true,
    changed,
    upstreamRef,
    rebuildNeeded: rebuildDecision.rebuildNeeded,
    dryRun,
  }),
);
