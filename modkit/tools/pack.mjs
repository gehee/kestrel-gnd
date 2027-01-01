#!/usr/bin/env node
// fpvOS ModKit's packer: a mod's folder as the one file a release is, fpvos-mod.zip, and the lines
// that name that release on the mod's "dist" branch.
//
//   pack.mjs <mod folder> [--out fpvos-mod.zip] [--tag v1.2.0]
//       checks mod.json and the files, writes the zip, prints its size and SHA-256
//   pack.mjs --info <mod folder> [--tag v1.2.0]
//       checks mod.json only and prints what it says (before anything is packed)
//   pack.mjs --entry <mod folder> --zip <zip> --tag v1.2.0 --commit <40 hex> [--date YYYY-MM-DD]
//       prints the release's entry: what dist/v1.2.0/fpvos-mod.json holds
//   pack.mjs --index <dist folder> --entry <entry.json> [--zip <zip>]
//       puts the release in <dist>: v1.2.0/fpvos-mod.json, index.json (highest version first) and,
//       with --zip, v1.2.0/fpvos-mod.zip. Refuses a version that is already there
//
// It ends with 0 when done, 1 when the mod or the release is not right, 2 when asked wrongly.
//
// The zip is the same bytes from the same files, whoever packs them: every entry stored, mod.json
// first, then the other files in byte order of their names, every date 1980-01-01. The fpvOS
// Companion packs the same way, so it can pack a script mod's files at a tag and see that it gets
// the released zip's SHA-256. The value both test against is in test/pack.test.mjs.
//
// Node 18 or later, and nothing else. Also a module: see the exports.
import fs from 'node:fs';
import path from 'node:path';
import { createHash } from 'node:crypto';
import { fileURLToPath } from 'node:url';

// ---- the limits: the goggles' own, refused here first
export const LIMITS = {
  zip: 32 << 20,           // the zip
  files: 200,              // how many files
  file: 2 << 20,           // one file
  binFile: 4 << 20,        // one file under bin/
  model: 32 << 20,         // a model or a picture under assets/
  unpacked: 64 << 20,      // all of them
  manifest: 32 << 10,      // mod.json
  script: 256 << 10,       // one .luau
  cover: 400 << 10,        // one cover
  scripts: 1 << 20,        // all the .luau
  releases: 500,           // how many releases an index.json may name
};
export const KINDS = ['ar-game', 'theme'];
export const ENGINES = ['luau', 'program'];
// A mod is a script for this ModKit's API. The two older ways - a script for API 1.x, and a program of its own - are
// not taken from an author any more. (old.ways = true: the tests of what is still in here for the games that were such mods.)
export const API_NOW = '2.0', old = { ways: false };
export const ZIP_NAME = 'fpvos-mod.zip', ENTRY_NAME = 'fpvos-mod.json', INDEX_NAME = 'index.json';

const NAME = /^[A-Za-z0-9_.\/-]{1,120}$/;
const ID = /^[a-z0-9][a-z0-9-]{0,30}[a-z0-9]$/;
const VERSION = /^(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})$/;
const DEVICE = /^(soc:)?[a-z0-9][a-z0-9-]{0,47}$/;
const SOC = /^[a-z0-9][a-z0-9-]{0,31}$/;
const API = /^\d{1,3}\.\d{1,3}$/;
// Left out of every mod: these folders at its top, and pictures, videos and archives anywhere.
const LEFT_FOLDERS = /^(shots|screenshots|docs|test|tests|node_modules|src|build)\//i;
const LEFT_KINDS = /\.(png|jpe?g|gif|webp|mp4|mov|zip|gz|xz|7z)$/i;

// What is wrong with the mod or the release, in words for its author.
export class PackError extends Error {}
const no = (text) => { throw new PackError(text); };
const said = (v) => (v === undefined ? 'it is missing' : `it is ${JSON.stringify(v)}`.slice(0, 80));
const kb = (n) => (n >= 1 << 20 ? `${(n / (1 << 20)).toFixed(1)} MB` : n >= 1 << 10 ? `${Math.ceil(n / 1024)} KB` : `${n} bytes`);

// ---- small tools
const CRC = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();
export function crc32(bytes) {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.length; i++) c = CRC[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}
export const sha256 = (bytes) => createHash('sha256').update(bytes).digest('hex');
// Byte order of two names, as the zip has them.
export const byName = (a, b) => Buffer.compare(Buffer.from(a, 'utf8'), Buffer.from(b, 'utf8'));
// 1.10.0 is after 1.9.0. (Both three numbers: VERSION.)
export function compareVersions(a, b) {
  const x = a.split('.').map(Number), y = b.split('.').map(Number);
  return x[0] - y[0] || x[1] - y[1] || x[2] - y[2];
}
const today = () => new Date().toISOString().slice(0, 10);
const isDate = (d) => typeof d === 'string' && /^\d{4}-\d{2}-\d{2}$/.test(d) && !Number.isNaN(Date.parse(`${d}T00:00:00Z`)) && new Date(`${d}T00:00:00Z`).toISOString().slice(0, 10) === d;

