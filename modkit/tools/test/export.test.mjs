// export.sh's test: the ModKit repository's tree has all that the checker is built from. A folder the
// checker came to need and export.sh did not copy is found here, not by the first author's release.
//   node --test modkit/tools/test/
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { after, test } from 'node:test';

const here = path.dirname(fileURLToPath(import.meta.url)), EXPORT = path.join(here, '..', 'export.sh'), ROOT = path.join(here, '..', '..', '..');
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'modkit-export-test-'));
after(() => fs.rmSync(tmp, { recursive: true, force: true }));
const inTree = fs.existsSync(path.join(ROOT, '.git')) && fs.existsSync(path.join(ROOT, 'modkit', 'workflows')) && spawnSync('git', ['--version']).status === 0;

test('export.sh: every file the checker is built from is in the copy', { skip: !inTree }, () => {
  const out = path.join(tmp, 'kit'), r = spawnSync('bash', [EXPORT, out], { encoding: 'utf8' });
  assert.equal(r.status, 0, r.stderr);
  const has = (f) => fs.existsSync(path.join(out, f)), cmake = fs.readFileSync(path.join(out, 'modkit/CMakeLists.txt'), 'utf8');
  // what modkit/CMakeLists.txt names, as far as its first wildcard (third_party/luau/..., ar/*.cpp)
  const named = [...cmake.matchAll(/\$\{K\}\/([A-Za-z0-9_./-]+)(\*?)/g)].map((m) => (m[2] ? path.dirname(`${m[1]}x`) : m[1])).filter((f) => f !== 'include');
  assert.ok(named.length > 10);
  assert.deepEqual([...new Set(named)].filter((f) => !has(f)), []);
  // and every file of ours that a copied source includes, as far as the goggles' tree has it
  const missing = new Set(), dirs = ['ar', 'armod', 'motion', 'synth', 'tools', 'base'];
  for (const d of dirs) for (const f of fs.readdirSync(path.join(out, d), { recursive: true }).filter((n) => /\.[ch]pp$/.test(n))) {
    for (const [, inc] of fs.readFileSync(path.join(out, d, f), 'utf8').matchAll(/^#include "([^"]+)"/gm)) if (fs.existsSync(path.join(ROOT, inc)) && !has(inc)) missing.add(`${inc} (${d}/${f})`);
  }
  assert.deepEqual([...missing], []);
  for (const f of ['.github/workflows/mod-release.yml', 'README.md', 'LICENSE']) assert.ok(has(f), f);
  assert.equal(has('.github/workflows/catalog.yml'), false);     // (the catalog is in the Companion's repository: no timer here)
  // what goes into a mod is MIT, and says so in each folder an author copies
  for (const d of ['templates/ar-game', 'examples/ten-rings', 'examples/ring-rush']) {
    assert.match(fs.readFileSync(path.join(out, 'modkit', d, 'LICENSE'), 'utf8'), /^MIT License\n/, d);
    assert.equal(JSON.parse(fs.readFileSync(path.join(out, 'modkit', d, 'mod.json'), 'utf8')).licence, 'MIT', d);
  }
  // the first mod a reader types in is the one that is tested (examples/ring-rush), but for whose it is
  const first = fs.readFileSync(path.join(out, 'modkit/FIRST-MOD.md'), 'utf8');
  for (const f of ['mod.json', 'main.luau', 'sounds.json']) {
    const file = fs.readFileSync(path.join(out, 'modkit/examples/ring-rush', f), 'utf8').replace('"author": "fpvOS"', '"author": "Your name"');
    assert.ok(first.includes(`\`\`\`${f.endsWith('.luau') ? 'lua' : 'json'}\n${file}\`\`\``), f);
  }
  // nothing is left to fill in, and every link between its pages leads somewhere
  const pages = fs.readdirSync(out, { recursive: true }).filter((n) => /\.(md|yml|mjs)$/.test(n) && !n.startsWith('third_party') && !n.includes('test')), dead = [];
  for (const p of pages) {
    const text = fs.readFileSync(path.join(out, p), 'utf8');
    assert.ok(!/@PIN-ME|OWNER\/fpvos-modkit/.test(text), p);
    if (p.endsWith('.md')) for (const [, to] of text.matchAll(/\]\((?!https?:|#)([^)#\s]+)[^)]*\)/g)) if (!has(path.join(path.dirname(p), to))) dead.push(`${p}: ${to}`);
  }
  assert.deepEqual(dead, []);
});
