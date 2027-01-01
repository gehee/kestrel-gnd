// dist.sh's tests, against a made-up repository in a temp folder:  node --test modkit/tools/test/
// Nothing outside this computer is asked anything, and git is run without the user's own settings.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { after, test } from 'node:test';
import { entryOf, packFiles } from '../pack.mjs';

const here = path.dirname(fileURLToPath(import.meta.url)), DIST = path.join(here, '..', 'dist.sh');
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'modkit-dist-test-'));
after(() => fs.rmSync(tmp, { recursive: true, force: true }));
const env = { ...process.env, GIT_CONFIG_GLOBAL: os.devNull, GIT_CONFIG_SYSTEM: os.devNull, GIT_CONFIG_NOSYSTEM: '1', GIT_TERMINAL_PROMPT: '0' };
const sh = (cmd, args, cwd = tmp) => spawnSync(cmd, args, { encoding: 'utf8', cwd, env });
const have = sh('git', ['--version']).status === 0 && sh('bash', ['--version']).status === 0;
const B = (text) => Buffer.from(text);

let made = 0;
// A made-up mod's release as the workflow has it before dist.sh: [entry.json, fpvos-mod.zip].
function release(version, rules = 'return {}\n') {
  const dir = path.join(tmp, `r${++made}`), packed = packFiles({
    'mod.json': B(JSON.stringify({ format: 1, kind: 'ar-game', id: 'ring-rush', name: 'RING RUSH', version, engine: 'luau', api: '2.0', devices: ['soc:rk3568'] })), 'main.luau': B(rules) });
  fs.mkdirSync(dir);
  fs.writeFileSync(path.join(dir, 'entry.json'), JSON.stringify(entryOf(packed, { tag: `v${version}`, commit: 'ab'.repeat(20), date: '2026-12-30' })));
  fs.writeFileSync(path.join(dir, 'fpvos-mod.zip'), packed.zip);
  return { args: [path.join(dir, 'entry.json'), path.join(dir, 'fpvos-mod.zip')], zip: packed.zip };
}
function remote() {
  const dir = path.join(tmp, `remote${++made}.git`);
  assert.equal(sh('git', ['init', '--quiet', '--bare', dir]).status, 0);
  const git = (...args) => sh('git', ['--git-dir', dir, ...args]);
  return { dir, git, has: () => git('rev-parse', '--verify', '--quiet', 'refs/heads/dist').status === 0, show: (file) => git('show', `dist:${file}`).stdout };
}
const dist = (...args) => sh('bash', [DIST, ...args]);

test('dist.sh makes the orphan branch at the first release and adds the next ones after it', { skip: !have }, () => {
  const r = remote(), work = path.join(tmp, `work${++made}`), a = release('1.0.0'), b = release('1.1.0');
  let x = dist(r.dir, work, ...a.args);                                   // (only looking)
  assert.equal(x.status, 0, x.stderr);
  assert.equal(r.has(), false);

  x = dist(r.dir, work, ...a.args, '--push');
  assert.equal(x.status, 0, x.stderr);
  assert.match(x.stdout, /no dist branch yet: it is made now[\s\S]*v1\.0\.0 is on the dist branch/);
  assert.deepEqual(r.git('ls-tree', '-r', '--name-only', 'dist').stdout.trim().split('\n'), ['index.json', 'v1.0.0/fpvos-mod.json', 'v1.0.0/fpvos-mod.zip']);
  assert.equal(r.git('log', '-1', '--format=%an <%ae>|%P|%s', 'dist').stdout.trim(), 'github-actions[bot] <41898282+github-actions[bot]@users.noreply.github.com>||Release v1.0.0');
  assert.deepEqual(JSON.parse(r.show('index.json')).releases.map((e) => e.version), ['1.0.0']);

  x = dist(r.dir, work, ...b.args, '--push');
  assert.equal(x.status, 0, x.stderr);
  assert.equal(r.git('rev-list', '--count', 'dist').stdout.trim(), '2');
  assert.deepEqual(JSON.parse(r.show('index.json')).releases.map((e) => e.version), ['1.1.0', '1.0.0']);
  const zip = spawnSync('git', ['--git-dir', r.dir, 'show', 'dist:v1.0.0/fpvos-mod.zip'], { env, maxBuffer: 16 << 20 }).stdout;
  assert.ok(zip.equals(a.zip));
});

test('dist.sh never writes a version twice', { skip: !have }, () => {
  const r = remote(), work = path.join(tmp, `work${++made}`), a = release('1.0.0'), again = release('1.0.0', 'return { "other" }\n');
  assert.equal(dist(r.dir, work, ...a.args, '--push').status, 0);
  const head = r.git('rev-parse', 'dist').stdout;
  for (const push of [[], ['--push']]) {
    const x = dist(r.dir, work, ...again.args, ...push);
    assert.equal(x.status, 1);
    assert.match(x.stderr, /pack\.mjs: Version 1\.0\.0 is already released: a version is never written twice/);
  }
  assert.equal(r.git('rev-parse', 'dist').stdout, head);
});

test('dist.sh fetches the branch again when its push is not taken', { skip: !have }, () => {
  const r = remote(), work = path.join(tmp, `work${++made}`), a = release('1.0.0');
  // (the made-up repository refuses the first push it is sent, as GitHub does when another release got there first)
  fs.writeFileSync(path.join(r.dir, 'hooks', 'pre-receive'), '#!/bin/sh\nif [ -e refused-once ]; then exit 0; fi\n: > refused-once\necho "made-up: not now" >&2\nexit 1\n', { mode: 0o755 });
  const x = dist(r.dir, work, ...a.args, '--push');
  assert.equal(x.status, 0, x.stderr);
  assert.match(x.stdout, /the push was not taken \(try 1 of 3\)[\s\S]*v1\.0\.0 is on the dist branch/);
  assert.equal(r.git('rev-list', '--count', 'dist').stdout.trim(), '1');
});

test('dist.sh says how it is called, and stops when the repository cannot be read', { skip: !have }, () => {
  const a = release('1.0.0');
  assert.equal(dist().status, 2);
  assert.equal(dist('a', 'b', 'c').status, 2);
  assert.equal(dist('a', 'b', 'c', 'd', '--force').status, 2);
  const x = dist(path.join(tmp, 'no-such-repository.git'), path.join(tmp, `work${++made}`), ...a.args, '--push');
  assert.equal(x.status, 1);
  assert.match(x.stderr, /the repository could not be read/);
});
