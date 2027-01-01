#!/usr/bin/env node
// The maker of fpvOS ModKit's catalog: reads catalog/list.json (the repositories listed and, of each,
// the versions we approved: by hand), looks at each one's dist/index.json, checks every approved
// release it has not checked before, and writes catalog/catalog.json. A version nobody approved is never
// in the catalog: it is said here, with the line to put in the list once somebody has looked at it.
//
//   catalog.mjs [--list catalog/list.json] [--out catalog/catalog.json]
//               [--raw <folder>] [--check-cmd <command>] [--attest-cmd <command>] [--kits "<commit> ..."] [--now <time>]
//               [--waiting <file>] [--look]
//
//   --list, --out   the two files, from the folder it is run in (the ModKit repository's top)
//   --raw           a made-up GitHub for tests: folders <folder>/<owner>/<name>/dist/... are read in
//                   the place of https://raw.githubusercontent.com/<owner>/<name>/dist/...
//   --check-cmd     the checker (build/modkit/modkit-check). Called with the zip, then its options
//   --attest-cmd    what verifies a zip's attestation (gh attestation verify). Called with the zip,
//                   then --repo owner/name --signer-workflow <ours> --signer-digest <a kit's commit>
//                   --source-ref refs/tags/<tag> --source-digest <commit>. It says yes by ending with 0
//   --kits          the commits the kit's own tags point at, newest first (or MODKIT_KITS in the
//                   environment). An attestation counts only when the workflow that signed it is
//                   of one of them: each is asked in turn
//   --now           the time written as "made" (now), like 2026-12-30T04:00:00Z
//   --waiting       also writes the versions that wait for approval to this file (Markdown; empty when none do)
//   --look          only looks: the catalog and its pictures are not written
//   (a command is one program's path, or words split at spaces: "node fake-check.mjs")
//
// A line of list.json:
//   { "repo": "owner/name", "level": "listed", "approved": { "1.0.0": "<the zip's SHA-256>" } }
// The approval is of that very file: a zip with another SHA-256 is refused, whatever its version says.
//
// An approved release is listed only when its zip is the size and SHA-256 its index.json names, is laid out
// as the packer lays it out, says the same as its index.json and passes the checker. Whether it has an
// attestation from our release workflow is written beside it. One that fails is left out, with a line here
// saying why; what was listed before stays. A release listed once is not checked again, and when
// nothing is new the file is not written, so a run with nothing new makes no commit.
//
// A mod's picture is the cover.jpg of its highest listed release, kept in the folder pictures/ beside
// the catalog as <id>.jpg, with what a camera or an editor wrote into it (a place, a name) taken out.
//
// It ends with 0 when it ran (whatever was left out), 2 when asked wrongly or list.json is not right.
// Node 18 or later, and nothing else. Nothing is counted and nothing is reported anywhere.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { LIMITS, PackError, ZIP_NAME, checkEntry, checkIndex, compareVersions, coverProblem, entryOf, isCover, packFiles, readZip, sha256 } from './pack.mjs';

// The ModKit repository on GitHub, whose release workflow signs. (MODKIT_REPO in the environment: another.)
export const MODKIT_REPO = 'gehee/fpvOS_modkit';
export const RELEASE_WORKFLOW = '.github/workflows/mod-release.yml';
export const LEVELS = ['official', 'listed'];
// How the checker flies a script AR game before it is listed: the same as at its release.
export const FLIGHTS = [['open', 'targets'], ['open', 'hover'], ['open', 'away'], ['area', 'targets'], ['area', 'hover'], ['area', 'away']];

const REPO = /^[A-Za-z0-9][A-Za-z0-9-]{0,38}\/[A-Za-z0-9._-]{1,100}$/;
const VERSION = /^(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})$/;
const SHA256 = /^[0-9a-f]{64}$/;
const pretty = (x) => `${JSON.stringify(x, null, 2)}\n`;
const sameJson = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const one = (text, most = 300) => String(text).replace(/\s+/g, ' ').trim().slice(0, most);

// What is wrong with how it was asked, or with list.json: ours to put right.
export class AskError extends Error {}