// ---- what a mod is made of
// Whether a file of the mod's folder goes in the zip, by its name inside the folder ("assets/a.mesh").
// In: mod.json, *.luau beside it, its covers, its sounds (sounds.json, and *.wav under sounds/), assets/**, bin/**, README.md, LICENSE*. Out: every name
// that starts with a dot, the folders of LEFT_FOLDERS, and other pictures, videos and archives.
// A cover is the mod's picture on the goggles' AR page: cover.jpg beside mod.json, and
// cover-<option>-<n>.jpg for an option's value. (A file called cover... that is no .jpg is left out;
// cover.luau is a script like any other.)
export const isCover = (name) => /^cover[^/]*\.[^/]*$/.test(name) && !name.endsWith('.luau');
// A JPEG's [width, height], from its own head; null: not one, or of a kind the goggles do not read.
export function jpegSize(d) {
  if (d.length < 4 || d[0] !== 0xff || d[1] !== 0xd8) return null;
  for (let i = 2; i + 9 < d.length;) {
    if (d[i] !== 0xff) return null;
    const mark = d[i + 1];
    if (mark === 0xff) { i++; continue; }   // (filling)
    if (mark >= 0xc0 && mark <= 0xc2) {     // its frame: sequential or progressive
      const h = d[i + 5] << 8 | d[i + 6], w = d[i + 7] << 8 | d[i + 8];
      return w > 0 && h > 0 ? [w, h] : null;
    }
    if (mark === 0xda || mark === 0xd9 || (mark >= 0xc3 && mark <= 0xcf && ![0xc4, 0xc8, 0xcc].includes(mark))) return null;
    const len = d[i + 2] << 8 | d[i + 3];
    if (len < 2) return null;
    i += 2 + len;
  }
  return null;
}
// Why the goggles would not show this cover; '': they do. One that cannot be shown is left out of the
// zip and said, and the mod is a mod all the same: it is only its picture. (The goggles' own rule,
// armod/package.cpp, and the Companion's.)
const COVER_LEAST = [320, 180], COVER_MOST = [1280, 720];
export function coverProblem(name, data) {
  if (!name.endsWith('.jpg')) return 'a cover is a JPEG named cover.jpg';
  if (data.length > LIMITS.cover) return `it is over ${LIMITS.cover >> 10} KB`;
  const size = jpegSize(data);
  if (!size) return 'it is not a JPEG the goggles can read';
  if (size.some((n, i) => n < COVER_LEAST[i] || n > COVER_MOST[i])) return `it is ${size.join(' x ')}: from ${COVER_LEAST.join(' x ')} to ${COVER_MOST.join(' x ')}`;
  return '';
}
// A picture the mod draws (assets.picture), or a model: they may be larger than other files.
const isPicture = (name) => /^assets\/.*\.(png|jpe?g)$/i.test(name);
const mostOf = (name) => (name.startsWith('bin/') ? LIMITS.binFile : isPicture(name) || /^assets\/.*\.glb$/i.test(name) ? LIMITS.model : LIMITS.file);
const under = (name) => (name.startsWith('bin/') ? 'under bin/ ' : isPicture(name) || /\.glb$/i.test(name) ? 'of this kind ' : '');
export function goesIn(name) {
  const parts = name.split('/');
  if (parts.some((p) => p === '' || p.startsWith('.'))) return false;
  if (isCover(name)) return name.endsWith('.jpg');
  if (LEFT_FOLDERS.test(name) || (LEFT_KINDS.test(name) && !isPicture(name))) return false;
  if (parts.length === 1) return name === 'mod.json' || name === 'sounds.json' || name === 'README.md' || name.endsWith('.luau') || name.startsWith('LICENSE');
  return parts[0] === 'assets' || parts[0] === 'bin' || (parts[0] === 'sounds' && name.endsWith('.wav'));
}

