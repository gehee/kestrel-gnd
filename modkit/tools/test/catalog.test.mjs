// The catalog maker's tests, against a made-up GitHub in a temp folder:  node --test modkit/tools/test/
// Every repository, mod and name here is made up; nothing outside this computer is asked anything.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { after, test } from 'node:test';
import { addRelease, entryOf, old, packFiles, sha256, zipOf } from '../pack.mjs';
import { AskError, FLIGHTS, firstSentence, fromFolder, makeCatalog, plainJpeg, readList, readOld, waitingPage, words } from '../catalog.mjs';

const here = path.dirname(fileURLToPath(import.meta.url)), CATALOG = path.join(here, '..', 'catalog.mjs');
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'modkit-catalog-test-'));
after(() => fs.rmSync(tmp, { recursive: true, force: true }));
const B = (text) => Buffer.from(text);
const KIT = 'made-up-kit/fpvos-modkit';
const commitOf = (version) => sha256(B(`commit ${version}`)).slice(0, 40);
// The commits the made-up kit's tags point at, newest first, and one that is only in somebody's fork.
const KITS = [sha256(B('kit v1.1.0')).slice(0, 40), sha256(B('kit v1.0.0')).slice(0, 40)], FORK = sha256(B('a fork')).slice(0, 40);

const manifest = (change = {}) => ({ format: 1, kind: 'ar-game', id: 'ring-rush', name: 'RING RUSH', version: '1.0.0', author: 'A MADE-UP PILOT', engine: 'luau', api: '2.0',
  devices: ['soc:rk3568'], card: { help: 'Rings come up ahead. Fly through them. It cannot see trees.' }, ...change });
const script = (change, rules = 'return {}\n') => ({ 'mod.json': B(JSON.stringify(manifest(change))), 'main.luau': B(rules) });
// (a mod of the older way, which no author can release any more)
const program = (change) => ({ 'mod.json': B(JSON.stringify(manifest({ id: 'sky-lines', name: 'SKY LINES', engine: 'program', ...change }))), 'bin/rk3568/main': B('\x7fELF made-up') });