// list.json's text as [{ repo, level, approved: { version: SHA-256 }, withdrawn }]; an AskError says what is not right in it.
export function readList(text) {
  let list;
  try { list = JSON.parse(text); } catch (e) { throw new AskError(`list.json is not JSON that can be read: ${e.message}`); }
  if (!Array.isArray(list)) throw new AskError('list.json must be a list: [ { "repo": "owner/name", "level": "listed" } ].');
  const seen = new Set(), out = [];
  list.forEach((x, i) => {
    const at = `list.json, line ${i + 1} of the list`;
    if (!x || typeof x !== 'object' || Array.isArray(x)) throw new AskError(`${at}: must be { "repo": "owner/name", "level": "listed" }.`);
    const other = Object.keys(x).find((k) => !['repo', 'level', 'approved', 'withdrawn'].includes(k));
    if (other) throw new AskError(`${at}: "${other}" is not a key of list.json: it has "repo", "level", "approved" and "withdrawn".`);
    if (typeof x.repo !== 'string' || !REPO.test(x.repo) || /(^|\/)\.\.?$/.test(x.repo)) throw new AskError(`${at}: "repo" must be a GitHub repository written "owner/name" (it is ${JSON.stringify(x.repo)}).`);
    if (!LEVELS.includes(x.level)) throw new AskError(`${at} (${x.repo}): "level" must be "official" or "listed".`);
    if (seen.has(x.repo.toLowerCase())) throw new AskError(`${at}: ${x.repo} is listed twice.`);
    seen.add(x.repo.toLowerCase());
    const given = x.approved ?? {}, approved = {};
    if (!given || typeof given !== 'object' || Array.isArray(given)) throw new AskError(`${at} (${x.repo}): "approved" must be { "1.0.0": "<the zip's SHA-256>" }.`);
    for (const v of Object.keys(given).sort((a, b) => (VERSION.test(a) && VERSION.test(b) ? compareVersions(b, a) : 0))) {
      if (!VERSION.test(v)) throw new AskError(`${at} (${x.repo}): "approved" has ${JSON.stringify(v).slice(0, 40)}: a version is three numbers, like "1.0.0".`);
      if (typeof given[v] !== 'string' || !SHA256.test(given[v])) throw new AskError(`${at} (${x.repo}): the approval of ${v} must be its zip's SHA-256, 64 hex digits (0-9 a-f).`);
      approved[v] = given[v];
    }
    const withdrawn = x.withdrawn ?? [];
    if (withdrawn === 'all') { out.push({ repo: x.repo, level: x.level, approved, withdrawn: [], all: true }); return; }   // (every release, those to come too)
    if (!Array.isArray(withdrawn) || withdrawn.some((v) => typeof v !== 'string' || !VERSION.test(v))) throw new AskError(`${at} (${x.repo}): "withdrawn" must list versions, like ["1.1.0"], or be "all".`);
    out.push({ repo: x.repo, level: x.level, approved, withdrawn: [...new Set(withdrawn)].sort((a, b) => compareVersions(b, a)) });
  });
  return out;
}

// The catalog there was, as far as it can be trusted to say what was already checked:
// { made, mods: [...] }, each release with its own keys, "checked": true and "attested".
export function readOld(text) {
  const none = { made: null, mods: [] };
  let c;
  try { c = JSON.parse(text); } catch { return none; }
  if (!c || c.format !== 1 || !Array.isArray(c.mods)) return none;
  const mods = [];
  for (const m of c.mods) {
    try {
      if (typeof m.repo !== 'string' || !REPO.test(m.repo) || !Array.isArray(m.releases)) continue;
      const head = checkIndex({ format: 1, id: m.id, kind: m.kind, name: m.name, releases: [] });
      const releases = m.releases.filter((r) => r && r.checked === true && typeof r.attested === 'boolean')
        .map((r) => ({ ...checkEntry(r, head.kind), checked: true, attested: r.attested }));
      mods.push({ repo: m.repo, id: head.id, kind: head.kind, name: head.name, author: typeof m.author === 'string' ? m.author : '',
        summary: typeof m.summary === 'string' ? m.summary : '',
        help: typeof m.help === 'string' ? m.help : '', plays: PLAYS.filter((p) => Array.isArray(m.plays) && m.plays.includes(p)), options: texts(m.options, MOST_OPTIONS), ...editorOf(m), picture: m.picture === '' || m.picture === pictureOf(head.id) ? m.picture : null, releases, withdrawn: Array.isArray(m.withdrawn) ? m.withdrawn.filter((v) => typeof v === 'string' && VERSION.test(v)) : [] });
    } catch { /* (a mod it cannot read is checked again from nothing) */ }
  }
  return { made: typeof c.made === 'string' ? c.made : null, mods };
}