// mod.json's text as { format, kind, id, name, version, author, engine ('' for a theme), api ('' when
// it names none), devices, chips: the chips "devices" names as "soc:<chip>", help: its card's help }.
export function readManifest(text) {
  let m;
  try { m = JSON.parse(text); } catch (e) { no(`mod.json is not JSON that can be read: ${e.message}`); }
  if (!m || typeof m !== 'object' || Array.isArray(m)) no('mod.json must be one { ... } with the mod\'s "format", "kind", "id", "name", "version" and "devices".');
  if (m.format !== 1) no(`mod.json: "format" must be the number 1 (${said(m.format)}).`);
  if (m.kind === 'mode' || m.kind === undefined) no(`mod.json: "kind" must say what the mod is, "ar-game" or "theme" (${said(m.kind)}; the older "mode" is written "ar-game").`);
  if (!KINDS.includes(m.kind)) no(`mod.json: "kind" must be "ar-game" or "theme" (${said(m.kind)}). A newer kind needs a newer ModKit.`);
  if (typeof m.id !== 'string' || !ID.test(m.id)) no(`mod.json: "id" must be 2 to 32 of a-z 0-9 and -, with no - first or last, like "ten-rings" (${said(m.id)}).`);
  if (typeof m.name !== 'string' || !m.name.trim()) no(`mod.json: "name" must be the mod's name as the pilot reads it, like "TEN RINGS" (${said(m.name)}).`);
  if ([...m.name.trim()].length > 24 || /[\u0000-\u001f\u007f]/.test(m.name)) no(`mod.json: "name" must be one line of 24 characters at the most (it has ${[...m.name.trim()].length}).`);
  if (typeof m.version !== 'string' || !VERSION.test(m.version)) no(`mod.json: "version" must be three numbers, like "1.0.0" (${said(m.version)}).`);
  if (!Array.isArray(m.devices) || !m.devices.length) no('mod.json: "devices" must list where the mod runs, like ["soc:rk3568"] or ["caddx-ascent-vrx-pro"].');
  if (m.devices.length > 32) no('mod.json: "devices" lists over 32 receivers or chips.');
  for (const d of m.devices) if (typeof d !== 'string' || !DEVICE.test(d)) no(`mod.json: "devices" has ${JSON.stringify(d).slice(0, 60)}: each is a receiver's name ("caddx-ascent-vrx-pro") or a chip ("soc:rk3568").`);
  if (new Set(m.devices).size !== m.devices.length) no('mod.json: "devices" names the same one twice.');
  if (m.api !== undefined && (typeof m.api !== 'string' || !API.test(m.api))) no(`mod.json: "api" must be two numbers in quotes, like "1.0" (${said(m.api)}).`);
  if (m.kind === 'ar-game') {
    if (!ENGINES.includes(m.engine)) no(`mod.json: an AR game's "engine" must be "luau": its rules are in main.luau (${said(m.engine)}).`);
    if (!old.ways) {
      if (m.engine === 'program') no('mod.json: "engine" is "program": ModKit does not take a mod with a program of its own. Write its rules in main.luau, with "engine": "luau".');
      const api = Number((m.api ?? '0').split('.')[0]), now = Number(API_NOW.split('.')[0]);
      if (api < now) no(`mod.json: "api" must be "${API_NOW}" (${said(m.api)}): a mod made for an older ModKit is not taken any more. ModKit's GUIDE.md shows how one is written now.`);
      if (api > now) no(`mod.json: "api" is "${m.api}" and this ModKit is ${API_NOW}: release it with a newer ModKit (the tag your release.yml names).`);
    }
  } else if ('engine' in m) no('mod.json: a theme runs no code, so it has no "engine". Take that key out.');
  const text1 = (v, most) => (typeof v === 'string' ? [...v.replace(/[\u0000-\u001f\u007f]+/g, ' ').trim()].slice(0, most).join('') : '');
  return {
    format: 1, kind: m.kind, id: m.id, name: m.name.trim(), version: m.version, author: text1(m.author, 48),
    engine: m.kind === 'ar-game' ? m.engine : '', api: m.api ?? '', devices: [...m.devices],
    chips: m.devices.filter((d) => d.startsWith('soc:')).map((d) => d.slice(4)),
    help: text1(m.card && typeof m.card === 'object' ? m.card.help : '', 600),
  };
}

// The chips a mod's files have a built program for: bin/<chip>/main.
export function builtFor(names) {
  const socs = [];
  for (const n of names) {
    const p = n.split('/');
    if (p.length === 3 && p[0] === 'bin' && p[2] === 'main' && !socs.includes(p[1])) socs.push(p[1]);
  }
  return socs.sort(byName);
}