// A made-up GitHub and ModKit repository in a folder of its own, with a checker and an attestation
// verifier that are small scripts: the checker fails a zip with the words CHECKER-FAILS in it, the
// verifier says yes for the releases made here with attest. Both write down how they were called.
let worlds = 0;
function world() {
  const dir = path.join(tmp, `w${++worlds}`), w = { dir, raw: path.join(dir, 'raw'), list: path.join(dir, 'catalog', 'list.json'), out: path.join(dir, 'catalog', 'catalog.json') };
  const calls = path.join(dir, 'calls.log'), attested = path.join(dir, 'attested');
  for (const d of [w.raw, path.dirname(w.list), attested]) fs.mkdirSync(d, { recursive: true });
  fs.writeFileSync(calls, '');
  const q = (p) => `'${p.replace(/'/g, `'\\''`)}'`;
  w.checker = path.join(dir, 'fake-check.sh');
  fs.writeFileSync(w.checker, `#!/bin/sh
zip="$1"; shift
echo "check $*" >> ${q(calls)}
if LC_ALL=C grep -a -q CHECKER-FAILS "$zip"; then printf 'main.luau   loads\\nRESULT      STOPPED at 1.00 s: a made-up fault\\n'; exit 1; fi
if LC_ALL=C grep -a -q CHECKER-LIES "$zip"; then echo 'RESULT      FLEW, BUT 1 THINGS TO PUT RIGHT (above)'; exit 0; fi
if LC_ALL=C grep -a -q CHECKER-DOES-NOT-FLY "$zip" || LC_ALL=C grep -a -q '"engine":"program"' "$zip"; then echo 'RESULT      OK (not flown)'; exit 0; fi
printf 'mod.json    ok\\nRESULT      OK\\n'
`);
  w.verifier = path.join(dir, 'fake-attest.mjs');
  fs.writeFileSync(w.verifier, `#!/usr/bin/env node
import fs from 'node:fs';
import { createHash } from 'node:crypto';
const a = process.argv.slice(2), sum = createHash('sha256').update(fs.readFileSync(a[0])).digest('hex');
fs.appendFileSync(${JSON.stringify(calls)}, 'attest ' + a.slice(1).join(' ') + '\\n');
const said = (flag) => a[a.indexOf(flag) + 1];
const key = [said('--repo'), said('--signer-workflow'), said('--signer-digest'), said('--source-ref'), said('--source-digest'), sum].join(' ').replace(/\\//g, '_');
if (!fs.existsSync(${JSON.stringify(attested)} + '/' + key)) { console.error('made-up: no attestation for this file'); process.exit(1); }
`);
  fs.chmodSync(w.checker, 0o755);
  fs.chmodSync(w.verifier, 0o755);
  w.dist = (repo) => path.join(w.raw, ...repo.split('/'), 'dist');
  // The list, as somebody keeps it who approves each release made here; a line with an "approved" of its own is written as it is.
  const sums = {};
  let lines = [];
  const write = () => fs.writeFileSync(w.list, `${JSON.stringify(lines.map((x) => ({ ...x, approved: x.approved ?? sums[x.repo] ?? {} })), null, 2)}\n`);
  w.setList = (list) => { lines = list; write(); };
  // A release on a repository's dist branch, as the release workflow leaves it; attest: whether our workflow attested it.
  // (kit: the commit of the workflow that signed)
  w.release = (repo, files, { attest = true, date = '2026-12-29', kit = KITS[0] } = {}) => {
    old.ways = 'bin/rk3568/main' in files;
    const packed = packFiles(files), tag = `v${packed.manifest.version}`, entry = entryOf(packed, { tag, commit: commitOf(packed.manifest.version), date });
    fs.mkdirSync(w.dist(repo), { recursive: true });
    addRelease(w.dist(repo), entry, packed.zip);
    old.ways = false;
    (sums[repo] ??= {})[entry.version] ??= entry.sha256;
    write();
    if (attest) fs.writeFileSync(path.join(attested, [repo, `${KIT}/.github/workflows/mod-release.yml`, kit, `refs/tags/${tag}`, entry.commit, entry.sha256].join(' ').replace(/\//g, '_')), '');
    return entry;
  };
  w.calls = () => fs.readFileSync(calls, 'utf8').split('\n').filter(Boolean);
  w.forget = () => fs.writeFileSync(calls, '');
  w.run = async (now = '2026-12-30T04:00:00Z', more = {}) => {
    const lines = [];
    const r = await makeCatalog({ listPath: w.list, outPath: w.out, get: fromFolder(w.raw), now: new Date(now), log: (l) => lines.push(l), ...more,
      tools: { check: [w.checker], attest: [process.execPath, w.verifier], modkitRepo: KIT, kits: KITS } });
    return { ...r, lines, catalog: JSON.parse(fs.readFileSync(w.out, 'utf8')) };
  };
  return w;
}
const versions = (catalog, repo) => catalog.mods.find((m) => m.repo === repo)?.releases.map((r) => r.version);

test('a new release is listed, with what its index.json says and what was checked', async () => {
  const w = world();
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed' }]);
  const entry = w.release('pilot-one/ring-rush', script());
  const r = await w.run();
  assert.equal(r.changed, true);
  assert.deepEqual(r.catalog, { format: 1, made: '2026-12-30T04:00:00Z', mods: [{
    repo: 'pilot-one/ring-rush', level: 'listed', id: 'ring-rush', kind: 'ar-game', name: 'RING RUSH', author: 'A MADE-UP PILOT', summary: 'Rings come up ahead.', help: 'Rings come up ahead. Fly through them. It cannot see trees.', plays: ['gps'], options: [], picture: '',
    releases: [{ ...entry, checked: true, attested: true }], withdrawn: [] }] });
  assert.deepEqual(Object.keys(r.catalog.mods[0]), ['repo', 'level', 'id', 'kind', 'name', 'author', 'summary', 'help', 'plays', 'options', 'picture', 'releases', 'withdrawn']);
  assert.deepEqual(Object.keys(r.catalog.mods[0].releases[0]), ['version', 'tag', 'commit', 'zip', 'sha256', 'size', 'api', 'engine', 'devices', 'socs', 'date', 'checked', 'attested']);
  assert.deepEqual(r.lines, ['pilot-one/ring-rush  1.0.0  LISTED (attested)', `${w.out}  written: 1 mod, 1 release`]);
  // The checker flew it six ways, and the attestation was asked for this repository, our workflow, this tag and commit.
  assert.deepEqual(w.calls(), [...FLIGHTS.map(([field, pilot]) => `check --field ${field} --pilot ${pilot} --quiet`),
    `attest --repo pilot-one/ring-rush --signer-workflow ${KIT}/.github/workflows/mod-release.yml --signer-digest ${KITS[0]} --source-ref refs/tags/v1.0.0 --source-digest ${commitOf('1.0.0')}`]);
  assert.ok(fs.readFileSync(w.out, 'utf8').endsWith('}\n'));
});

test('nothing new: the file is the same bytes, nothing is checked again, and "made" stays', async () => {
  const w = world();
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed' }, { repo: 'pilot-two/sky-lines', level: 'official' }]);
  w.release('pilot-one/ring-rush', script());
  w.release('pilot-two/sky-lines', script({ id: 'sky-lines', name: 'SKY LINES' }));
  await w.run('2026-12-30T04:00:00Z');
  const before = fs.readFileSync(w.out), when = fs.statSync(w.out).mtimeMs;
  w.forget();
  const r = await w.run('2026-12-30T10:00:00Z');
  assert.equal(r.changed, false);
  assert.ok(fs.readFileSync(w.out).equals(before));
  assert.equal(fs.statSync(w.out).mtimeMs, when);
  assert.equal(r.catalog.made, '2026-12-30T04:00:00Z');
  assert.deepEqual(w.calls(), []);
  assert.deepEqual(r.lines, [`${w.out}  nothing new (2 mods, 2 releases): not written`]);
});

test('a later release is added: only it is checked, "made" moves, the name and the line follow the highest', async () => {
  const w = world();
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed' }]);
  const first = w.release('pilot-one/ring-rush', script());
  await w.run('2026-12-30T04:00:00Z');
  w.forget();
  const second = w.release('pilot-one/ring-rush', script({ version: '1.1.0', name: 'RING RUSH TWO', author: 'ANOTHER MADE-UP PILOT', card: { help: 'Now with more rings! And a clock.' } }), { attest: false });
  const older = w.release('pilot-one/ring-rush', script({ version: '1.0.1', name: 'AN OLDER LINE', card: { help: 'A fix.' } }));
  const r = await w.run('2026-12-30T10:00:00Z');
  assert.equal(r.changed, true);
  assert.equal(r.catalog.made, '2026-12-30T10:00:00Z');
  const mod = r.catalog.mods[0];
  assert.deepEqual(mod.releases, [{ ...second, checked: true, attested: false }, { ...older, checked: true, attested: true }, { ...first, checked: true, attested: true }]);
  assert.deepEqual([mod.name, mod.author, mod.summary], ['RING RUSH TWO', 'ANOTHER MADE-UP PILOT', 'Now with more rings!']);
  assert.equal(w.calls().filter((c) => c.startsWith('attest')).length, 3);       // (1.1.0: asked for each of the kit's two releases; 1.0.1: the first says yes; 1.0.0 was listed before)
  assert.equal(w.calls().filter((c) => c.startsWith('check')).length, 12);
  assert.ok(r.lines.includes('pilot-one/ring-rush  1.1.0  LISTED (no attestation)'));
});

test('a zip that is not the one index.json names is left out, and the earlier release stays', async () => {
  const w = world(), repo = 'pilot-one/ring-rush';
  w.setList([{ repo, level: 'listed' }]);
  const good = w.release(repo, script());
  await w.run();
  const bad = w.release(repo, script({ version: '1.1.0' }));
  const zip = path.join(w.dist(repo), 'v1.1.0', 'fpvos-mod.zip'), other = packFiles(script({ version: '1.1.0' }, 'return { 1 }\n')).zip;
  assert.notEqual(other.length, bad.size);
  fs.writeFileSync(zip, packFiles(script({ version: '1.1.0' }, 'return 1 \n')).zip);        // (the same size, other bytes)
  assert.equal(fs.statSync(zip).size, bad.size);
  w.forget();
  let r = await w.run('2026-12-30T10:00:00Z');
  assert.deepEqual(versions(r.catalog, repo), ['1.0.0']);
  assert.deepEqual(r.catalog.mods[0].releases[0], { ...good, checked: true, attested: true });
  assert.equal(r.changed, false);
  assert.match(r.lines[0], /^pilot-one\/ring-rush {2}1\.1\.0 {2}LEFT OUT: its zip's SHA-256 is [0-9a-f]{64} and index\.json names [0-9a-f]{64}: it is not the file that was released$/);
  assert.deepEqual(w.calls(), []);                               // (never given to the checker)

  fs.writeFileSync(zip, other);                                  // (another size)
  r = await w.run();
  assert.match(r.lines[0], /1\.1\.0 {2}LEFT OUT: its zip is \d+ bytes and index\.json names \d+$/);
  fs.rmSync(zip);
  r = await w.run();
  assert.match(r.lines[0], /1\.1\.0 {2}LEFT OUT: its zip \(v1\.1\.0\/fpvos-mod\.zip\) cannot be read: it is not there/);
  assert.deepEqual(versions(r.catalog, repo), ['1.0.0']);
});

test('a release the checker does not pass is left out', async () => {
  const w = world(), repo = 'pilot-one/ring-rush';
  w.setList([{ repo, level: 'listed' }]);
  w.release(repo, script());
  w.release(repo, script({ version: '1.1.0' }, '-- CHECKER-FAILS\nreturn {}\n'));
  w.release(repo, script({ version: '1.2.0' }, '-- CHECKER-LIES\nreturn {}\n'));
  w.release(repo, script({ version: '1.3.0' }, '-- CHECKER-DOES-NOT-FLY\nreturn {}\n'));
  const r = await w.run();
  assert.deepEqual(versions(r.catalog, repo), ['1.0.0']);
  assert.ok(r.lines.includes('pilot-one/ring-rush  1.1.0  LEFT OUT: the checker (--field open --pilot targets) did not say RESULT OK (it ended with 1): RESULT STOPPED at 1.00 s: a made-up fault'));
  // (ending with 0 is not enough: it must say RESULT OK)
  assert.ok(r.lines.includes('pilot-one/ring-rush  1.2.0  LEFT OUT: the checker (--field open --pilot targets) did not say RESULT OK (it ended with 0): RESULT FLEW, BUT 1 THINGS TO PUT RIGHT (above)'));
  // (a script game must have been flown: "OK (not flown)" is not enough)
  assert.ok(r.lines.includes('pilot-one/ring-rush  1.3.0  LEFT OUT: the checker (--field open --pilot targets) did not say RESULT OK (it ended with 0): RESULT OK (not flown)'));
  // It is tried again at the next run (it is not in the catalog), and left out again.
  const again = await w.run();
  assert.equal(again.changed, false);
  assert.deepEqual(versions(again.catalog, repo), ['1.0.0']);
});

test('a mod without an attestation is listed as not attested; a program of its own is not taken, attested or not', async () => {
  const w = world();
  w.setList([{ repo: 'pilot-two/sky-lines', level: 'listed' }, { repo: 'pilot-one/ring-rush', level: 'listed' }]);
  w.release('pilot-two/sky-lines', program());
  const plain = w.release('pilot-one/ring-rush', script(), { attest: false });
  const r = await w.run();
  assert.deepEqual(r.catalog.mods.map((m) => [m.repo, m.releases]), [['pilot-one/ring-rush', [{ ...plain, checked: true, attested: false }]]]);
  assert.match(r.lines[0], /^pilot-two\/sky-lines {2}1\.0\.0 {2}LEFT OUT: .*ModKit does not take a mod with a program of its own/);
  assert.equal(r.lines[1], 'pilot-two/sky-lines  NOT LISTED: it has no approved version to give');
});

test('an attestation counts only from a tagged release of the kit: an older release yes, a fork\'s commit no', async () => {
  const w = world(), repo = 'pilot-one/ring-rush';
  w.setList([{ repo, level: 'listed' }]);
  const older = w.release(repo, script(), { kit: KITS[1] }), fork = w.release(repo, script({ version: '1.1.0' }), { kit: FORK });
  const r = await w.run();
  assert.deepEqual(r.catalog.mods[0].releases, [{ ...fork, checked: true, attested: false }, { ...older, checked: true, attested: true }]);
  // Each was asked for the kit's releases only, newest first: never for the commit that signed the fork's.
  const asked = w.calls().filter((c) => c.startsWith('attest')).map((c) => /--signer-digest (\S+)/.exec(c)[1]);
  assert.deepEqual(asked, [KITS[0], KITS[1], KITS[0], KITS[1]]);
  // With no release of the kit named, nothing counts as attested.
  await makeCatalog({ listPath: w.list, outPath: path.join(w.dir, 'none.json'), get: fromFolder(w.raw), now: new Date('2026-12-30T04:00:00Z'), log: () => {},
    tools: { check: [w.checker], attest: [process.execPath, w.verifier], modkitRepo: KIT, kits: [] } });
  assert.deepEqual(JSON.parse(fs.readFileSync(path.join(w.dir, 'none.json'), 'utf8')).mods[0].releases.map((x) => x.attested), [false, false]);
});

// ---- approvals
test('a version nobody approved is never in the catalog: it is named, with the line that approves it', async () => {
  const w = world(), repo = 'pilot-one/ring-rush', line = (approved, more = {}) => [{ repo, level: 'listed', approved, ...more }];
  w.setList(line({}));
  const first = w.release(repo, script());
  let r = await w.run();
  assert.deepEqual(r.catalog.mods, []);
  assert.deepEqual(r.waiting, [{ repo, name: 'RING RUSH', version: '1.0.0', sha256: first.sha256, from: '', line: JSON.stringify(line({ '1.0.0': first.sha256 })[0]) }]);
  assert.ok(r.lines[0].startsWith(`${repo}  1.0.0  WAITS FOR APPROVAL. It passes the checker.`) && r.lines[0].endsWith(r.waiting[0].line));
  assert.equal(r.lines[1], `${repo}  NOT LISTED: it has no approved version to give`);
  assert.equal(w.calls().filter((c) => c.startsWith('check')).length, FLIGHTS.length);     // (flown before somebody is asked to look at it)
  // the line it gave, put in the list as it is: listed, and nothing waits
  w.setList([JSON.parse(r.waiting[0].line)]);
  r = await w.run();
  assert.deepEqual([versions(r.catalog, repo), r.waiting], [['1.0.0'], []]);

  // an update waits, the approved one stays, and the catalog is not written again
  const second = w.release(repo, script({ version: '1.1.0' })), listed = fs.readFileSync(w.out);
  r = await w.run('2026-12-31T04:00:00Z');
  assert.equal(r.changed, false);
  assert.ok(fs.readFileSync(w.out).equals(listed));
  assert.deepEqual([r.waiting[0].version, r.waiting[0].from, r.waiting[0].line], ['1.1.0', '1.0.0', JSON.stringify(line({ '1.1.0': second.sha256, '1.0.0': first.sha256 })[0])]);
  // ... one that fails is said to, without a line to paste
  w.release(repo, script({ version: '1.2.0' }, '-- CHECKER-FAILS\nreturn {}\n'));
  r = await w.run();
  assert.deepEqual(r.waiting.map((x) => [x.version, 'line' in x, /did not say RESULT OK/.test(x.why ?? '')]), [['1.2.0', false, true], ['1.1.0', true, false]]);
  // 1.1.0 approved: what waits is only what is newer; one that is withdrawn does not wait
  w.setList([JSON.parse(r.waiting[1].line)]);
  r = await w.run();
  assert.deepEqual([versions(r.catalog, repo), r.waiting.map((x) => x.version)], [['1.1.0', '1.0.0'], ['1.2.0']]);
  w.setList(line({ '1.1.0': second.sha256 }, { withdrawn: ['1.2.0'] }));
  r = await w.run();
  assert.deepEqual([versions(r.catalog, repo), r.waiting], [['1.1.0'], []]);            // (1.0.0 is not approved any more, and is older: nobody is asked)
  assert.ok(r.lines.includes(`${repo}  1.0.0  TAKEN OUT: the list does not approve it any more`));
});

test('the approval is of one file: another SHA-256 under the same version is refused', async () => {
  const w = world(), repo = 'pilot-one/ring-rush', index = path.join(w.dist(repo), 'index.json');
  const entry = w.release(repo, script());
  w.setList([{ repo, level: 'listed', approved: { '1.0.0': 'a1'.repeat(32) } }]);
  let r = await w.run();
  assert.deepEqual([r.catalog.mods, r.waiting, w.calls()], [[], [], []]);
  assert.equal(r.lines[0], `${repo}  1.0.0  REFUSED: its zip is not the one that was approved (approved ${'a1'.repeat(32)}, now ${entry.sha256})`);
  // the index names the approved file and the zip is another
  w.setList([{ repo, level: 'listed', approved: { '1.0.0': entry.sha256 } }]);
  const other = packFiles(script({}, 'return 1 \n'));
  fs.writeFileSync(path.join(w.dist(repo), 'v1.0.0', 'fpvos-mod.zip'), other.zip);
  r = await w.run();
  assert.deepEqual([r.catalog.mods, w.calls()], [[], []]);
  assert.match(r.lines[0], /LEFT OUT: its zip('s SHA-256)? is/);
  // approved, and not there at all
  w.setList([{ repo, level: 'listed', approved: { '1.0.0': entry.sha256, '4.0.0': 'b2'.repeat(32) } }]);
  r = await w.run();
  assert.ok(r.lines.includes(`${repo}  4.0.0  is approved, and its index.json does not name it`));
  assert.ok(fs.existsSync(index));
});

test('an approval taken back from the highest version: the name, the words and the picture are the next one\'s', async () => {
  const w = world(), repo = 'pilot-one/ring-rush', at = path.join(path.dirname(w.out), 'pictures', 'ring-rush.jpg');
  const first = w.release(repo, { ...script(), 'cover.jpg': jpeg('one') });
  w.release(repo, { ...script({ version: '1.1.0', name: 'RING RUSH TWO' }), 'cover.jpg': jpeg('two') });
  w.setList([{ repo, level: 'listed' }]);
  await w.run();
  assert.deepEqual(fs.readFileSync(at), jpeg('two', { told: false }));
  w.setList([{ repo, level: 'listed', approved: { '1.0.0': first.sha256 } }]);
  const r = await w.run();
  assert.deepEqual([r.catalog.mods[0].name, versions(r.catalog, repo)], ['RING RUSH', ['1.0.0']]);
  assert.deepEqual(fs.readFileSync(at), jpeg('one', { told: false }));
});

test('only looking (the timer): what waits is said and on a page, and nothing is written, approved or not', async () => {
  const w = world(), repo = 'pilot-one/ring-rush';
  w.setList([{ repo, level: 'listed' }]);
  w.release(repo, script());
  await w.run();
  const before = fs.readFileSync(w.out);
  const first = w.release(repo, script({ version: '1.1.0' }));      // (approved since)
  w.setList([{ repo, level: 'listed', approved: { ...JSON.parse(fs.readFileSync(w.list, 'utf8'))[0].approved } }]);
  const next = w.release(repo, { ...script({ version: '1.2.0', name: 'RUSH](x) <b>' }), 'cover.jpg': jpeg('new') });
  const r = await w.run('2026-12-31T04:00:00Z', { look: true });
  assert.equal(r.changed, false);
  assert.ok(fs.readFileSync(w.out).equals(before));
  assert.equal(fs.existsSync(path.join(path.dirname(w.out), 'pictures')), false);
  assert.equal(r.lines.at(-1), '1 mod, 2 releases approved, 1 waiting: nothing is written');
  const page = waitingPage(r.waiting);
  assert.ok(page.includes('### RUSH\\](x) \\<b\\> 1.2.0\n') && page.includes(`https://github.com/${repo}/compare/v1.1.0...v1.2.0`));
  assert.deepEqual(JSON.parse(/```json\n(.*)\n```/.exec(page)[1]).approved, { '1.2.0': next.sha256, '1.1.0': first.sha256, ...JSON.parse(fs.readFileSync(w.list, 'utf8'))[0].approved });
  assert.equal(waitingPage([]), '');
});