// The first sentence of a card's help: the catalog's one line about a mod.
export function firstSentence(help) {
  const m = /^(.*?[.!?])(\s|$)/.exec(help);
  return [...(m ? m[1] : help).trim()].slice(0, 200).join('');
}

// What the Companion's Map Editor can make for a mod: { content: its mod.json's own, as it is (the Companion checks
// every field of it), courses: it flies race courses }; neither is there for a mod that has none.
const MOST_CONTENT = 16384;
export const editorOf = ({ content, courses }) => ({ ...(Array.isArray(content) && content.length && JSON.stringify(content).length <= MOST_CONTENT ? { content } : {}), ...(courses === true ? { courses: true } : {}) });

// What the Companion's window about a mod says beside its name: { help: the card's whole help, plays: how it can
// be played, options: their names, and editorOf's }. manifest: readManifest's; zip: its bytes, checked before.
const PLAYS = ['gps', 'vision', 'indoor'], MOST_OPTIONS = 16;
const texts = (list, most) => (Array.isArray(list) ? list.filter((x) => typeof x === 'string').map((x) => one(x.replace(/[\u0000-\u001f\u007f]+/g, ' '), 32)).filter(Boolean).slice(0, most) : []);
export function aboutOf(manifest, zip) {
  const j = JSON.parse(readZip(zip).find((f) => f.name === 'mod.json').data.toString('utf8'));
  const plays = PLAYS.filter((p) => Array.isArray(j.plays) && j.plays.includes(p));
  return { help: manifest.help, plays: manifest.kind !== 'ar-game' ? [] : plays.length ? plays : ['gps'], options: texts(Array.isArray(j.settings) ? j.settings.map((s) => s?.name) : [], MOST_OPTIONS), ...editorOf({ content: j.content, courses: Array.isArray(j.uses) && j.uses.includes('courses') }) };
}

// ---- a mod's picture
// Where the picture of a mod is, from the catalog's own folder.
export const pictureOf = (id) => `pictures/${id}.jpg`;
// A JPEG with only what draws it: its frame, tables and scans, and of the APP parts JFIF, the colour
// profile (ICC) and Adobe's colour flag. Out go EXIF, XMP, comments and whatever follows its end, where a
// camera or an editor writes places, names and small copies of the picture. null: it is cut short, or not one.
export function plainJpeg(d) {
  const keeps = (mark, body) => (mark < 0xe0 || mark > 0xef ? mark !== 0xfe
    : (mark === 0xe0 && body.startsWith('JFIF\0')) || (mark === 0xe2 && body.startsWith('ICC_PROFILE\0')) || (mark === 0xee && body.startsWith('Adobe')));
  if (d.length < 4 || d[0] !== 0xff || d[1] !== 0xd8) return null;
  const parts = [d.subarray(0, 2)];
  let scans = 0;
  for (let i = 2; i + 1 < d.length;) {
    const mark = d[i + 1];
    if (d[i] !== 0xff) return null;
    if (mark === 0xff) { i++; continue; }   // (filling)
    if (mark === 0xd9) return scans ? Buffer.concat([...parts, d.subarray(i, i + 2)]) : null;
    if (mark < 0xc0 || (mark >= 0xd0 && mark <= 0xd8) || i + 4 > d.length) return null;
    let end = i + 2 + d.readUInt16BE(i + 2);
    if (end < i + 4 || end > d.length) return null;
    if (mark === 0xda) {                    // (a scan: its data goes on to the next marker that is not part of it)
      scans++;
      while (end + 1 < d.length && !(d[end] === 0xff && d[end + 1] !== 0 && d[end + 1] !== 0xff && !(d[end + 1] >= 0xd0 && d[end + 1] <= 0xd7))) end++;
    }
    if (keeps(mark, d.toString('latin1', i + 4, Math.min(end, i + 20)))) parts.push(d.subarray(i, end));
    i = end;
  }
  return null;
}
// The picture of a released zip (its bytes, checked before): cover.jpg, or the first of its options'
// covers. '' when it has none that can be shown.
export function pictureIn(zip) {
  const covers = readZip(zip).filter((f) => isCover(f.name)), cover = covers.find((f) => f.name === 'cover.jpg') ?? covers[0];
  const plain = cover && !coverProblem(cover.name, cover.data) ? plainJpeg(cover.data) : null;
  return plain ?? '';
}