// ---- the zip
// The zip of these files, [{ name, data }], in the order given, laid out as every side lays it out:
// stored, version 20, flags 0x0800 (names are UTF-8), 1980-01-01, no extra field, no comment.
export function zipOf(files) {
  const parts = [], central = [];
  let offset = 0;
  for (const f of files) {
    const name = Buffer.from(f.name, 'utf8'), data = f.data, crc = crc32(data);
    const fields = Buffer.alloc(26);        // the ten fields a local header and a central record share
    fields.writeUInt16LE(20, 0); fields.writeUInt16LE(0x0800, 2); fields.writeUInt16LE(0, 4); fields.writeUInt16LE(0, 6); fields.writeUInt16LE(0x21, 8);
    fields.writeUInt32LE(crc, 10); fields.writeUInt32LE(data.length, 14); fields.writeUInt32LE(data.length, 18); fields.writeUInt16LE(name.length, 22); fields.writeUInt16LE(0, 24);
    const local = Buffer.alloc(4); local.writeUInt32LE(0x04034b50, 0);
    const head = Buffer.alloc(6); head.writeUInt32LE(0x02014b50, 0); head.writeUInt16LE(20, 4);
    const tail = Buffer.alloc(14); tail.writeUInt32LE(offset, 10);
    parts.push(local, fields, name, data);
    central.push(head, fields, tail, name);
    offset += 30 + name.length + data.length;
  }
  const size = central.reduce((n, b) => n + b.length, 0), end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0); end.writeUInt16LE(files.length, 8); end.writeUInt16LE(files.length, 10); end.writeUInt32LE(size, 12); end.writeUInt32LE(offset, 16);
  return Buffer.concat([...parts, ...central, end]);
}

// A zip's files, [{ name, data }], when it is laid out exactly as zipOf lays it out; a PackError when
// it is not (deflated entries, another order, other dates, anything added).
export function readZip(bytes) {
  const bad = (why) => no(`The zip is not laid out as a released mod's is (${why}): it was not made by ModKit's packer.`);
  if (bytes.length < 22 || bytes.readUInt32LE(bytes.length - 22) !== 0x06054b50) bad('its last 22 bytes are not a zip\'s end');
  const count = bytes.readUInt16LE(bytes.length - 12), size = bytes.readUInt32LE(bytes.length - 10), start = bytes.readUInt32LE(bytes.length - 6);
  if (count > LIMITS.files) bad(`it has over ${LIMITS.files} files`);
  if (start + size !== bytes.length - 22) bad('its list of files is not where the end says');
  const files = [];
  let at = start, total = 0;
  for (let i = 0; i < count; i++) {
    if (at + 46 > bytes.length - 22 || bytes.readUInt32LE(at) !== 0x02014b50) bad('its list of files is cut short');
    const method = bytes.readUInt16LE(at + 10), packed = bytes.readUInt32LE(at + 20), length = bytes.readUInt32LE(at + 24), n = bytes.readUInt16LE(at + 28);
    const extra = bytes.readUInt16LE(at + 30), comment = bytes.readUInt16LE(at + 32), offset = bytes.readUInt32LE(at + 42);
    if (method !== 0 || packed !== length) bad('a file in it is deflated, and every one is stored');
    if (extra || comment || at + 46 + n > bytes.length - 22) bad('a file in it has more than its name');
    const name = bytes.subarray(at + 46, at + 46 + n).toString('utf8');
    if (offset + 30 + n + length > start) bad('a file in it is not where the list says');
    if ((total += length) > LIMITS.unpacked) bad(`it holds over ${kb(LIMITS.unpacked)}`);
    files.push({ name, data: bytes.subarray(offset + 30 + n, offset + 30 + n + length) });
    at += 46 + n;
  }
  if (!zipOf(files).equals(bytes)) bad('its bytes are not the ones the same files give');
  return files;
}

