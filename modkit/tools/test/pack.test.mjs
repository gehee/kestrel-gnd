// The packer's tests:  node --test modkit/tools/test/
// Every mod here is made up.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { after, test } from 'node:test';
import { addRelease, builtFor, byName, checkEntry, checkIndex, compareVersions, coverProblem, crc32, entryOf, goesIn, jpegSize, LIMITS, old, PackError, packFiles, packFolder, readManifest, readZip, sha256, zipOf } from '../pack.mjs';

const here = path.dirname(fileURLToPath(import.meta.url)), PACK = path.join(here, '..', 'pack.mjs'), KIT = path.join(here, '..', '..');
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'modkit-pack-test-'));
after(() => fs.rmSync(tmp, { recursive: true, force: true }));
let made = 0;
const folder = () => { const d = path.join(tmp, `d${++made}`); fs.mkdirSync(d); return d; };
const B = (text) => Buffer.from(text);
const COMMIT = '0123456789abcdef0123456789abcdef01234567';

// A made-up script AR game's mod.json, with some keys changed (undefined: taken out).
function manifest(change = {}) {
  const m = { format: 1, kind: 'ar-game', id: 'ring-rush', name: 'RING RUSH', version: '1.2.0', author: 'A MADE-UP PILOT', engine: 'luau', api: '2.0',
    devices: ['soc:rk3568'], card: { help: 'Rings come up ahead. Fly through them. It cannot see trees.' }, ...change };
  for (const k of Object.keys(m)) if (m[k] === undefined) delete m[k];
  return m;
}
const script = (change, more = {}) => ({ 'mod.json': B(JSON.stringify(manifest(change))), 'main.luau': B('return {}\n'), ...more });
const program = (change, more = {}) => ({ 'mod.json': B(JSON.stringify(manifest({ engine: 'program', ...change }))), 'bin/rk3568/main': B('\x7fELF made-up'), ...more });
const theme = (change, more = {}) => ({ 'mod.json': B(JSON.stringify(manifest({ kind: 'theme', id: 'night-ink', name: 'NIGHT INK', engine: undefined, api: undefined, ...change }))), 'assets/hud.css': B('a{}'), ...more });
function write(dir, files) {
  for (const [name, data] of Object.entries(files)) {
    fs.mkdirSync(path.dirname(path.join(dir, name)), { recursive: true });
    fs.writeFileSync(path.join(dir, name), data);
  }
  return dir;
}
// (the two older ways, which the packer still knows and no author can use)
const olderWays = (fn) => { old.ways = true; try { return fn(); } finally { old.ways = false; } };
const refuses = (fn, words) => assert.throws(fn, (e) => {
  assert.ok(e instanceof PackError, `not a PackError: ${e.stack}`);
  assert.match(e.message, words);
  return true;
});
const cli = (...argv) => spawnSync(process.execPath, [PACK, ...argv], { encoding: 'utf8', env: { ...process.env, GITHUB_ACTIONS: '' } });

// A zip read by its own list of files, without the packer: [{ name, method, flags, date, time, data }].
function unzip(bytes) {
  const end = bytes.length - 22, files = [];
  assert.equal(bytes.readUInt32LE(end), 0x06054b50);
  let at = bytes.readUInt32LE(end + 16);
  for (let i = 0; i < bytes.readUInt16LE(end + 10); i++) {
    assert.equal(bytes.readUInt32LE(at), 0x02014b50);
    const n = bytes.readUInt16LE(at + 28), offset = bytes.readUInt32LE(at + 42), size = bytes.readUInt32LE(at + 24);
    const name = bytes.subarray(at + 46, at + 46 + n).toString('utf8');
    assert.equal(bytes.readUInt32LE(offset), 0x04034b50);
    const data = bytes.subarray(offset + 30 + n, offset + 30 + n + size);
    assert.equal(crc32(data), bytes.readUInt32LE(at + 16), `${name}: CRC-32`);
    files.push({ name, method: bytes.readUInt16LE(at + 10), flags: bytes.readUInt16LE(at + 8), time: bytes.readUInt16LE(at + 12), date: bytes.readUInt16LE(at + 14), data });
    at += 46 + n;
  }
  return files;
}

// ---- the zip
test('the contract\'s test value: three files give 316 bytes with the SHA-256 every side tests against', () => {
  const zip = zipOf([{ name: 'mod.json', data: B('{}') }, { name: 'assets/a.mesh', data: B('abc') }, { name: 'main.luau', data: B('x') }]);
  assert.equal(zip.length, 316);
  assert.equal(sha256(zip), '6936ee060241aa6a380d9f7d8a0a1fb802417409ce1c59ae137ee8541ad746c6');
});

test('crc32 is the zip\'s CRC-32', () => {
  assert.equal(crc32(B('123456789')), 0xcbf43926);
  assert.equal(crc32(B('')), 0);
});