// ---- the outside: files of a dist branch, the checker, the attestation
// get(repo, path, most) gives a file of the repository's dist branch as a Buffer, or throws an Error
// whose words say why not.
export function fromFolder(raw) {
  return async (repo, file, most) => {
    const full = path.join(raw, ...repo.split('/'), 'dist', ...file.split('/'));
    let stat;
    try { stat = fs.statSync(full); } catch { throw new Error('it is not there (no dist branch, or no such file on it)'); }
    if (!stat.isFile()) throw new Error('it is not a file');
    if (stat.size > most) throw new Error(`it is over ${most} bytes`);
    return fs.readFileSync(full);
  };
}
export function fromGitHub() {
  return async (repo, file, most) => {
    let r;
    try { r = await fetch(`https://raw.githubusercontent.com/${repo}/dist/${file}`, { redirect: 'error', signal: AbortSignal.timeout(60000 + most / 100) }); }
    catch (e) { throw new Error(`GitHub could not be reached (${e.cause?.code ?? e.name}: ${e.cause?.message ?? e.message})`); }
    if (r.status === 404) throw new Error('it is not there (no dist branch, or no such file on it)');
    if (!r.ok) throw new Error(`GitHub answered ${r.status}`);
    if (Number(r.headers.get('content-length') || 0) > most) throw new Error(`it is over ${most} bytes`);
    const parts = [];
    let n = 0;
    for await (const part of r.body) {
      if ((n += part.length) > most) throw new Error(`it is over ${most} bytes`);
      parts.push(part);
    }
    return Buffer.concat(parts);
  };
}
// A command as its words: one program's path as it is, or split at spaces.
export const words = (command) => (fs.existsSync(command) ? [command] : command.trim().split(/\s+/));
function run(command, more, seconds) {
  const r = spawnSync(command[0], [...command.slice(1), ...more], { encoding: 'utf8', timeout: seconds * 1000, maxBuffer: 64 << 20, stdio: ['ignore', 'pipe', 'pipe'] });
  if (r.error) return { code: -1, out: r.error.code === 'ETIMEDOUT' ? `it did not end in ${seconds} s` : `${command[0]} could not be run: ${r.error.message}` };
  return { code: r.status ?? -1, out: `${r.stdout || ''}${r.stderr || ''}` };
}

// ---- one release
// Checks a release that is not in the catalog yet. { release, manifest } when it is to be listed
// (release: its entry with "checked" and "attested"; zip: its bytes), or { why } when it is left out.
export async function checkRelease({ repo, index, entry, get, tools, tmp }) {
  let zip;
  try { zip = await get(repo, entry.zip, LIMITS.zip); } catch (e) { return { why: `its zip (${entry.zip}) cannot be read: ${e.message}` }; }
  if (zip.length !== entry.size) return { why: `its zip is ${zip.length} bytes and index.json names ${entry.size}` };
  const sum = sha256(zip);
  if (sum !== entry.sha256) return { why: `its zip's SHA-256 is ${sum} and index.json names ${entry.sha256}: it is not the file that was released` };
  let packed;
  try {
    packed = packFiles(Object.fromEntries(readZip(zip).map((f) => [f.name, Buffer.from(f.data)])));
    if (!packed.zip.equals(zip)) return { why: 'its zip is not what its own files pack to: it was not made by ModKit\'s packer' };
  } catch (e) {
    if (!(e instanceof PackError)) throw e;
    return { why: one(e.message) };
  }
  const m = packed.manifest;
  if (m.id !== index.id || m.kind !== index.kind) return { why: `index.json is of "${index.id}" (${index.kind}) and the zip's mod.json says "${m.id}" (${m.kind})` };
  if (m.version !== entry.version) return { why: `index.json names it ${entry.version} and its zip's mod.json says version ${m.version}` };
  let own;
  try { own = entryOf(packed, { tag: entry.tag, commit: entry.commit, date: entry.date }); } catch (e) { return { why: one(e.message) }; }
  for (const k of Object.keys(own)) if (!sameJson(own[k], entry[k])) return { why: `index.json says "${k}" is ${one(JSON.stringify(entry[k]), 80)} and its zip gives ${one(JSON.stringify(own[k]), 80)}` };

  // The checker, on the zip as it was released. An AR game is flown, and must have been: OK and
  // nothing after it. Any other kind is read.
  const file = path.join(fs.mkdtempSync(path.join(tmp, 'zip-')), ZIP_NAME);
  fs.writeFileSync(file, zip);
  const flown = m.kind === 'ar-game';
  for (const flight of flown ? FLIGHTS.map(([field, pilot]) => ['--field', field, '--pilot', pilot]) : [[]]) {
    const r = run(tools.check, [file, ...flight, '--quiet'], 300);
    if (r.code !== 0 || !(flown ? /^RESULT\s+OK\s*$/m : /^RESULT\s+OK\b/m).test(r.out)) {
      const said = r.out.split('\n').filter((l) => l.trim()), result = said.filter((l) => /^(RESULT|NOT A MOD)/.test(l)).pop() ?? said.pop() ?? 'it said nothing';
      return { why: `the checker${flight.length ? ` (${flight.join(' ')})` : ''} did not say RESULT OK (it ended with ${r.code}): ${one(result)}` };
    }
  }
  // The attestation must be our release workflow's, and of a release of the kit: the workflow's
  // file name alone is not enough, because a mod's workflow can name any commit GitHub can find
  // under our repository's name, a fork's changed copy too. So the commit of the workflow that
  // signed must be one a tag of the kit points at (tools.kits, newest first), asked one by one.
  let attested = false;
  for (const kit of tools.kits ?? []) {
    const a = run(tools.attest, [file, '--repo', repo, '--signer-workflow', `${tools.modkitRepo}/${RELEASE_WORKFLOW}`, '--signer-digest', kit,
      '--source-ref', `refs/tags/${entry.tag}`, '--source-digest', entry.commit], 120);
    if (a.code === 0) { attested = true; break; }
  }
  return { release: { ...entry, checked: true, attested }, manifest: m, zip };
}