// ---- a mod, checked and packed
// From its files by their names inside the mod, { name: Buffer }, whatever else is among them:
// { manifest, zip, sha256, size, names: what is in the zip in its order, left: what was left out,
// socs: the chips a program mod is built for, notes: what is said of a cover that cannot be shown (it is
// among those left out) }. A PackError says what is wrong.
export function packFiles(all) {
  if (!all['mod.json']) no('There is no mod.json in it: a mod is a folder with mod.json at its top.');
  if (all['mod.json'].length > LIMITS.manifest) no(`mod.json is ${kb(all['mod.json'].length)}: ${kb(LIMITS.manifest)} at the most.`);
  const manifest = readManifest(all['mod.json'].toString('utf8'));
  const names = [], left = [], notes = [];
  for (const name of Object.keys(all)) {
    const bad = isCover(name) ? coverProblem(name, all[name]) : '';
    if (bad) notes.push(`"${name}" is not shown: ${bad}.`);
    (goesIn(name) && !bad ? names : left).push(name);
  }
  notes.sort();
  names.sort(byName); left.sort(byName);
  for (const name of names) if (!NAME.test(name)) no(`"${name}": a file's name may only have A-Z a-z 0-9 _ - . and /, 120 at the most. Rename it.`);
  if (names.length > LIMITS.files) no(`It has ${names.length} files: a mod has ${LIMITS.files} at the most.`);
  let total = 0, scripts = 0;
  for (const name of names) {
    const size = all[name].length, most = mostOf(name);
    if (size > most) no(`${name} is ${kb(size)}: a file ${under(name)}is ${kb(most)} at the most.`);
    if (name.endsWith('.luau')) {
      if (size > LIMITS.script) no(`${name} is ${kb(size)}: a script is ${kb(LIMITS.script)} at the most.`);
      scripts += size;
    }
    total += size;
  }
  if (scripts > LIMITS.scripts) no(`Its scripts are ${kb(scripts)} together: ${kb(LIMITS.scripts)} at the most.`);
  if (total > LIMITS.unpacked) no(`Its files are ${kb(total)} together: ${kb(LIMITS.unpacked)} at the most.`);
  const socs = builtFor(names);
  if (names.some((n) => n.startsWith('bin/pc/'))) no('bin/pc/ is in it: a build for your own computer is never released. The checker takes it from build/pc/main; delete bin/pc.');
  for (const soc of socs) if (!SOC.test(soc)) no(`bin/${soc}/main: a chip's folder is named like "rk3568" (a-z 0-9 -).`);
  if (manifest.kind === 'ar-game' && manifest.engine === 'luau') {
    if (!names.includes('main.luau')) no('There is no main.luau beside mod.json: with "engine": "luau" that is where the game\'s rules are.');
  } else if (manifest.kind === 'ar-game') {
    if (!socs.length) no('There is no built program in it: with "engine": "program" a mod has bin/<chip>/main for at least one chip, like bin/rk3568/main. Build it first (modkit/sdk/build.sh).');
  } else {
    const script = names.find((n) => /\.luau$/i.test(n));
    if (script) no(`A theme runs no code: this one has a script in it (${script}). Take it out.`);
    if (names.some((n) => n.startsWith('bin/'))) no('A theme runs no code: this one has programs in it (bin/). Take them out.');
  }
  const order = ['mod.json', ...names.filter((n) => n !== 'mod.json')];
  const zip = zipOf(order.map((name) => ({ name, data: all[name] })));
  if (zip.length > LIMITS.zip) no(`The zip is ${kb(zip.length)}: ${kb(LIMITS.zip)} at the most.`);
  return { manifest, zip, sha256: sha256(zip), size: zip.length, names: order, left, socs, notes };
}

// Every file of a folder by its name inside it, { name: { size, link } }: not what starts with a
// dot, and not into the folders that are left out anyway.
function listFolder(dir) {
  const found = {};
  const walk = (at, prefix) => {
    for (const e of fs.readdirSync(at, { withFileTypes: true })) {
      if (e.name.startsWith('.')) continue;
      const name = prefix + e.name, full = path.join(at, e.name);
      if (e.isSymbolicLink()) { found[name] = { size: 0, link: true }; continue; }
      if (e.isDirectory()) { if (!LEFT_FOLDERS.test(`${name}/`)) walk(full, `${name}/`); continue; }
      if (e.isFile()) found[name] = { size: fs.lstatSync(full).size, link: false };
    }
  };
  walk(dir, '');
  return found;
}

// A mod's folder, checked and packed: what packFiles gives.
export function packFolder(dir) {
  let stat;
  try { stat = fs.statSync(dir); } catch { no(`There is no folder ${dir}.`); }
  if (!stat.isDirectory()) no(`${dir} is not a folder: give the mod's folder, the one with mod.json in it.`);
  const found = listFolder(dir), all = {};
  for (const [name, f] of Object.entries(found)) {
    // (a link under assets/ or bin/ could be a folder: its own name says whether it would go in)
    if (f.link) { if (goesIn(name) || name === 'assets' || name === 'bin') no(`${name} is a link: a mod holds files, not links. Put the file itself there.`); continue; }
    if (!goesIn(name)) { all[name] = Buffer.alloc(0); continue; }        // (left out: only its name is wanted)
    if (isCover(name) && f.size > LIMITS.cover) { all[name] = Buffer.alloc(LIMITS.cover + 1); continue; }   // (too large to be shown: said, not read)
    const most = mostOf(name);
    if (f.size > most) no(`${name} is ${kb(f.size)}: a file ${under(name)}is ${kb(most)} at the most.`);
    all[name] = fs.readFileSync(path.join(dir, ...name.split('/')));
  }
  return packFiles(all);
}

// ---- a release's entry, and the index of a dist branch
// The tag a version is released under.
export function checkTag(version, tag) {
  if (tag !== `v${version}`) no(`The tag is ${JSON.stringify(tag)} and mod.json's "version" is "${version}": the tag must be v${version}. Change "version" in mod.json, or tag v${version}.`);
}