test('every entry is stored and dated 1980-01-01, mod.json first, then byte order of names', () => {
  const p = packFiles(script({}, { 'assets/b.mesh': B('b'), 'assets/B.mesh': B('B'), 'assets/a/z.mesh': B('z'), 'README.md': B('# Ring Rush\n'), LICENSE: B('MIT'), 'zeta.luau': B('return 1') }));
  assert.deepEqual(p.names, ['mod.json', 'LICENSE', 'README.md', 'assets/B.mesh', 'assets/a/z.mesh', 'assets/b.mesh', 'main.luau', 'zeta.luau']);
  const files = unzip(p.zip);
  assert.deepEqual(files.map((f) => f.name), p.names);
  for (const f of files) assert.deepEqual([f.method, f.flags, f.time, f.date], [0, 0x0800, 0, 0x21], f.name);
  assert.equal(files[0].data.toString(), JSON.stringify(manifest()));
  assert.equal(p.size, p.zip.length);
  assert.equal(p.sha256, sha256(p.zip));
});

test('the same files give the same zip, in whatever order they are given', () => {
  const a = script({}, { 'assets/a.mesh': B('a'), 'README.md': B('r') });
  const b = Object.fromEntries(Object.entries(a).reverse());
  assert.ok(packFiles(a).zip.equals(packFiles(b).zip));
});