// ---- the catalog
// The new catalog's mods, from the list, the catalog there was and each repository's dist branch.
// log(line) is told what was listed, left out and taken out. has(name): whether a picture is there already.
// { mods, pictures: the ones to write, { name: bytes }, waiting: the versions nobody approved yet that are newer
// than every approved one, [{ repo, name, version, sha256, from, line: the list's line with it, or why: what is wrong with it }] }
export async function makeMods({ list, old, get, tools, tmp, log, has }) {
  const mods = [], ids = new Map(), pictures = {}, waiting = [];
  for (const item of list) {
    let was = old.mods.find((m) => m.repo.toLowerCase() === item.repo.toLowerCase()) ?? null, again = false;
    // (what the list does not approve, or not any more, is not carried on from the catalog there was)
    if (was && !item.all) {
      const still = (r) => item.approved[r.version] === r.sha256;
      for (const r of was.releases) if (!still(r) && !item.withdrawn.includes(r.version)) log(`${item.repo}  ${r.version}  TAKEN OUT: the list does not approve it any more`);
      // (its name and its words were the highest one's: with that one not approved any more, all is read again below)
      again = !!was.releases.length && !still(was.releases[0]) && !item.withdrawn.includes(was.releases[0].version);
      was = { ...was, releases: was.releases.filter(still), ...(again ? { picture: null } : {}) };
    }
    const out = async (m) => {     // (a mod goes in the catalog: without what list.json withdraws, and only with something to give)
      const releases = item.all ? [] : m.releases.filter((r) => !item.withdrawn.includes(r.version)).sort((a, b) => compareVersions(b.version, a.version));
      // Every release taken back: the mod stays in the file with none to give, so that the Companion
      // can still tell a pilot who has it. (A line deleted from list.json tells nobody.)
      const withdrawn = item.all ? [...new Set([...m.releases.map((r) => r.version), ...(m.known ?? []), ...(was ? was.withdrawn : [])])].sort((a, b) => compareVersions(b, a)) : item.withdrawn;
      if (!releases.length && withdrawn.length) log(`${item.repo}  TAKEN BACK: no release is offered, and ${withdrawn.length} ${withdrawn.length === 1 ? 'is' : 'are'} said to be withdrawn`);
      else if (!releases.length) { log(`${item.repo}  NOT LISTED: it has no approved version to give`); return; }
      if (ids.has(m.id)) { log(`${item.repo}  NOT LISTED: its id "${m.id}" is ${ids.get(m.id)}'s, which is listed before it. Two mods cannot have one id`); return; }
      ids.set(m.id, item.repo);
      // Its picture is the highest release's. The one there is stays while that release does, so a release
      // that is taken back takes its picture with it. null: it could not be read, and is asked for at the next run.
      const top = releases[0], name = pictureOf(m.id);
      let picture = '';
      if (top && was && was.id === m.id && was.releases[0]?.version === top.version && (was.picture === '' || (was.picture && has(name)))) picture = was.picture;
      else if (top) {
        try {
          let { zip } = m.newest?.version === top.version ? m.newest : {};
          if (!zip) {
            zip = await get(item.repo, top.zip, LIMITS.zip);
            if (sha256(zip) !== top.sha256) throw new Error('its zip is not the one that was listed');
          }
          const bytes = pictureIn(zip);
          if (bytes) { pictures[name] = bytes; picture = name; }
        } catch (e) { picture = null; log(`${item.repo}  its picture cannot be read now: ${one(e.message)}. It is tried again at the next run`); }
      }
      mods.push({ repo: item.repo, level: item.level, id: m.id, kind: m.kind, name: m.name, author: m.author, summary: m.summary, help: m.help, plays: m.plays, options: m.options, ...editorOf(m), picture, releases, withdrawn });
    };
    let index;
    try {
      index = checkIndex(JSON.parse((await get(item.repo, 'index.json', 1 << 20)).toString('utf8')));
    } catch (e) {
      log(`${item.repo}  dist/index.json cannot be used: ${one(e.message)}${was ? '. What was listed stays' : ''}`);
      if (was) await out(was);
      continue;
    }
    if (was && (was.id !== index.id || was.kind !== index.kind)) {
      log(`${item.repo}  its index.json is now of "${index.id}" (${index.kind}) and it is listed as "${was.id}" (${was.kind}): one repository is one mod. What was listed stays`);
      await out(was);
      continue;
    }
    if (again) was = null;
    const releases = [];
    let newest = null;     // the highest release checked in this run: { version, manifest, zip }
    const best = Object.keys(item.approved)[0], open = index.releases.filter((e) => !(e.version in item.approved) && !item.withdrawn.includes(e.version));
    for (const entry of item.all ? [] : index.releases) {
      if (item.withdrawn.includes(entry.version) || !(entry.version in item.approved)) continue;
      const before = was && was.releases.find((r) => r.version === entry.version);
      if (before) {
        const { checked, attested, ...its } = before;
        if (!sameJson(its, entry)) log(`${item.repo}  ${entry.version}  CHANGED after it was listed: a release is never written twice. The catalog keeps the one it checked`);
        releases.push(before);
        continue;
      }
      const sum = item.approved[entry.version];
      if (entry.sha256 !== sum) { log(`${item.repo}  ${entry.version}  REFUSED: its zip is not the one that was approved (approved ${sum}, now ${entry.sha256})`); continue; }
      const r = await checkRelease({ repo: item.repo, index, entry, get, tools, tmp });
      if (r.why) { log(`${item.repo}  ${entry.version}  LEFT OUT: ${r.why}`); continue; }
      log(`${item.repo}  ${entry.version}  LISTED${r.release.attested ? ' (attested)' : ' (no attestation)'}`);
      releases.push(r.release);
      if (!newest || compareVersions(entry.version, newest.version) > 0) newest = { version: entry.version, manifest: r.manifest, zip: r.zip };
    }
    for (const v of item.all ? [] : Object.keys(item.approved))
      if (!item.withdrawn.includes(v) && ![...index.releases, ...(was ? was.releases : [])].some((e) => e.version === v)) log(`${item.repo}  ${v}  is approved, and its index.json does not name it`);
    // Newer than what is approved, and nobody approved it yet: checked and said, so that somebody can look at it.
    // (nothing approved yet: its newest. Older ones than the approved are nobody's to look at.)
    for (const entry of item.all ? [] : best ? open.filter((e) => compareVersions(e.version, best) > 0) : open.slice(0, 1)) {
      const r = await checkRelease({ repo: item.repo, index, entry, get, tools, tmp });
      const line = JSON.stringify({ repo: item.repo, level: item.level, approved: { [entry.version]: entry.sha256, ...item.approved }, ...(item.withdrawn.length ? { withdrawn: item.withdrawn } : {}) });
      waiting.push({ repo: item.repo, name: index.name, version: entry.version, sha256: entry.sha256, from: best ?? '', ...(r.why ? { why: r.why } : { line }) });
      if (r.why) log(`${item.repo}  ${entry.version}  WAITS FOR APPROVAL, and would not be listed: ${r.why}`);
      else log(`${item.repo}  ${entry.version}  WAITS FOR APPROVAL. It passes the checker. When somebody has looked at it, its line in the list is:\n  ${line}`);
    }
    for (const r of was && !item.all ? was.releases : []) {
      if (!index.releases.some((e) => e.version === r.version)) log(`${item.repo}  ${r.version}  TAKEN OUT: its index.json no longer names it`);
    }
    // Its name, author and one line are the highest listed release's: a new one's when it is the highest.
    const top = releases.reduce((a, r) => (!a || compareVersions(r.version, a.version) > 0 ? r : a), null);
    const head = newest && top && newest.version === top.version
      ? { name: newest.manifest.name, author: newest.manifest.author, summary: firstSentence(newest.manifest.help), ...aboutOf(newest.manifest, newest.zip) }
      : { name: was ? was.name : index.name, author: was ? was.author : '', summary: was ? was.summary : '', help: was ? was.help : '', plays: was ? was.plays : [], options: was ? was.options : [], ...(was ? editorOf(was) : {}) };
    await out({ id: index.id, kind: index.kind, ...head, releases, newest, known: index.releases.map((e) => e.version) });
  }
  return { mods, pictures, waiting };
}