// One release as dist/index.json and dist/vX.Y.Z/fpvos-mod.json name it, from a packed mod (packFiles).
export function entryOf(packed, { tag, commit, date = today() }) {
  const m = packed.manifest;
  checkTag(m.version, tag);
  if (typeof commit !== 'string' || !/^[0-9a-f]{40}$/.test(commit)) no(`--commit must be the 40 hex digits of the commit the tag names (${said(commit)}).`);
  if (!isDate(date)) no(`--date must be a day written YYYY-MM-DD, like 2026-12-30 (${said(date)}).`);
  return {
    version: m.version, tag, commit, zip: `${tag}/${ZIP_NAME}`, sha256: packed.sha256, size: packed.size, api: m.api, engine: m.engine,
    devices: [...m.devices], socs: m.engine === 'program' ? [...packed.socs] : [...m.chips], date,
  };
}

// An entry read from somewhere (ours or somebody else's), as an entry with only its own keys in
// their order; a PackError says what is not right in it. `kind` is the mod's.
export function checkEntry(e, kind) {
  const at = e && typeof e.version === 'string' ? `release ${e.version.slice(0, 20)}` : 'a release';
  if (!e || typeof e !== 'object' || Array.isArray(e)) no('a release is not a { ... } with its version, tag and zip.');
  if (typeof e.version !== 'string' || !VERSION.test(e.version)) no(`a release's "version" must be three numbers, like "1.0.0" (${said(e.version)}).`);
  if (e.tag !== `v${e.version}`) no(`${at}: its "tag" must be "v${e.version}" (${said(e.tag)}).`);
  if (typeof e.commit !== 'string' || !/^[0-9a-f]{40}$/.test(e.commit)) no(`${at}: its "commit" must be 40 hex digits.`);
  if (e.zip !== `${e.tag}/${ZIP_NAME}`) no(`${at}: its "zip" must be "${e.tag}/${ZIP_NAME}" (${said(e.zip)}).`);
  if (typeof e.sha256 !== 'string' || !/^[0-9a-f]{64}$/.test(e.sha256)) no(`${at}: its "sha256" must be 64 hex digits.`);
  if (!Number.isInteger(e.size) || e.size < 22 || e.size > LIMITS.zip) no(`${at}: its "size" must be the zip's bytes, ${kb(LIMITS.zip)} at the most (${said(e.size)}).`);
  if (typeof e.api !== 'string' || (e.api !== '' && !API.test(e.api))) no(`${at}: its "api" must be two numbers, like "1.0", or "" (${said(e.api)}).`);
  if (kind === 'ar-game' ? !ENGINES.includes(e.engine) : e.engine !== '') no(`${at}: its "engine" must be ${kind === 'ar-game' ? '"luau" or "program"' : '"" for a theme'} (${said(e.engine)}).`);
  if (!Array.isArray(e.devices) || !e.devices.length || e.devices.length > 32 || e.devices.some((d) => typeof d !== 'string' || !DEVICE.test(d))) no(`${at}: its "devices" must list receivers or chips, like ["soc:rk3568"].`);
  if (!Array.isArray(e.socs) || e.socs.length > 32 || e.socs.some((s) => typeof s !== 'string' || !SOC.test(s))) no(`${at}: its "socs" must list chips, like ["rk3568"].`);
  if (e.engine === 'program' && !e.socs.length) no(`${at}: a program mod's "socs" must name at least one chip it is built for.`);
  if (!isDate(e.date)) no(`${at}: its "date" must be a day written YYYY-MM-DD (${said(e.date)}).`);
  return { version: e.version, tag: e.tag, commit: e.commit, zip: e.zip, sha256: e.sha256, size: e.size, api: e.api, engine: e.engine, devices: [...e.devices], socs: [...e.socs], date: e.date };
}

// A dist branch's index.json, read from somewhere: { format, id, kind, name, releases: highest
// version first }, with only its own keys; a PackError says what is not right in it.
export function checkIndex(x) {
  if (!x || typeof x !== 'object' || Array.isArray(x)) no('index.json is not a { ... } with "format", "id", "kind", "name" and "releases".');
  if (x.format !== 1) no(`index.json: "format" must be the number 1 (${said(x.format)}).`);
  if (typeof x.id !== 'string' || !ID.test(x.id)) no(`index.json: "id" must be a mod's id, 2 to 32 of a-z 0-9 and - (${said(x.id)}).`);
  if (!KINDS.includes(x.kind)) no(`index.json: "kind" must be "ar-game" or "theme" (${said(x.kind)}).`);
  if (typeof x.name !== 'string' || !x.name.trim() || [...x.name].length > 24 || /[\u0000-\u001f\u007f]/.test(x.name)) no('index.json: "name" must be the mod\'s name, one line of 24 characters at the most.');
  if (!Array.isArray(x.releases)) no('index.json: "releases" must be the list of its releases.');
  if (x.releases.length > LIMITS.releases) no(`index.json names over ${LIMITS.releases} releases.`);
  const releases = x.releases.map((e) => checkEntry(e, x.kind));
  const seen = new Set();
  for (const e of releases) {
    if (seen.has(e.version)) no(`index.json names release ${e.version} twice.`);
    seen.add(e.version);
  }
  releases.sort((a, b) => compareVersions(b.version, a.version));
  return { format: 1, id: x.id, kind: x.kind, name: x.name.trim(), releases };
}