test('somebody else\'s index.json is read strictly: one that is not right lists nothing new, and what was listed stays', async () => {
  const w = world(), repo = 'pilot-one/ring-rush', index = path.join(w.dist(repo), 'index.json');
  w.setList([{ repo, level: 'listed' }, { repo: 'pilot-three/no-dist', level: 'listed' }]);
  w.release(repo, script());
  const first = await w.run();
  assert.equal(first.lines[1], 'pilot-three/no-dist  dist/index.json cannot be used: it is not there (no dist branch, or no such file on it)');
  const listed = fs.readFileSync(w.out);
  w.release(repo, script({ version: '1.1.0' }));
  const good = JSON.parse(fs.readFileSync(index, 'utf8'));
  const wrong = [
    ['{ not json', /cannot be used: .*JSON.*What was listed stays/],
    [JSON.stringify([]), /index\.json is not a \{ \.\.\. \}/],
    [JSON.stringify({ ...good, format: 2 }), /"format" must be the number 1/],
    [JSON.stringify({ ...good, id: '../../etc' }), /"id" must be a mod's id/],
    [JSON.stringify({ ...good, releases: [{ ...good.releases[0], zip: '../../../pilot-two/sky-lines/dist/v1.0.0/fpvos-mod.zip' }, good.releases[1]] }), /release 1\.1\.0: its "zip" must be "v1\.1\.0\/fpvos-mod\.zip"/],
    [JSON.stringify({ ...good, releases: [{ ...good.releases[0], sha256: 'ABC' }] }), /its "sha256" must be 64 hex digits/],
    [JSON.stringify({ ...good, releases: [{ ...good.releases[0], tag: 'latest' }] }), /its "tag" must be "v1\.1\.0"/],
    [JSON.stringify({ ...good, releases: [good.releases[0], good.releases[0]] }), /names release 1\.1\.0 twice/],
    [JSON.stringify({ ...good, releases: 'all of them' }), /"releases" must be the list/],
  ];
  for (const [text, words] of wrong) {
    fs.writeFileSync(index, text);
    const r = await w.run('2026-12-31T00:00:00Z');
    assert.match(r.lines[0], words);
    assert.equal(r.changed, false, text);
    assert.ok(fs.readFileSync(w.out).equals(listed), text);
  }
  // The index says another id than the one listed: nothing of it is taken.
  fs.writeFileSync(index, JSON.stringify({ ...good, id: 'other-mod' }));
  let r = await w.run();
  assert.match(r.lines[0], /its index\.json is now of "other-mod" \(ar-game\) and it is listed as "ring-rush"/);
  assert.equal(r.changed, false);
  // Right again: the new release goes in.
  fs.writeFileSync(index, JSON.stringify(good));
  r = await w.run();
  assert.deepEqual(versions(r.catalog, repo), ['1.1.0', '1.0.0']);
});

test('an index.json that does not say what its zip says is left out', async () => {
  const w = world(), repo = 'pilot-one/ring-rush', index = path.join(w.dist(repo), 'index.json');
  w.setList([{ repo, level: 'listed' }]);
  w.release(repo, script());
  const good = JSON.parse(fs.readFileSync(index, 'utf8'));
  const tries = [
    [{ ...good, releases: [{ ...good.releases[0], devices: ['soc:rk3568', 'soc:ar9311'] }] }, /LEFT OUT: index\.json says "devices" is \["soc:rk3568","soc:ar9311"\] and its zip gives \["soc:rk3568"\]/],
    [{ ...good, releases: [{ ...good.releases[0], engine: 'program', socs: ['rk3568'] }] }, /LEFT OUT: index\.json says "engine" is "program" and its zip gives "luau"/],
    [{ ...good, releases: [{ ...good.releases[0], api: '2.1' }] }, /LEFT OUT: index\.json says "api" is "2\.1" and its zip gives "2\.0"/],
    [{ ...good, id: 'other-mod' }, /LEFT OUT: index\.json is of "other-mod" \(ar-game\) and the zip's mod\.json says "ring-rush" \(ar-game\)/],
    [{ ...good, kind: 'theme', releases: [{ ...good.releases[0], engine: '' }] }, /LEFT OUT: index\.json is of "ring-rush" \(theme\) and the zip's mod\.json says "ring-rush" \(ar-game\)/],
  ];
  for (const [x, words] of tries) {
    fs.writeFileSync(index, JSON.stringify(x));
    const r = await w.run();
    assert.match(r.lines[0], words);
    assert.deepEqual(r.catalog.mods, []);
  }
  // A zip of another version under this version's name, with its own size and SHA-256 named rightly.
  const other = packFiles(script({ version: '3.0.0' }));
  fs.writeFileSync(path.join(w.dist(repo), 'v1.0.0', 'fpvos-mod.zip'), other.zip);
  const approve = (sum) => w.setList([{ repo, level: 'listed', approved: { '1.0.0': sum } }]);     // (somebody approved that very file)
  approve(other.sha256);
  fs.writeFileSync(index, JSON.stringify({ ...good, releases: [{ ...good.releases[0], sha256: other.sha256, size: other.size }] }));
  let r = await w.run();
  assert.match(r.lines[0], /LEFT OUT: index\.json names it 1\.0\.0 and its zip's mod\.json says version 3\.0\.0$/);
  // A zip that some other tool made (its files in another order), named rightly too.
  const foreign = zipOf([{ name: 'main.luau', data: B('return {}\n') }, { name: 'mod.json', data: B(JSON.stringify(manifest())) }]);
  fs.writeFileSync(path.join(w.dist(repo), 'v1.0.0', 'fpvos-mod.zip'), foreign);
  fs.writeFileSync(index, JSON.stringify({ ...good, releases: [{ ...good.releases[0], sha256: sha256(foreign), size: foreign.length }] }));
  approve(sha256(foreign));
  r = await w.run();
  assert.match(r.lines[0], /LEFT OUT: its zip is not what its own files pack to: it was not made by ModKit's packer/);
  assert.deepEqual(w.calls(), []);
});

test('a listed release that changes afterwards stays as it was checked; one its index drops is taken out', async () => {
  const w = world(), repo = 'pilot-one/ring-rush', index = path.join(w.dist(repo), 'index.json');
  w.setList([{ repo, level: 'listed' }]);
  const first = w.release(repo, script());
  w.release(repo, script({ version: '1.1.0' }));
  await w.run();
  const listed = fs.readFileSync(w.out);
  const good = JSON.parse(fs.readFileSync(index, 'utf8')), other = packFiles(script({ version: '1.0.0' }, 'return { "written again" }\n'));
  fs.writeFileSync(path.join(w.dist(repo), 'v1.0.0', 'fpvos-mod.zip'), other.zip);
  fs.writeFileSync(index, JSON.stringify({ ...good, releases: [good.releases[0], { ...good.releases[1], sha256: other.sha256, size: other.size }] }));
  w.forget();
  let r = await w.run();
  assert.equal(r.lines[0], 'pilot-one/ring-rush  1.0.0  CHANGED after it was listed: a release is never written twice. The catalog keeps the one it checked');
  assert.equal(r.changed, false);
  assert.ok(fs.readFileSync(w.out).equals(listed));
  assert.equal(r.catalog.mods[0].releases[1].sha256, first.sha256);
  assert.deepEqual(w.calls(), []);

  fs.writeFileSync(index, JSON.stringify({ ...good, releases: [good.releases[0]] }));
  r = await w.run();
  assert.equal(r.lines[0], 'pilot-one/ring-rush  1.0.0  TAKEN OUT: its index.json no longer names it');
  assert.deepEqual(versions(r.catalog, repo), ['1.1.0']);
  assert.equal(r.changed, true);
});

test('list.json: the level, the order, what is withdrawn, and a repository taken off the list', async () => {
  const w = world();
  w.release('pilot-one/ring-rush', script());
  w.release('pilot-one/ring-rush', script({ version: '1.1.0' }));
  w.release('pilot-one/ring-rush', script({ version: '1.2.0', name: 'RING RUSH THREE' }));
  w.release('pilot-two/sky-lines', script({ id: 'sky-lines', name: 'SKY LINES' }));
  w.setList([{ repo: 'pilot-two/sky-lines', level: 'official' }, { repo: 'pilot-one/ring-rush', level: 'listed', withdrawn: ['1.1.0'] }]);
  let r = await w.run();
  assert.deepEqual(r.catalog.mods.map((m) => [m.repo, m.level, m.releases.map((x) => x.version), m.withdrawn]),
    [['pilot-two/sky-lines', 'official', ['1.0.0'], []], ['pilot-one/ring-rush', 'listed', ['1.2.0', '1.0.0'], ['1.1.0']]]);
  assert.equal(w.calls().filter((c) => c.startsWith('attest')).length, 3);       // (a withdrawn release is not even read)

  // Withdrawing one that is listed takes it out without checking anything; the name stays the one that was checked.
  w.forget();
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'official', withdrawn: ['1.2.0', '1.1.0'] }]);
  r = await w.run();
  assert.deepEqual(r.catalog.mods.map((m) => [m.repo, m.level, m.releases.map((x) => x.version), m.withdrawn, m.name]),
    [['pilot-one/ring-rush', 'official', ['1.0.0'], ['1.2.0', '1.1.0'], 'RING RUSH THREE']]);
  assert.deepEqual(w.calls(), []);
  assert.equal(r.changed, true);
});

test('a mod taken back whole stays in the catalog with nothing to give, and its next releases do not come in', async () => {
  const w = world(), rush = () => r.catalog.mods.map((m) => [m.id, m.name, m.releases.map((x) => x.version), m.withdrawn]);
  w.release('pilot-one/ring-rush', script());
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed' }]);
  let r = await w.run();
  // its only release, by its version: the Companion must still be able to say so to who has it
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed', withdrawn: ['1.0.0'] }]);
  r = await w.run();
  assert.deepEqual(rush(), [['ring-rush', 'RING RUSH', [], ['1.0.0']]]);
  // ... and by its version alone, the author's next one is listed as any other
  w.release('pilot-one/ring-rush', script({ version: '1.1.0' }));
  r = await w.run();
  assert.deepEqual(rush(), [['ring-rush', 'RING RUSH', ['1.1.0'], ['1.0.0']]]);
  // "all": nothing is offered, whatever is released next, and nothing of it is read or run
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed', withdrawn: 'all' }]);
  w.release('pilot-one/ring-rush', script({ version: '2.0.0' }));
  w.forget();
  r = await w.run();
  assert.deepEqual(rush(), [['ring-rush', 'RING RUSH', [], ['2.0.0', '1.1.0', '1.0.0']]]);
  assert.deepEqual(w.calls(), []);
  assert.match(r.lines[0], /TAKEN BACK: no release is offered, and 3 are said to be withdrawn/);
  // the same again is the same file; and the author deleting the branch takes the word back from nobody
  r = await w.run('2026-12-31T04:00:00Z');
  assert.equal(r.changed, false);
  fs.rmSync(w.dist('pilot-one/ring-rush'), { recursive: true });
  r = await w.run('2026-12-31T04:00:00Z');
  assert.deepEqual(rush(), [['ring-rush', 'RING RUSH', [], ['2.0.0', '1.1.0', '1.0.0']]]);
  assert.equal(r.changed, false);
  assert.deepEqual(readList('[{ "repo": "pilot-one/ring-rush", "level": "listed", "withdrawn": "all" }]'), [{ repo: 'pilot-one/ring-rush', level: 'listed', approved: {}, withdrawn: [], all: true }]);
});

// A made-up JPEG, as far as its parts go: a head, what a camera writes, a frame of w x h, a scan, and more after its end.
const part = (mark, body) => { const b = Buffer.from(body, 'latin1'), h = Buffer.from([0xff, mark, 0, 0]); h.writeUInt16BE(b.length + 2, 2); return Buffer.concat([h, b]); };
const drawn = (w, h, data) => [part(0xdb, 'table'), part(0xc0, `\x08${String.fromCharCode(h >> 8, h & 255, w >> 8, w & 255)}\x01\x01\x11\x00`), part(0xda, '\x01\x01\x00\x00\x3f\x00'), Buffer.from(`${data}\xff\x00\xff\xd0\xff\xff\x00more`, 'latin1')];
const jpeg = (data, { w = 640, h = 360, told = true } = {}) => Buffer.concat([Buffer.from([0xff, 0xd8]), part(0xe0, 'JFIF\0\x01\x01'), ...(told ? [part(0xe1, 'Exif\0\0A-MADE-UP-PLACE'), part(0xfe, 'A-MADE-UP-NAME'), part(0xe2, 'MPF\0small copies')] : []),
  part(0xe2, 'ICC_PROFILE\0\x01\x01'), part(0xee, 'Adobe\0'), ...drawn(w, h, data), Buffer.from([0xff, 0xd9]), ...(told ? [Buffer.from('AFTER-ITS-END')] : [])]);

test('what a mod is, in full: its help, how it is played and its options\' names, kept until a higher release says otherwise', async () => {
  const w = world(), about = (r) => { const { help, plays, options } = r.catalog.mods[0]; return [help, plays, options]; };
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed' }]);
  const help = 'Rings! With a clock. And more.';
  w.release('pilot-one/ring-rush', script({ card: { help }, plays: ['indoor', 'gps', 'by hand'], settings: [{ id: 'size', name: 'RING\u0007SIZE' }, null, { name: 7 }, { name: 'x'.repeat(90) }] }));
  assert.deepEqual(about(await w.run()), [help, ['gps', 'indoor'], ['RING SIZE', 'x'.repeat(32)]]);
  assert.equal((await w.run()).changed, false);
  w.release('pilot-one/ring-rush', script({ version: '1.1.0' }));
  assert.deepEqual(about(await w.run()), [manifest().card.help, ['gps'], []]);
});

test('what the Map Editor can make for a mod goes with it, and only then', async () => {
  const w = world(), about = (r) => { const { content, courses } = r.catalog.mods[0]; return [content, courses]; };
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed' }]);
  const content = [{ id: 'tracks', kind: 'map', items: [{ id: 'ring', shape: 'gate' }] }];
  w.release('pilot-one/ring-rush', script({ content, uses: ['courses'] }));
  assert.deepEqual(about(await w.run()), [content, true]);
  assert.equal((await w.run()).changed, false);
  w.release('pilot-one/ring-rush', script({ version: '1.1.0', content: [{ id: 'x'.repeat(20000) }] }));
  const mod = (await w.run()).catalog.mods[0];
  assert.ok(!('content' in mod) && !('courses' in mod));
});

test('a JPEG is left with only what draws it', () => {
  assert.deepEqual(plainJpeg(jpeg('one')), jpeg('one', { told: false }));
  assert.deepEqual(plainJpeg(jpeg('one', { told: false })), jpeg('one', { told: false }));
  const whole = jpeg('one', { told: false });
  for (let n = 0; n < whole.length; n++) assert.equal(plainJpeg(whole.subarray(0, n)), null, `cut at ${n}`);
  assert.equal(plainJpeg(B('no picture at all')), null);
});

test('a mod\'s picture is its highest release\'s cover, beside the catalog', async () => {
  const w = world(), at = path.join(path.dirname(w.out), 'pictures', 'ring-rush.jpg'), of = (r) => r.catalog.mods[0]?.picture, plain = (data) => jpeg(data, { told: false });
  const list = (more = {}) => w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed', ...more }]);
  list();
  w.release('pilot-one/ring-rush', { ...script(), 'cover.jpg': jpeg('one'), 'cover-world-1.jpg': jpeg('another') });
  let r = await w.run();
  assert.equal(of(r), 'pictures/ring-rush.jpg');
  assert.deepEqual(fs.readFileSync(at), plain('one'));
  // nothing new: nothing is written. One that is gone is read from the zip again, and the catalog stays
  const before = fs.statSync(at).mtimeMs;
  assert.equal((await w.run()).changed, false);
  assert.equal(fs.statSync(at).mtimeMs, before);
  fs.rmSync(at);
  w.forget();
  r = await w.run('2026-12-30T10:00:00Z');
  assert.deepEqual([r.changed, r.catalog.made, w.calls()], [true, '2026-12-30T04:00:00Z', []]);
  assert.deepEqual(fs.readFileSync(at), plain('one'));
  // the next release's, then the first's again when that one is taken back
  w.release('pilot-one/ring-rush', { ...script({ version: '1.1.0' }), 'cover.jpg': jpeg('two') });
  await w.run();
  assert.deepEqual(fs.readFileSync(at), plain('two'));
  list({ withdrawn: ['1.1.0'] });
  // (its zip cannot be read just then: no picture rather than the one taken back, and it is there at the next run)
  const zip = path.join(w.dist('pilot-one/ring-rush'), r.catalog.mods[0].releases[0].zip), bytes = fs.readFileSync(zip);
  fs.writeFileSync(zip, 'another file');
  r = await w.run();
  assert.deepEqual([of(r), fs.existsSync(at)], [null, false]);
  assert.ok(r.lines.some((l) => l.startsWith('pilot-one/ring-rush  its picture cannot be read now: its zip is not the one that was listed.')), r.lines.join('\n'));
  fs.writeFileSync(zip, bytes);
  assert.equal(of(await w.run()), 'pictures/ring-rush.jpg');
  assert.deepEqual(fs.readFileSync(at), plain('one'));
  // a release without one, and a file that is not the catalog's stays
  fs.writeFileSync(path.join(path.dirname(at), 'not-ours.jpg'), 'x');
  w.release('pilot-one/ring-rush', script({ version: '1.2.0' }));
  assert.equal(of(await w.run()), '');
  assert.deepEqual(fs.readdirSync(path.dirname(at)), ['not-ours.jpg']);
});

test('two listed repositories cannot have one id: the first in the list keeps it', async () => {
  const w = world();
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed' }, { repo: 'pilot-four/ring-rush-copy', level: 'listed' }]);
  w.release('pilot-one/ring-rush', script());
  w.release('pilot-four/ring-rush-copy', script({ version: '9.0.0' }));
  const r = await w.run();
  assert.deepEqual(r.catalog.mods.map((m) => m.repo), ['pilot-one/ring-rush']);
  assert.equal(r.lines[2], 'pilot-four/ring-rush-copy  NOT LISTED: its id "ring-rush" is pilot-one/ring-rush\'s, which is listed before it. Two mods cannot have one id');
});

test('an empty list gives an empty catalog, written once', async () => {
  const w = world();
  w.setList([]);
  let r = await w.run();
  assert.deepEqual(r.catalog, { format: 1, made: '2026-12-30T04:00:00Z', mods: [] });
  r = await w.run('2026-12-31T00:00:00Z');
  assert.equal(r.changed, false);
  assert.equal(r.catalog.made, '2026-12-30T04:00:00Z');
});

test('list.json that is not right stops the run', () => {
  const bad = (list, words) => assert.throws(() => readList(typeof list === 'string' ? list : JSON.stringify(list)), (e) => e instanceof AskError && words.test(e.message));
  bad('[', /list\.json is not JSON/);
  bad({}, /list\.json must be a list/);
  bad(['pilot-one/ring-rush'], /line 1 of the list: must be \{ "repo"/);
  bad([{ repo: 'pilot-one/ring-rush' }], /"level" must be "official" or "listed"/);
  bad([{ repo: 'pilot-one/ring-rush', level: 'trusted' }], /"level" must be "official" or "listed"/);
  for (const repo of ['ring-rush', 'https://github.com/pilot-one/ring-rush', 'pilot-one/ring-rush/extra', '../ring-rush', 'pilot-one/..', 'pilot one/ring-rush', 7])
    bad([{ repo, level: 'listed' }], /"repo" must be a GitHub repository written "owner\/name"/);
  bad([{ repo: 'pilot-one/ring-rush', level: 'listed' }, { repo: 'Pilot-One/Ring-Rush', level: 'listed' }], /line 2 of the list: Pilot-One\/Ring-Rush is listed twice/);
  bad([{ repo: 'pilot-one/ring-rush', level: 'listed', withdrawn: '1.0.0' }], /"withdrawn" must list versions/);
  bad([{ repo: 'pilot-one/ring-rush', level: 'listed', withdrawn: ['v1.0.0'] }], /"withdrawn" must list versions/);
  bad([{ repo: 'pilot-one/ring-rush', level: 'listed', note: 'hello' }], /"note" is not a key of list\.json/);
  assert.deepEqual(readList('[]'), []);
  assert.deepEqual(readList(JSON.stringify([{ repo: 'pilot-one/ring-rush', level: 'listed', withdrawn: ['1.0.0', '1.10.0', '1.0.0'] }])), [{ repo: 'pilot-one/ring-rush', level: 'listed', approved: {}, withdrawn: ['1.10.0', '1.0.0'] }]);
  const a = 'a1'.repeat(32), b = 'b2'.repeat(32), of = (approved) => [{ repo: 'pilot-one/ring-rush', level: 'listed', approved }];
  assert.deepEqual(Object.entries(readList(JSON.stringify(of({ '1.2.0': a, '1.10.0': b })))[0].approved), [['1.10.0', b], ['1.2.0', a]]);
  for (const approved of [['1.0.0'], '1.0.0', 7]) bad(of(approved), /"approved" must be \{ "1\.0\.0": "<the zip's SHA-256>" \}/);
  bad(of({ 'v1.0.0': a }), /"approved" has "v1\.0\.0": a version is three numbers/);
  for (const sum of [a.toUpperCase(), a.slice(1), '', true, null]) bad(of({ '1.0.0': sum }), /the approval of 1\.0\.0 must be its zip's SHA-256/);
});

test('a catalog that cannot be read is made again from nothing', async () => {
  const w = world();
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed' }]);
  w.release('pilot-one/ring-rush', script());
  fs.writeFileSync(w.out, 'not a catalog');
  const r = await w.run();
  assert.equal(r.changed, true);
  assert.deepEqual(versions(r.catalog, 'pilot-one/ring-rush'), ['1.0.0']);
  assert.deepEqual(readOld('{}'), { made: null, mods: [] });
  // (a release written as not checked is not taken as checked)
  const text = JSON.stringify({ ...r.catalog, mods: [{ ...r.catalog.mods[0], releases: [{ ...r.catalog.mods[0].releases[0], checked: false }] }] });
  assert.deepEqual(readOld(text).mods[0].releases, []);
});

test('small things: the first sentence, a command as words', () => {
  assert.equal(firstSentence('Ten rings, one after the other. The first starts it.'), 'Ten rings, one after the other.');
  assert.equal(firstSentence('Version 1.5 is here! More.'), 'Version 1.5 is here!');
  assert.equal(firstSentence('no full stop'), 'no full stop');
  assert.equal(firstSentence(''), '');
  assert.equal([...firstSentence(`${'a'.repeat(300)}.`)].length, 200);
  assert.deepEqual(words('gh attestation verify'), ['gh', 'attestation', 'verify']);
  assert.deepEqual(words(CATALOG), [CATALOG]);
});

test('the command: runs against --raw with the two commands given, and says how it was asked wrongly', () => {
  const w = world();
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed' }]);
  w.release('pilot-one/ring-rush', script());
  const run = (argv, env = {}) => spawnSync(process.execPath, [CATALOG, ...argv], { encoding: 'utf8', cwd: w.dir, env: { ...process.env, GITHUB_ACTIONS: '', MODKIT_REPO: '', ...env } });
  // (from the repository's top, the two files are found by themselves)
  let r = run(['--raw', w.raw, '--check-cmd', w.checker, '--attest-cmd', w.verifier, '--now', '2026-12-30T04:00:00Z'], { MODKIT_REPO: KIT, MODKIT_KITS: KITS.join(' ') });
  assert.equal(r.status, 0, r.stderr);
  assert.match(r.stdout, /pilot-one\/ring-rush {2}1\.0\.0 {2}LISTED \(attested\)\ncatalog\/catalog\.json {2}written: 1 mod, 1 release\n$/);
  const made = fs.readFileSync(w.out, 'utf8');
  assert.equal(JSON.parse(made).made, '2026-12-30T04:00:00Z');
  r = run(['--list', w.list, '--out', w.out, '--raw', w.raw, '--check-cmd', w.checker, '--attest-cmd', w.verifier], { MODKIT_REPO: KIT, MODKIT_KITS: KITS.join(' ') });
  assert.equal(r.status, 0, r.stderr);
  assert.match(r.stdout, /nothing new \(1 mod, 1 release\): not written\n$/);
  assert.equal(fs.readFileSync(w.out, 'utf8'), made);

  // --look and --waiting: the page of what waits, and the catalog as it was
  const page = path.join(w.dir, 'waiting.md'), all = ['--raw', w.raw, '--check-cmd', w.checker, '--attest-cmd', w.verifier, '--look', '--waiting', page];
  assert.equal(run(all).status, 0);
  assert.equal(fs.readFileSync(page, 'utf8'), '');
  w.setList([{ repo: 'pilot-one/ring-rush', level: 'listed', approved: {} }]);
  r = run(all);
  assert.equal(r.status, 0, r.stderr);
  assert.match(r.stdout, /1\.0\.0 {2}WAITS FOR APPROVAL\. .*\n {2}\{"repo":"pilot-one\/ring-rush"/);
  assert.match(fs.readFileSync(page, 'utf8'), /^## Waiting for approval\n\n### RING RUSH 1\.0\.0\n/);
  assert.equal(fs.readFileSync(w.out, 'utf8'), made);
  assert.equal(run([...all, '--look']).status, 2);

  r = run(['--raw', w.raw, '--attest-cmd', w.verifier]);
  assert.deepEqual([r.status, r.stderr], [2, 'catalog.mjs: There is no checker at build/modkit/modkit-check: build it (cmake -S modkit -B build/modkit && cmake --build build/modkit), or give --check-cmd.\n']);
  for (const wrong of [['--unknown'], ['--raw'], ['extra'], ['--now', 'a', '--now', 'b']]) {
    r = run(wrong);
    assert.equal(r.status, 2, wrong.join(' '));
    assert.match(r.stderr, /^usage: catalog\.mjs/);
  }
  r = run(['--now', 'yesterday', '--attest-cmd', w.verifier]);
  assert.deepEqual([r.status, r.stderr], [2, 'catalog.mjs: --now must be a time like 2026-12-30T04:00:00Z (it is "yesterday").\n']);
  r = run(['--raw', path.join(w.dir, 'not-there')]);
  assert.match(r.stderr, /^catalog\.mjs: --raw: there is no folder/);
  r = run(['--list', path.join(w.dir, 'no-list.json'), '--raw', w.raw]);
  assert.match(r.stderr, /^catalog\.mjs: There is no .*no-list\.json/);
  fs.writeFileSync(w.list, '{}');
  r = run(['--raw', w.raw, '--attest-cmd', w.verifier]);
  assert.deepEqual([r.status, r.stderr], [2, 'catalog.mjs: list.json must be a list: [ { "repo": "owner/name", "level": "listed" } ].\n']);
});