// What waits for approval, as a page for whoever approves; '' when nothing does.
export function waitingPage(waiting) {
  if (!waiting.length) return '';
  const cell = (t) => one(t, 400).replace(/[\\`*_|<>\[\]]/g, (c) => `\\${c}`);   // (other people's words)
  return ['## Waiting for approval', '', ...waiting.flatMap((w) => {
    const at = `https://github.com/${w.repo}`, before = w.from ? `${at}/compare/v${w.from}...v${w.version}` : `${at}/tree/v${w.version}`;
    return [`### ${cell(w.name)} ${w.version}`, '', `- Repository: ${at}`, `- ${w.from ? `What changed since ${w.from}` : 'Its files'}: ${before}`,
      ...(w.why ? [`- It would not be listed: ${cell(w.why)}`, ''] : ['- It passes the checker. To approve it, its line in the list becomes:', '', '```json', w.line, '```', ''])];
  })].join('\n');
}

// The whole run: reads the list and the catalog there is, checks, and writes the catalog and its
// pictures when something changed. Gives { changed, text, mods, waiting }. look: nothing is written.
export async function makeCatalog({ listPath, outPath, get, tools, now = new Date(), log = console.log, look = false }) {
  let listText;
  try { listText = fs.readFileSync(listPath, 'utf8'); } catch { throw new AskError(`There is no ${listPath}: run this from the ModKit repository's top, or give --list.`); }
  const list = readList(listText);
  const oldText = fs.existsSync(outPath) ? fs.readFileSync(outPath, 'utf8') : null, old = oldText === null ? { made: null, mods: [] } : readOld(oldText);
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'modkit-catalog-')), beside = (name) => path.join(path.dirname(path.resolve(outPath)), name);
  let mods, pictures, waiting;
  try { ({ mods, pictures, waiting } = await makeMods({ list, old, get, tools, tmp, log, has: (name) => fs.existsSync(beside(name)) })); } finally { fs.rmSync(tmp, { recursive: true, force: true }); }
  const count = mods.reduce((n, m) => n + m.releases.length, 0), sum = `${mods.length} mod${mods.length === 1 ? '' : 's'}, ${count} release${count === 1 ? '' : 's'}`;
  if (look) { log(`${sum} approved, ${waiting.length} waiting: nothing is written`); return { changed: false, text: oldText, mods, waiting }; }
  // (the pictures first, so that the catalog never names one that is not there; and of the ones no mod has now, only what the catalog named)
  const names = Object.keys(pictures), gone = old.mods.map((m) => m.picture).filter((p) => p && !mods.some((m) => m.picture === p) && fs.existsSync(beside(p)));
  for (const name of names) { fs.mkdirSync(path.dirname(beside(name)), { recursive: true }); fs.writeFileSync(beside(name), pictures[name]); }
  if (names.length) log(`${path.join(path.dirname(outPath), 'pictures')}  written: ${names.length} picture${names.length === 1 ? '' : 's'}`);
  // "made" moves only when something else did: the same catalog is the same bytes, and no commit.
  if (oldText !== null && old.made && pretty({ format: 1, made: old.made, mods }) === oldText) {
    log(`${outPath}  nothing new (${sum}): not written`);
    return { changed: names.length > 0, text: oldText, mods, waiting };
  }
  const text = pretty({ format: 1, made: now.toISOString().replace(/\.\d+Z$/, 'Z'), mods });
  fs.mkdirSync(path.dirname(path.resolve(outPath)), { recursive: true });
  fs.writeFileSync(outPath, text);
  for (const name of gone) fs.rmSync(beside(name));
  log(`${outPath}  written: ${sum}`);
  return { changed: true, text, mods, waiting };
}