const sameJson = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const pretty = (x) => `${JSON.stringify(x, null, 2)}\n`;

// Puts a release in a dist folder: v1.2.0/fpvos-mod.json, index.json and, when the zip is given,
// v1.2.0/fpvos-mod.zip. With the zip, the mod's id, kind and name are read from it and the entry
// must be that zip's; without, index.json must be there already and the zip is the caller's to
// copy. A version is never written twice. Gives the new index.
export function addRelease(dist, entry, zipBytes = null) {
  let known = null;
  const indexPath = path.join(dist, INDEX_NAME);
  if (fs.existsSync(indexPath)) {
    try { known = checkIndex(JSON.parse(fs.readFileSync(indexPath, 'utf8'))); } catch (e) { no(`${indexPath} is not right, so nothing was added to it: ${e.message}`); }
  }
  let head;
  if (zipBytes) {
    const files = Object.fromEntries(readZip(zipBytes).map((f) => [f.name, Buffer.from(f.data)]));
    const packed = packFiles(files);
    if (!packed.zip.equals(zipBytes)) no('The zip is not what its own files pack to: it was not made by ModKit\'s packer.');
    const e = checkEntry(entry, packed.manifest.kind);
    const own = entryOf(packed, { tag: e.tag, commit: e.commit, date: e.date });
    for (const k of Object.keys(own)) if (!sameJson(own[k], e[k])) no(`The entry is not this zip's: its "${k}" is ${JSON.stringify(e[k]).slice(0, 80)} and the zip gives ${JSON.stringify(own[k]).slice(0, 80)}.`);
    head = { id: packed.manifest.id, kind: packed.manifest.kind, name: packed.manifest.name };
  } else {
    if (!known) no(`There is no ${INDEX_NAME} in ${dist} yet: a mod's first release needs --zip, to read its id, kind and name from.`);
    head = { id: known.id, kind: known.kind, name: known.name };
  }
  const e = checkEntry(entry, head.kind);
  if (known && known.id !== head.id) no(`${dist} holds the releases of "${known.id}": a release of "${head.id}" cannot go in it. One repository is one mod.`);
  if (known && known.kind !== head.kind) no(`"${head.id}" was released as ${known.kind} and this release says ${head.kind}: a mod keeps its kind.`);
  const again = `Version ${e.version} is already released: a version is never written twice. Raise "version" in mod.json and tag the new number.`;
  if (known && known.releases.some((r) => r.version === e.version)) no(again);
  const folder = path.join(dist, e.tag);
  if (zipBytes ? fs.existsSync(folder) : fs.existsSync(path.join(folder, ENTRY_NAME))) no(again);
  const releases = [...(known ? known.releases : []), e].sort((a, b) => compareVersions(b.version, a.version));
  // (the name is the highest version's: an older line's fix does not rename the mod)
  const index = { format: 1, id: head.id, kind: head.kind, name: known && releases[0] !== e ? known.name : head.name, releases };
  fs.mkdirSync(folder, { recursive: true });
  if (zipBytes) fs.writeFileSync(path.join(folder, ZIP_NAME), zipBytes);
  fs.writeFileSync(path.join(folder, ENTRY_NAME), pretty(e));
  fs.writeFileSync(indexPath, pretty(index));
  return index;
}

// ---- as a command
const USAGE = `usage: pack.mjs <mod folder> [--out fpvos-mod.zip] [--tag v1.2.0]
       pack.mjs --info <mod folder> [--tag v1.2.0]
       pack.mjs --entry <mod folder> --zip <zip> --tag v1.2.0 --commit <40 hex> [--date YYYY-MM-DD]
       pack.mjs --index <dist folder> --entry <entry.json> [--zip <zip>]
  (first)  checks the mod and writes its zip; --tag also checks that the tag is v + its version
  --info   checks mod.json only and prints what it says
  --entry  prints the release's entry: version, tag, commit, zip, sha256, size, api, engine, devices, socs, date
  --index  adds the release to <dist>: its folder, index.json; refuses a version that is already there
`;

function args(argv) {
  const a = { rest: [] }, takes = ['--out', '--tag', '--info', '--entry', '--zip', '--commit', '--date', '--index'];
  for (let i = 0; i < argv.length; i++) {
    if (takes.includes(argv[i])) {
      if (i + 1 >= argv.length || argv[i].slice(2) in a) return null;
      a[argv[i].slice(2)] = argv[++i];
    } else if (argv[i].startsWith('--')) return null;
    else a.rest.push(argv[i]);
  }
  return a;
}
const only = (a, ...keys) => Object.keys(a).every((k) => k === 'rest' || keys.includes(k));