test('readZip takes the packer\'s zip and nothing laid out another way', () => {
  const p = packFiles(script({}, { 'assets/a.mesh': B('abc') }));
  assert.deepEqual(readZip(p.zip).map((f) => [f.name, f.data.toString()]), p.names.map((n) => [n, n === 'mod.json' ? JSON.stringify(manifest()) : n === 'main.luau' ? 'return {}\n' : 'abc']));
  const dated = Buffer.from(p.zip); dated.writeUInt16LE(0x5a21, 12);           // (the first file's date)
  refuses(() => readZip(dated), /not laid out as a released mod's is/);
  const deflated = Buffer.from(p.zip); deflated.writeUInt16LE(8, p.zip.readUInt32LE(p.zip.length - 6) + 10);
  refuses(() => readZip(deflated), /deflated, and every one is stored/);
  refuses(() => readZip(Buffer.concat([p.zip, B('more')])), /not laid out/);
  refuses(() => readZip(p.zip.subarray(0, p.zip.length - 5)), /not laid out/);
  refuses(() => readZip(B('not a zip')), /not laid out/);
});

// ---- what goes in
test('what goes in and what is left out', () => {
  for (const n of ['mod.json', 'main.luau', 'rules.luau', 'README.md', 'LICENSE', 'LICENSE.md', 'LICENSE-MIT', 'assets/a.mesh', 'assets/deep/er/b.txt', 'bin/rk3568/main',
    'assets/pic.png', 'assets/photo.JPG', 'assets/a.jpeg', 'assets/cover.jpg', 'assets/dragon.glb', 'cover.jpg', 'cover-world-1.jpg', 'cover.luau', 'sounds.json', 'sounds/hit.wav'])
    assert.equal(goesIn(n), true, n);
  for (const n of ['.gitignore', '.github/workflows/release.yml', 'assets/.hidden', 'shots/a.luau', 'screenshots/x', 'docs/guide.md', 'test/t.luau', 'tests/t.luau',
    'node_modules/x/index.luau', 'src/main.cpp', 'build/pc/main', 'pic.png', 'assets/clip.mp4', 'assets/clip.mov', 'assets/all.zip',
    'assets/all.tar.gz', 'assets/a.xz', 'assets/a.7z', 'assets/a.gif', 'assets/a.webp', 'AGENTS.md', 'CLAUDE.md', 'notes.txt', 'lib/more.luau', 'Makefile',
    'cover.png', 'cover.JPG', 'cover-world-1.jpeg', 'picture.jpg', 'hit.wav', 'sounds/hit.mp3', 'sounds/notes.txt', 'sounds/sounds.json', 'sounds/.hit.wav'])
    assert.equal(goesIn(n), false, n);
});

// A made-up JPEG's head: enough for its size to be read (SOI, a frame header, nothing more).
const jpeg = (w, h, more = 0) => Buffer.concat([Buffer.from([0xff, 0xd8, 0xff, 0xc0, 0x00, 0x11, 0x08, h >> 8, h & 255, w >> 8, w & 255, 0x03, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1, 0xff, 0xd9]), Buffer.alloc(more)]);
test('a cover goes in when the goggles can show it; one they cannot is left out and said', () => {
  assert.deepEqual([jpegSize(jpeg(1280, 720)), jpegSize(Buffer.from('no picture')), jpegSize(Buffer.alloc(0))], [[1280, 720], null, null]);
  assert.deepEqual([coverProblem('cover.jpg', jpeg(1280, 720)), coverProblem('cover.png', jpeg(1280, 720)), coverProblem('cover.jpg', Buffer.from('x')), coverProblem('cover.jpg', jpeg(200, 100)),
    coverProblem('cover.jpg', jpeg(1920, 1080)), coverProblem('cover.jpg', jpeg(1280, 720, LIMITS.cover))],
  ['', 'a cover is a JPEG named cover.jpg', 'it is not a JPEG the goggles can read', 'it is 200 x 100: from 320 x 180 to 1280 x 720', 'it is 1920 x 1080: from 320 x 180 to 1280 x 720', 'it is over 400 KB']);
  const base = { 'mod.json': Buffer.from(JSON.stringify({ format: 1, kind: 'ar-game', id: 'cover-test', name: 'COVER TEST', version: '1.0.0', author: 'Nobody', engine: 'luau', api: '2.0', devices: ['soc:rk3568'] })), 'main.luau': Buffer.from('return {}') };
  const good = packFiles({ ...base, 'cover.jpg': jpeg(1280, 720), 'cover-world-1.jpg': jpeg(640, 360) });
  assert.deepEqual([good.names, good.left, good.notes], [['mod.json', 'cover-world-1.jpg', 'cover.jpg', 'main.luau'], [], []]);
  const bad = packFiles({ ...base, 'cover.jpg': Buffer.from('no picture'), 'cover-world-1.jpg': jpeg(1920, 1080), 'cover.png': jpeg(1280, 720) });
  assert.deepEqual([bad.names, bad.left], [['mod.json', 'main.luau'], ['cover-world-1.jpg', 'cover.jpg', 'cover.png']]);
  assert.deepEqual(bad.notes, ['"cover-world-1.jpg" is not shown: it is 1920 x 1080: from 320 x 180 to 1280 x 720.', '"cover.jpg" is not shown: it is not a JPEG the goggles can read.', '"cover.png" is not shown: a cover is a JPEG named cover.jpg.']);
  // with its covers left out it is the same zip as the mod without them
  assert.equal(bad.sha256, packFiles(base).sha256);
});

test('a folder is packed: the files that go in, the others named as left out', () => {
  const dir = write(folder(), script({}, {
    'assets/a.mesh': B('abc'), 'README.md': B('# Ring Rush\n'), LICENSE: B('MIT'), '.gitignore': B('shots/\n'), '.github/workflows/release.yml': B('name: Release\n'),
    'shots/one.png': B('p'), 'docs/notes.md': B('n'), 'src/main.cpp': B('int main(){}'), 'build/pc/main': B('pc'), 'assets/pic.png': B('p'), 'AGENTS.md': B('a'),
  }));
  const p = packFolder(dir);
  assert.deepEqual(p.names, ['mod.json', 'LICENSE', 'README.md', 'assets/a.mesh', 'assets/pic.png', 'main.luau']);
  assert.deepEqual(p.left, ['AGENTS.md']);         // (dot names and the left-out folders are not even looked into)
  assert.ok(p.zip.equals(packFiles(script({}, { 'assets/a.mesh': B('abc'), 'README.md': B('# Ring Rush\n'), LICENSE: B('MIT'), 'assets/pic.png': B('p') })).zip));
});

test('the kit\'s own example and template pack', () => {
  for (const mod of ['examples/ten-rings', 'examples/balloons', 'templates/ar-game']) {
    const p = packFolder(path.join(KIT, mod));
    assert.ok(p.names.includes('main.luau'), mod);
    assert.ok(!p.names.some((n) => n.startsWith('.') || n === 'AGENTS.md' || n === 'CLAUDE.md'), mod);
  }
});

test('a program mod: its built files go in, and the chips it is built for are found', () => {
  const p = olderWays(() => packFiles(program({}, { 'bin/rk3568/extra.dat': B('d'), 'bin/ar9311/main': B('\x7fELF other'), 'src/main.cpp': B('int main(){}'), 'build/pc/main': B('pc') })));
  assert.deepEqual(p.names, ['mod.json', 'bin/ar9311/main', 'bin/rk3568/extra.dat', 'bin/rk3568/main']);
  assert.deepEqual(p.socs, ['ar9311', 'rk3568']);
  assert.deepEqual(builtFor(['bin/rk3568/main', 'bin/rk3568/lib/main', 'bin/main', 'assets/rk3568/main']), ['rk3568']);
});

test('a theme packs with no script and no engine', () => {
  const p = packFiles(theme());
  assert.equal(p.manifest.kind, 'theme');
  assert.equal(p.manifest.engine, '');
  assert.deepEqual(p.names, ['mod.json', 'assets/hud.css']);
});

// ---- every refusal
test('mod.json: each thing that is wrong is refused in plain words', () => {
  refuses(() => packFiles({ 'main.luau': B('x') }), /There is no mod\.json/);
  refuses(() => packFiles({ 'mod.json': B('{ not json'), 'main.luau': B('x') }), /mod\.json is not JSON that can be read/);
  refuses(() => packFiles({ 'mod.json': B('[]'), 'main.luau': B('x') }), /must be one \{ \.\.\. \}/);
  refuses(() => packFiles(script({ format: 2 })), /"format" must be the number 1 \(it is 2\)/);
  refuses(() => packFiles(script({ format: undefined })), /"format" must be the number 1 \(it is missing\)/);
  refuses(() => packFiles(script({ format: '1' })), /"format" must be the number 1/);
  refuses(() => packFiles(script({ kind: undefined })), /"kind" must say what the mod is/);
  refuses(() => packFiles(script({ kind: 'mode' })), /the older "mode" is written "ar-game"/);
  refuses(() => packFiles(script({ kind: 'sound-pack' })), /"kind" must be "ar-game" or "theme"/);
  for (const id of ['a', 'Ring-Rush', 'ring_rush', '-ring', 'ring-', 'x'.repeat(33), 7, undefined]) refuses(() => packFiles(script({ id })), /"id" must be 2 to 32 of a-z 0-9 and -/);
  for (const name of ['', '   ', 5, undefined]) refuses(() => packFiles(script({ name })), /"name" must be the mod's name/);
  refuses(() => packFiles(script({ name: 'A NAME OF TWENTY-FIVE CH.' })), /24 characters at the most \(it has 25\)/);
  refuses(() => packFiles(script({ name: 'TWO\nLINES' })), /one line of 24 characters/);
  for (const version of ['1.0', '1.0.0.0', 'v1.0.0', '1.0.0-beta', '01.0.0', '1.0.x', 100, undefined]) refuses(() => packFiles(script({ version })), /"version" must be three numbers, like "1\.0\.0"/);
  for (const devices of [undefined, [], 'soc:rk3568', {}]) refuses(() => packFiles(script({ devices })), /"devices" must list where the mod runs/);
  for (const devices of [[7], ['soc:'], ['SOC:RK3568'], ['a receiver']]) refuses(() => packFiles(script({ devices })), /each is a receiver's name .* or a chip/);
  refuses(() => packFiles(script({ devices: ['soc:rk3568', 'soc:rk3568'] })), /names the same one twice/);
  for (const api of ['1', 'one', 1.0, '1.0.0']) refuses(() => packFiles(script({ api })), /"api" must be two numbers in quotes/);
  refuses(() => packFiles({ ...script(), 'mod.json': Buffer.concat([B(JSON.stringify(manifest({ pad: 'x'.repeat(LIMITS.manifest) })))]) }), /mod\.json is \d+ KB: 32 KB at the most/);
});

test('an AR game: its engine, and what each engine needs', () => {
  for (const engine of [undefined, 'native', 'lua', 5]) refuses(() => packFiles(script({ engine })), /an AR game's "engine" must be "luau": its rules are in main\.luau/);
  refuses(() => packFiles({ 'mod.json': B(JSON.stringify(manifest())), 'rules.luau': B('x') }), /There is no main\.luau beside mod\.json/);
  refuses(() => olderWays(() => packFiles({ 'mod.json': B(JSON.stringify(manifest({ engine: 'program' }))), 'main.luau': B('x') })), /no built program in it: .* bin\/<chip>\/main/);
  refuses(() => olderWays(() => packFiles({ 'mod.json': B(JSON.stringify(manifest({ engine: 'program' }))), 'bin/rk3568/lib/main': B('x'), 'bin/main': B('x') })), /no built program in it/);
  refuses(() => olderWays(() => packFiles(program({}, { 'bin/pc/main': B('pc') }))), /bin\/pc\/ is in it: a build for your own computer is never released/);
});

test('the two older ways are not taken from an author: a program of its own, and API 1.x', () => {
  refuses(() => packFiles(program()), /"engine" is "program": ModKit does not take a mod with a program of its own\. Write its rules in main\.luau, with "engine": "luau"/);
  for (const [api, was] of [['1.0', '"1.0"'], ['0.1', '"0.1"'], ['1.9', '"1.9"'], [undefined, 'missing']]) refuses(() => packFiles(script({ api })), new RegExp(`"api" must be "2\\.0" \\(it is ${was.replace('.', '\\.')}\\): a mod made for an older ModKit is not taken any more`));
  refuses(() => packFiles(script({ api: '3.0' })), /"api" is "3\.0" and this ModKit is 2\.0: release it with a newer ModKit/);
  assert.ok(packFiles(script({ api: '2.7' })));
  assert.ok(packFiles(theme()));                                  // (a theme has no API)
});

test('a theme: no script, no engine, no programs', () => {
  refuses(() => packFiles(theme({ engine: 'luau' })), /a theme runs no code, so it has no "engine"/);
  refuses(() => packFiles(theme({ engine: '' })), /a theme runs no code, so it has no "engine"/);
  refuses(() => packFiles(theme({}, { 'main.luau': B('x') })), /A theme runs no code: this one has a script in it \(main\.luau\)/);
  refuses(() => packFiles(theme({}, { 'bin/rk3568/main': B('x') })), /A theme runs no code: this one has programs in it/);
});

test('the limits: how many files, how big each, how big together, how big the zip', () => {
  const many = {};
  for (let i = 0; i < LIMITS.files - 2; i++) many[`assets/m${i}.mesh`] = B('m');
  assert.equal(packFiles(script({}, many)).names.length, LIMITS.files);
  refuses(() => packFiles(script({}, { ...many, 'assets/one-more.mesh': B('m') })), /It has 201 files: a mod has 200 at the most/);

  assert.ok(packFiles(script({}, { 'assets/big.mesh': Buffer.alloc(LIMITS.file) })));
  refuses(() => packFiles(script({}, { 'assets/big.mesh': Buffer.alloc(LIMITS.file + 1) })), /assets\/big\.mesh is 2\.0 MB: a file is 2\.0 MB at the most/);
  // a model or a picture may be the whole 32 MB; the zip then says so, as it holds the rest too
  assert.ok(packFiles(script({}, { 'assets/city.glb': Buffer.alloc(LIMITS.model - 4096) })));
  refuses(() => packFiles(script({}, { 'assets/city.glb': Buffer.alloc(LIMITS.model + 1) })), /assets\/city\.glb is 32\.0 MB: .* 32\.0 MB at the most/);
  assert.ok(olderWays(() => packFiles(program({}, { 'bin/rk3568/main': Buffer.alloc(LIMITS.binFile) }))));
  refuses(() => olderWays(() => packFiles(program({}, { 'bin/rk3568/main': Buffer.alloc(LIMITS.binFile + 1) }))), /bin\/rk3568\/main is 4\.0 MB: a file under bin\/ is 4\.0 MB at the most/);

  refuses(() => packFiles(script({}, { 'main.luau': Buffer.alloc(LIMITS.script + 1, 0x20) })), /main\.luau is 257 KB: a script is 256 KB at the most/);
  const scripts = {};
  for (let i = 0; i < 5; i++) scripts[`part${i}.luau`] = Buffer.alloc(LIMITS.script, 0x20);
  refuses(() => packFiles(script({}, scripts)), /Its scripts are 1\.\d MB together: 1\.0 MB at the most/);

  // (two models of 16 MB are 32 MB already, and the zip has their names too)
  const two = { 'assets/a.glb': Buffer.alloc(16 << 20), 'assets/b.png': Buffer.alloc(16 << 20) };
  refuses(() => packFiles(script({}, two)), /The zip is 32\.\d MB: 32\.0 MB at the most/);
  const three = { ...two, 'assets/c.glb': Buffer.alloc(LIMITS.model) };
  refuses(() => packFiles(script({}, three)), /Its files are 64\.\d MB together: 64\.0 MB at the most/);
});

test('names: only the letters the goggles take, and no links', () => {
  refuses(() => packFiles(script({}, { 'assets/my file.mesh': B('m') })), /"assets\/my file\.mesh": a file's name may only have A-Z a-z 0-9 _ - \. and \//);
  refuses(() => packFiles(script({}, { [`assets/${'n'.repeat(120)}.mesh`]: B('m') })), /120 at the most/);
  const dir = write(folder(), script({}, { 'assets/a.mesh': B('a') }));
  fs.symlinkSync(path.join(dir, 'assets', 'a.mesh'), path.join(dir, 'assets', 'b.mesh'));
  refuses(() => packFolder(dir), /assets\/b\.mesh is a link: a mod holds files, not links/);
  const dir2 = write(folder(), script());
  fs.symlinkSync(os.tmpdir(), path.join(dir2, 'assets'));
  refuses(() => packFolder(dir2), /assets is a link/);
  const dir3 = write(folder(), script());
  fs.symlinkSync(os.tmpdir(), path.join(dir3, 'docs'));           // (left out anyway: no matter)
  assert.ok(packFolder(dir3));
  const big = write(folder(), script());
  fs.writeFileSync(path.join(big, 'README.md'), Buffer.alloc(LIMITS.file + 1, 0x20));
  refuses(() => packFolder(big), /README\.md is 2\.0 MB: a file is 2\.0 MB at the most/);
  refuses(() => packFolder(path.join(tmp, 'not-there')), /There is no folder/);
  refuses(() => packFolder(path.join(dir, 'mod.json')), /is not a folder/);
});

// ---- the release's entry
test('the entry of a script mod and of a program mod', () => {
  const s = entryOf(packFiles(script({ devices: ['soc:rk3568', 'caddx-ascent-vrx-pro'] })), { tag: 'v1.2.0', commit: COMMIT, date: '2026-12-30' });
  assert.deepEqual(Object.keys(s), ['version', 'tag', 'commit', 'zip', 'sha256', 'size', 'api', 'engine', 'devices', 'socs', 'date']);
  const packed = packFiles(script({ devices: ['soc:rk3568', 'caddx-ascent-vrx-pro'] }));
  assert.deepEqual(s, { version: '1.2.0', tag: 'v1.2.0', commit: COMMIT, zip: 'v1.2.0/fpvos-mod.zip', sha256: packed.sha256, size: packed.size, api: '2.0', engine: 'luau',
    devices: ['soc:rk3568', 'caddx-ascent-vrx-pro'], socs: ['rk3568'], date: '2026-12-30' });
  // (a program mod's chips are the ones it is built for, whatever "devices" names)
  const p = entryOf(olderWays(() => packFiles(program({ devices: ['soc:rk3568', 'soc:ar9311'] }))), { tag: 'v1.2.0', commit: COMMIT, date: '2026-12-30' });
  assert.deepEqual([p.engine, p.socs, p.devices], ['program', ['rk3568'], ['soc:rk3568', 'soc:ar9311']]);
  const t = entryOf(packFiles(theme()), { tag: 'v1.2.0', commit: COMMIT, date: '2026-12-30' });
  assert.deepEqual([t.engine, t.api, t.socs], ['', '', ['rk3568']]);
  assert.match(entryOf(packFiles(script()), { tag: 'v1.2.0', commit: COMMIT }).date, /^\d{4}-\d{2}-\d{2}$/);
});

test('the entry is refused when the tag, the commit or the date is not right', () => {
  const packed = packFiles(script());
  refuses(() => entryOf(packed, { tag: 'v1.2.1', commit: COMMIT }), /The tag is "v1\.2\.1" and mod\.json's "version" is "1\.2\.0": the tag must be v1\.2\.0/);
  refuses(() => entryOf(packed, { tag: '1.2.0', commit: COMMIT }), /the tag must be v1\.2\.0/);
  for (const commit of ['abc', COMMIT.toUpperCase(), `${COMMIT}0`, undefined]) refuses(() => entryOf(packed, { tag: 'v1.2.0', commit }), /--commit must be the 40 hex digits/);
  for (const date of ['30-12-2026', '2026-13-01', '2026-02-30', 'today']) refuses(() => entryOf(packed, { tag: 'v1.2.0', commit: COMMIT, date }), /--date must be a day written YYYY-MM-DD/);
});

test('an entry or an index read from somewhere is checked key by key', () => {
  const good = entryOf(packFiles(script()), { tag: 'v1.2.0', commit: COMMIT, date: '2026-12-30' });
  assert.deepEqual(checkEntry({ ...good, more: 'not ours' }, 'ar-game'), good);
  const bad = { version: '1.2', tag: 'v1.2.1', commit: 'x', zip: 'v1.2.0/other.zip', sha256: 'x', size: 33 << 20, api: 'one', engine: 'native', devices: [], socs: ['RK'], date: '2026-02-31' };
  for (const [k, v] of Object.entries(bad)) refuses(() => checkEntry({ ...good, [k]: v }, 'ar-game'), new RegExp(`"${k}"`));
  refuses(() => checkEntry({ ...good, zip: '../../v1.2.0/fpvos-mod.zip' }, 'ar-game'), /"zip" must be "v1\.2\.0\/fpvos-mod\.zip"/);
  refuses(() => checkEntry({ ...good, engine: 'luau' }, 'theme'), /"engine" must be "" for a theme/);
  refuses(() => checkEntry({ ...good, engine: 'program', socs: [] }, 'ar-game'), /a program mod's "socs" must name at least one chip/);
  refuses(() => checkEntry(null, 'ar-game'), /a release is not a/);

  const index = { format: 1, id: 'ring-rush', kind: 'ar-game', name: 'RING RUSH', releases: [good] };
  assert.deepEqual(checkIndex({ ...index, more: 1 }), index);
  for (const [k, v] of Object.entries({ format: 2, id: 'Ring Rush', kind: 'mode', name: '', releases: {} })) refuses(() => checkIndex({ ...index, [k]: v }), new RegExp(`index\\.json: "${k}"`));
  refuses(() => checkIndex({ ...index, releases: [good, good] }), /names release 1\.2\.0 twice/);
  refuses(() => checkIndex([]), /index\.json is not a/);
  const older = { ...good, version: '1.10.0', tag: 'v1.10.0', zip: 'v1.10.0/fpvos-mod.zip' }, oldest = { ...good, version: '1.9.9', tag: 'v1.9.9', zip: 'v1.9.9/fpvos-mod.zip' };
  assert.deepEqual(checkIndex({ ...index, releases: [good, oldest, older] }).releases.map((r) => r.version), ['1.10.0', '1.9.9', '1.2.0']);
  assert.ok(compareVersions('1.10.0', '1.9.0') > 0 && compareVersions('2.0.0', '10.0.0') < 0 && compareVersions('1.2.3', '1.2.3') === 0);
  assert.ok(byName('B', 'a') < 0 && byName('a', 'a/') < 0);
});

// ---- the dist branch's index
const releaseOf = (files, version, date = '2026-12-30') => {
  const packed = packFiles(files);
  return { packed, entry: entryOf(packed, { tag: `v${version}`, commit: COMMIT, date }) };
};

test('the index: the first release makes it, later ones go in highest version first', () => {
  const dist = folder();
  const a = releaseOf(script({ version: '1.0.0' }), '1.0.0');
  const first = addRelease(dist, a.entry, a.packed.zip);
  assert.deepEqual(first, { format: 1, id: 'ring-rush', kind: 'ar-game', name: 'RING RUSH', releases: [a.entry] });
  assert.deepEqual(JSON.parse(fs.readFileSync(path.join(dist, 'index.json'), 'utf8')), first);
  assert.deepEqual(JSON.parse(fs.readFileSync(path.join(dist, 'v1.0.0', 'fpvos-mod.json'), 'utf8')), a.entry);
  assert.ok(fs.readFileSync(path.join(dist, 'v1.0.0', 'fpvos-mod.zip')).equals(a.packed.zip));
  assert.ok(fs.readFileSync(path.join(dist, 'index.json'), 'utf8').endsWith('}\n'));

  const b = releaseOf(script({ version: '1.10.0', name: 'RING RUSH TWO' }), '1.10.0');
  const c = releaseOf(script({ version: '1.9.0', name: 'AN OLDER NAME' }), '1.9.0');
  addRelease(dist, b.entry, b.packed.zip);
  const third = addRelease(dist, c.entry, c.packed.zip);
  assert.deepEqual(third.releases.map((r) => r.version), ['1.10.0', '1.9.0', '1.0.0']);
  assert.equal(third.name, 'RING RUSH TWO');                     // (the highest version's name, not the last one written)
  assert.deepEqual(fs.readdirSync(dist).sort(), ['index.json', 'v1.0.0', 'v1.10.0', 'v1.9.0']);
});

test('the index: a version is never written twice', () => {
  const dist = folder();
  const a = releaseOf(script({ version: '1.0.0' }), '1.0.0');
  addRelease(dist, a.entry, a.packed.zip);
  const before = fs.readFileSync(path.join(dist, 'index.json'), 'utf8');
  const again = releaseOf(script({ version: '1.0.0', name: 'CHANGED' }), '1.0.0');
  refuses(() => addRelease(dist, again.entry, again.packed.zip), /Version 1\.0\.0 is already released: a version is never written twice\. Raise "version"/);
  refuses(() => addRelease(dist, a.entry), /Version 1\.0\.0 is already released/);
  assert.equal(fs.readFileSync(path.join(dist, 'index.json'), 'utf8'), before);
  assert.ok(fs.readFileSync(path.join(dist, 'v1.0.0', 'fpvos-mod.zip')).equals(a.packed.zip));
  // (its folder is there though the index does not name it: still refused, and nothing in it is touched)
  const b = releaseOf(script({ version: '1.1.0' }), '1.1.0');
  fs.mkdirSync(path.join(dist, 'v1.1.0'));
  fs.writeFileSync(path.join(dist, 'v1.1.0', 'fpvos-mod.zip'), 'what was there');
  refuses(() => addRelease(dist, b.entry, b.packed.zip), /Version 1\.1\.0 is already released/);
  assert.equal(fs.readFileSync(path.join(dist, 'v1.1.0', 'fpvos-mod.zip'), 'utf8'), 'what was there');
});

test('the index: an entry that is not the zip\'s, or not this mod\'s, is refused', () => {
  const dist = folder();
  const a = releaseOf(script({ version: '1.0.0' }), '1.0.0');
  refuses(() => addRelease(dist, { ...a.entry, tag: 'v1.0.1' }, a.packed.zip), /its "tag" must be "v1\.0\.0"/);
  refuses(() => addRelease(dist, { ...a.entry, version: '1.0.1', tag: 'v1.0.1', zip: 'v1.0.1/fpvos-mod.zip' }, a.packed.zip), /The tag is "v1\.0\.1" and mod\.json's "version" is "1\.0\.0"/);
  refuses(() => addRelease(dist, { ...a.entry, sha256: '0'.repeat(64) }, a.packed.zip), /The entry is not this zip's: its "sha256"/);
  refuses(() => addRelease(dist, { ...a.entry, size: a.entry.size + 1 }, a.packed.zip), /The entry is not this zip's: its "size"/);
  refuses(() => addRelease(dist, { ...a.entry, devices: ['soc:ar9311'] }, a.packed.zip), /The entry is not this zip's: its "devices"/);
  refuses(() => addRelease(dist, a.entry, Buffer.concat([a.packed.zip, B('x')])), /not laid out as a released mod's is/);
  refuses(() => addRelease(dist, a.entry), /There is no index\.json in .* yet: a mod's first release needs --zip/);
  assert.deepEqual(fs.readdirSync(dist), []);

  addRelease(dist, a.entry, a.packed.zip);
  const other = releaseOf(script({ id: 'sky-lines', version: '2.0.0' }), '2.0.0');
  refuses(() => addRelease(dist, other.entry, other.packed.zip), /holds the releases of "ring-rush": a release of "sky-lines" cannot go in it/);
  const kind = releaseOf(theme({ id: 'ring-rush', version: '2.0.0' }), '2.0.0');
  refuses(() => addRelease(dist, kind.entry, kind.packed.zip), /a mod keeps its kind/);
  fs.writeFileSync(path.join(dist, 'index.json'), '{ "format": 1 }');
  const b = releaseOf(script({ version: '1.1.0' }), '1.1.0');
  refuses(() => addRelease(dist, b.entry, b.packed.zip), /index\.json is not right, so nothing was added to it/);
});

test('the index without the zip: only the entry is written, and the index must be there', () => {
  const dist = folder();
  const a = releaseOf(script({ version: '1.0.0' }), '1.0.0'), b = releaseOf(script({ version: '1.1.0' }), '1.1.0');
  addRelease(dist, a.entry, a.packed.zip);
  fs.mkdirSync(path.join(dist, 'v1.1.0'));
  fs.writeFileSync(path.join(dist, 'v1.1.0', 'fpvos-mod.zip'), b.packed.zip);          // (the caller's own copy)
  assert.deepEqual(addRelease(dist, b.entry).releases.map((r) => r.version), ['1.1.0', '1.0.0']);
  assert.deepEqual(JSON.parse(fs.readFileSync(path.join(dist, 'v1.1.0', 'fpvos-mod.json'), 'utf8')), b.entry);
  refuses(() => addRelease(dist, b.entry), /Version 1\.1\.0 is already released/);
});

// ---- as a command
test('the command: pack, info, entry, index, and how each ends', () => {
  const dir = write(folder(), script({}, { 'assets/a.mesh': B('abc'), '.gitignore': B('x'), 'notes.txt': B('n') })), out = folder(), zip = path.join(out, 'made', 'fpvos-mod.zip');
  const packed = packFolder(dir);
  let r = cli(dir, '--out', zip, '--tag', 'v1.2.0');
  assert.equal(r.status, 0, r.stderr);
  assert.ok(fs.readFileSync(zip).equals(packed.zip));
  assert.match(r.stdout, /ring-rush 1\.2\.0 \(ar-game, luau\)/);
  assert.match(r.stdout, /files {4}3: mod\.json assets\/a\.mesh main\.luau/);
  assert.match(r.stdout, /left out 1: notes\.txt/);
  assert.match(r.stdout, new RegExp(`size {5}${packed.size} bytes`));
  assert.match(r.stdout, new RegExp(`sha256 {3}${packed.sha256}`));

  r = cli(dir, '--out', path.join(out, 'no.zip'), '--tag', 'v9.9.9');
  assert.equal(r.status, 1);
  assert.match(r.stderr, /^pack\.mjs: The tag is "v9\.9\.9" and mod\.json's "version" is "1\.2\.0"/);
  assert.equal(fs.existsSync(path.join(out, 'no.zip')), false);

  r = cli('--info', dir, '--tag', 'v1.2.0');
  assert.equal(r.status, 0, r.stderr);
  assert.deepEqual(JSON.parse(r.stdout), { id: 'ring-rush', kind: 'ar-game', name: 'RING RUSH', version: '1.2.0', engine: 'luau', api: '2.0', devices: ['soc:rk3568'], chips: ['rk3568'] });
  assert.equal(cli('--info', dir, '--tag', 'v1.2.1').status, 1);
  // (--info reads mod.json only: an older way is refused here, before anything is packed)
  r = cli('--info', write(folder(), { 'mod.json': B(JSON.stringify(manifest({ engine: 'program' }))) }));
  assert.equal(r.status, 1);
  assert.match(r.stderr, /ModKit does not take a mod with a program of its own/);

  r = cli('--entry', dir, '--zip', zip, '--tag', 'v1.2.0', '--commit', COMMIT, '--date', '2026-12-30');
  assert.equal(r.status, 0, r.stderr);
  const entry = JSON.parse(r.stdout), entryFile = path.join(out, 'entry.json');
  assert.deepEqual(entry, entryOf(packed, { tag: 'v1.2.0', commit: COMMIT, date: '2026-12-30' }));
  fs.writeFileSync(entryFile, r.stdout);
  fs.writeFileSync(path.join(dir, 'assets', 'a.mesh'), 'changed since');
  r = cli('--entry', dir, '--zip', zip, '--tag', 'v1.2.0', '--commit', COMMIT);
  assert.equal(r.status, 1);
  assert.match(r.stderr, /is not what .* packs to now .* Pack it again\./);

  const dist = folder();
  r = cli('--index', dist, '--entry', entryFile, '--zip', zip);
  assert.equal(r.status, 0, r.stderr);
  assert.match(r.stdout, /ring-rush: 1 release, the highest 1\.2\.0/);
  assert.deepEqual(JSON.parse(fs.readFileSync(path.join(dist, 'index.json'), 'utf8')).releases, [entry]);
  r = cli('--index', dist, '--entry', entryFile, '--zip', zip);
  assert.equal(r.status, 1);
  assert.match(r.stderr, /^pack\.mjs: Version 1\.2\.0 is already released/);
  assert.equal(cli('--index', path.join(dist, 'not-there'), '--entry', entryFile).status, 1);

  for (const wrong of [[], ['--out', 'x.zip'], [dir, dir], [dir, '--unknown'], [dir, '--out'], ['--entry', dir], ['--entry', dir, '--zip', zip, '--tag', 'v1.2.0'], ['--index', dist], ['--info'], [dir, '--tag', 'v1', '--tag', 'v2']]) {
    r = cli(...wrong);
    assert.equal(r.status, 2, wrong.join(' '));
    assert.match(r.stderr, /^usage: pack\.mjs/);
  }
  r = cli(path.join(tmp, 'not-there'));
  assert.deepEqual([r.status, r.stderr], [1, `pack.mjs: There is no folder ${path.join(tmp, 'not-there')}.\n`]);
});

test('the command in a GitHub workflow says the same words on the run\'s page', () => {
  const dir = write(folder(), script({ version: 'one' }));
  const r = spawnSync(process.execPath, [PACK, dir], { encoding: 'utf8', env: { ...process.env, GITHUB_ACTIONS: 'true' } });
  assert.equal(r.status, 1);
  assert.match(r.stdout, /^::error title=fpvOS ModKit::mod\.json: "version" must be three numbers/);
});

test('readManifest gives what the other tools read', () => {
  const m = readManifest(JSON.stringify(manifest({ name: '  RING RUSH ', devices: ['caddx-ascent-vrx-pro', 'soc:rk3568', 'soc:ar9311'], author: 'A'.repeat(60) })));
  assert.deepEqual([m.name, m.chips, m.author.length, m.help], ['RING RUSH', ['rk3568', 'ar9311'], 48, 'Rings come up ahead. Fly through them. It cannot see trees.']);
});