// ---- as a command
const USAGE = `usage: catalog.mjs [--list catalog/list.json] [--out catalog/catalog.json]
                   [--raw <folder>] [--check-cmd <command>] [--attest-cmd <command>] [--now <time>]
                   [--waiting <file>] [--look]
  --raw         a made-up GitHub for tests: <folder>/<owner>/<name>/dist/... in the place of GitHub's raw host
  --check-cmd   the checker (build/modkit/modkit-check)
  --attest-cmd  what verifies an attestation (gh attestation verify)
  --kits        the commits the kit's own tags point at, newest first (or MODKIT_KITS): an
                attestation counts only when the workflow that signed is of one of them
  --now         the time written as "made", like 2026-12-30T04:00:00Z
  --waiting     also writes the versions that wait for approval to this file
  --look        only looks: the catalog is not written
`;

export async function main(argv, log = console.log) {
  const a = {}, takes = ['--list', '--out', '--raw', '--check-cmd', '--attest-cmd', '--kits', '--now', '--waiting'];
  for (let i = 0; i < argv.length; i++) {
    if (argv[i] === '--look' && !('--look' in a)) { a['--look'] = true; continue; }
    if (!takes.includes(argv[i]) || i + 1 >= argv.length || argv[i] in a) return 2;
    a[argv[i]] = argv[++i];
  }
  const now = a['--now'] ? new Date(a['--now']) : new Date();
  if (Number.isNaN(now.getTime())) throw new AskError(`--now must be a time like 2026-12-30T04:00:00Z (it is ${JSON.stringify(a['--now'])}).`);
  if (a['--raw'] && (!fs.existsSync(a['--raw']) || !fs.statSync(a['--raw']).isDirectory())) throw new AskError(`--raw: there is no folder ${a['--raw']}.`);
  const modkitRepo = process.env.MODKIT_REPO || MODKIT_REPO, listPath = a['--list'] ?? 'catalog/list.json';
  // The commits the kit's own tags point at, newest first: the only ones whose workflow may sign.
  const kits = (a['--kits'] ?? process.env.MODKIT_KITS ?? '').trim().split(/\s+/).filter(Boolean);
  for (const k of kits) if (!/^[0-9a-f]{40}$/.test(k)) throw new AskError(`--kits (or MODKIT_KITS) takes commits, 40 hex digits each, with spaces between (it has ${JSON.stringify(k)}).`);
  const tools = { check: words(a['--check-cmd'] ?? 'build/modkit/modkit-check'), attest: words(a['--attest-cmd'] ?? 'gh attestation verify'), modkitRepo, kits };
  if (fs.existsSync(listPath) && readList(fs.readFileSync(listPath, 'utf8')).length) {
    // (a checker that is not there would leave every release out, one line each: said once here)
    if (tools.check[0].includes('/') && !fs.existsSync(tools.check[0]))
      throw new AskError(`There is no checker at ${tools.check[0]}: build it (cmake -S modkit -B build/modkit && cmake --build build/modkit), or give --check-cmd.`);
  }
  const { waiting } = await makeCatalog({ listPath, look: !!a['--look'], outPath: a['--out'] ?? 'catalog/catalog.json', get: a['--raw'] ? fromFolder(a['--raw']) : fromGitHub(), tools, now, log });
  if (a['--waiting']) fs.writeFileSync(a['--waiting'], waitingPage(waiting));
  return 0;
}

if (process.argv[1] && fs.realpathSync(process.argv[1]) === fs.realpathSync(fileURLToPath(import.meta.url))) {
  try {
    const code = await main(process.argv.slice(2));
    if (code === 2) process.stderr.write(USAGE);
    process.exitCode = code;
  } catch (e) {
    if (!(e instanceof AskError)) throw e;
    process.stderr.write(`catalog.mjs: ${e.message}\n`);
    if (process.env.GITHUB_ACTIONS === 'true') console.log(`::error title=fpvOS ModKit catalog::${e.message.replace(/%/g, '%25').replace(/\r/g, '%0D').replace(/\n/g, '%0A')}`);
    process.exitCode = 2;
  }
}