export function main(argv, out = (line) => console.log(line)) {
  const a = args(argv);
  if (!a) return 2;
  if ('index' in a) {
    if (!only(a, 'index', 'entry', 'zip') || a.rest.length || !a.entry) return 2;
    let entry;
    try { entry = JSON.parse(fs.readFileSync(a.entry, 'utf8')); } catch (e) { no(`${a.entry} cannot be read as a release's entry: ${e.message}`); }
    let zip = null;
    if (a.zip) { try { zip = fs.readFileSync(a.zip); } catch (e) { no(`${a.zip} cannot be read: ${e.message}`); } }
    if (!fs.existsSync(a.index) || !fs.statSync(a.index).isDirectory()) no(`There is no folder ${a.index}: give the folder the dist branch is checked out in.`);
    const index = addRelease(a.index, entry, zip);
    out(`${path.join(a.index, INDEX_NAME)}  ${index.id}: ${index.releases.length} release${index.releases.length === 1 ? '' : 's'}, the highest ${index.releases[0].version}`);
    out(`  added    ${entry.tag}/${ENTRY_NAME}${zip ? ` and ${entry.tag}/${ZIP_NAME}` : ''}`);
    return 0;
  }
  if ('entry' in a) {
    if (!only(a, 'entry', 'zip', 'tag', 'commit', 'date') || a.rest.length || !a.zip || !a.tag || !a.commit) return 2;
    const packed = packFolder(a.entry);
    let zip;
    try { zip = fs.readFileSync(a.zip); } catch (e) { no(`${a.zip} cannot be read: ${e.message}`); }
    if (!zip.equals(packed.zip)) no(`${a.zip} is not what ${a.entry} packs to now (it is ${zip.length} bytes, SHA-256 ${sha256(zip)}; the folder gives ${packed.size} bytes, ${packed.sha256}). Pack it again.`);
    out(pretty(entryOf(packed, { tag: a.tag, commit: a.commit, date: a.date })).trimEnd());
    return 0;
  }
  if ('info' in a) {
    if (!only(a, 'info', 'tag') || a.rest.length) return 2;
    let text;
    try { text = fs.readFileSync(path.join(a.info, 'mod.json')); } catch { no(`There is no mod.json in ${a.info}: a mod is a folder with mod.json at its top.`); }
    if (text.length > LIMITS.manifest) no(`mod.json is ${kb(text.length)}: ${kb(LIMITS.manifest)} at the most.`);
    const m = readManifest(text.toString('utf8'));
    if (a.tag) checkTag(m.version, a.tag);
    out(pretty({ id: m.id, kind: m.kind, name: m.name, version: m.version, engine: m.engine, api: m.api, devices: m.devices, chips: m.chips }).trimEnd());
    return 0;
  }
  if (!only(a, 'out', 'tag') || a.rest.length !== 1) return 2;
  const packed = packFolder(a.rest[0]);
  if (a.tag) checkTag(packed.manifest.version, a.tag);
  const to = a.out ?? ZIP_NAME, m = packed.manifest;
  fs.mkdirSync(path.dirname(path.resolve(to)), { recursive: true });
  fs.writeFileSync(to, packed.zip);
  out(`${to}  ${m.id} ${m.version} (${m.kind}${m.engine ? `, ${m.engine}` : ''}${packed.socs.length ? `: ${packed.socs.join(' ')}` : ''})`);
  out(`  files    ${packed.names.length}: ${packed.names.join(' ')}`);
  if (packed.left.length) out(`  left out ${packed.left.length}: ${packed.left.slice(0, 40).join(' ')}${packed.left.length > 40 ? ' ...' : ''}`);
  for (const note of packed.notes) out(`  cover    ${note}`);
  out(`  size     ${packed.size} bytes`);
  out(`  sha256   ${packed.sha256}`);
  return 0;
}

if (process.argv[1] && fs.realpathSync(process.argv[1]) === fs.realpathSync(fileURLToPath(import.meta.url))) {
  let code;
  try {
    code = main(process.argv.slice(2));
    if (code === 2) process.stderr.write(USAGE);
  } catch (e) {
    if (!(e instanceof PackError)) throw e;
    process.stderr.write(`pack.mjs: ${e.message}\n`);
    // (in a GitHub workflow: the same words on the run's own page)
    if (process.env.GITHUB_ACTIONS === 'true') console.log(`::error title=fpvOS ModKit::${e.message.replace(/%/g, '%25').replace(/\r/g, '%0D').replace(/\n/g, '%0A')}`);
    code = 1;
  }
  process.exitCode = code;
}
