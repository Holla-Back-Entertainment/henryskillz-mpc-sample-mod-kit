// Self-check for the installer core (the <script id="core"> in installer/template.html).
//   node installer/test_installer.mjs                       synthetic SampQOL-shaped folder (CI)
//   node installer/test_installer.mjs <autorun dir> <out>   a real SampQOL download; writes the patched folder
import fs from "node:fs"; import path from "node:path"; import { createHash } from "node:crypto";
import { spawnSync } from "node:child_process"; import assert from "node:assert/strict";

const sha = b => createHash("sha256").update(b).digest("hex");
const SALT = "f7bed1c9-7e90-4731-9194-c996666b4331";
const [src, outDir] = process.argv.slice(2);

let files;
if (src) {
  files = new Map(fs.readdirSync(src).filter(f => !f.startsWith(".") && fs.statSync(path.join(src, f)).isFile())
    .map(f => [f, new Uint8Array(fs.readFileSync(path.join(src, f)))]));
} else {
  const run = 'DIR="$1"\nSO=/tmp/mpcqol.so\nsplash() {\n    if [ -f "$DIR/qol-splash.raw" ]; then\n' +
              '        cat "$DIR/qol-splash.raw" > /dev/fb0\n    fi 2>/dev/null\n}\n( export LD_PRELOAD="$SO"\n  true )\n';
  const so = Buffer.from("fake mpcqol");
  files = new Map([["mpcqol.so", so], ["qol-run.sh", Buffer.from(run)], ["autorun.json", Buffer.from("{}")],
                   ["autorun.check", Buffer.from("x")]].map(([k, v]) => [k, new Uint8Array(v)]));
  files.set("autorun.sh", new Uint8Array(Buffer.from(`PINS="${sha(files.get("qol-run.sh"))}  qol-run.sh\n${sha(so)}  mpcqol.so"\n`)));
}

// Synthetic mode: the template with a placeholder add-on (no build needed, runs in CI).
// Real mode: the BUILT page (run ./build.sh first), so the output carries the real add-ons and can boot.
const page = src ? "../dist/henryskillz-mpc-sample-installer.html" : "./template.html";
let core = fs.readFileSync(new URL(page, import.meta.url), "utf8").match(/<script id="core">([\s\S]*?)<\/script>/)[1];
// The supported list from make_installer.py (synthetic mode; the built page already has it).
const known = Object.fromEntries([...fs.readFileSync(new URL("./make_installer.py", import.meta.url), "utf8")
  .matchAll(/"([0-9a-f]{64})": "([\d.]+)"/g)].map(m => [m[1], m[2]]));
core = core.replace("__SAMPQOL_HASHES__", JSON.stringify(known))
           .replace("__STEMS_FILES__", "{}").replace("__ADDON_FILES__", JSON.stringify({ "hs/hs-addons.sh": Buffer.from("HS_PRELOAD=\n").toString("base64") }));
// Also accept the given SampQOL build, so older downloads can exercise the patch path (only the latest official build is listed).
core += `\nSAMPQOL[${JSON.stringify(sha(files.get("mpcqol.so")))}] ??= "test";`;
const patch = new Function(core + "; return patch;")();

const { out, version } = await patch(files);
if (known[sha(files.get("mpcqol.so"))]) assert.equal(version, known[sha(files.get("mpcqol.so"))], "supported SampQOL reports its version");
const text = f => Buffer.from(out.get(f)).toString();
// firmware signature + SampQOL's own pins must both pass
assert.equal(text("autorun.check"), sha(Buffer.concat([out.get("autorun.json"), out.get("autorun.sh"), Buffer.from(SALT)])));
for (const [, hash, name] of text("autorun.sh").matchAll(/([0-9a-f]{64})  ([^\n"]+)/g))
  if (out.has(name)) assert.equal(sha(out.get(name)), hash, `${name} pin`);
assert.match(text("qol-run.sh"), /\. "\$DIR\/hs\/hs-addons.sh"/);
assert.match(text("qol-run.sh"), /LD_PRELOAD="\$HS_PRELOAD\$SO\$HS_POSTLOAD"/);
assert.match(text("qol-run.sh"), /cat "\$DIR\/qol-splash.raw" > \/dev\/fb0\n.*hs-splash.raw/, "SampQOL splash stays first");
for (const line of [/hs-addons\.sh/g, /HS_PRELOAD\$SO/g, /sleep 2; cat "\$DIR\/hs\/hs-splash\.raw"/g])
  assert.equal(text("qol-run.sh").match(line).length, 1, `${line} once in qol-run.sh`);
for (const [f, d] of files) if (!["qol-run.sh", "autorun.sh", "autorun.check"].includes(f))
  assert.deepEqual(out.get(f), d, `${f} untouched (SampQOL splash, licence, pinned files)`);
assert.equal(spawnSync("sh", ["-n"], { input: text("qol-run.sh") }).status, 0, "qol-run.sh syntax");
await assert.rejects(patch(out), /already installed/);
const bad = new Map(files); bad.set("qol-run.sh", new Uint8Array([1]));
await assert.rejects(patch(bad), /changed/);
const wrong = new Map(files); wrong.set("mpcqol.so", new Uint8Array([2]));
await assert.rejects(patch(wrong), /not supported\. Use SampQOL 0\.3\.0/);
if (src) for (const f of ["BASS.xfx", "DRUMS.xfx", "VOX.xfx", "hs-addons.sh", "hs-browser.so", "hs-chains.so", "hs-chrome.so", "hs-eq.so", "hs-flavor.so", "hs-fx.so", "hs-mixer.so", "hs-pro-fx-ladspa.so", "hs-seq.so", "hs-splash.raw"])
  assert.ok(out.get("hs/" + f)?.length > 100, `real mode must carry the built hs/${f}`);

if (outDir) for (const [p, d] of out) { fs.mkdirSync(path.dirname(path.join(outDir, p)), { recursive: true }); fs.writeFileSync(path.join(outDir, p), d); }
// List styling is opt-in: an unticked checkbox in the page, and the marker file only written when ticked.
const html = fs.readFileSync(new URL("./template.html", import.meta.url), "utf8");
assert.match(html, /<input type="checkbox" id="styling">/, "styling checkbox must exist and be unticked");
assert.match(html, /getElementById\("styling"\)\.checked[\s\S]{0,80}hs\/list-styling\.on/, "marker written only when ticked");
// SampQOL 0.5.0 layout (one .so per firmware, no mpcqol.so): a clear "not packaged yet" message, not "No mpcqol.so found".
const rootAt = new Function(html.match(/function rootAt\(entries\) \{[\s\S]*?\n\}/)[0] + "; return rootAt;")();
const v050 = ["autorun.sh", "autorun/autorun.sh", "autorun/qol-run.sh", "autorun/mpcqol-130.so", "autorun/mpcqol-1408.so"]
  .map(p => ["SampQOL-OS-v0.5.0/" + p, null]);
assert.throws(() => rootAt(v050), /SampQOL 0\.5\.0 or newer\. This page cannot package it yet/);
assert.throws(() => rootAt(v050), /1\.4\.0\.8[\s\S]*hs-effects-sampqol-v1\.0\.0[\s\S]*VST2 Plugins/, "0.5.x message says where to get the plugins");
assert.throws(() => rootAt([["notes/readme.txt", null]]), /No mpcqol\.so found/);
assert.equal(rootAt([["x/mpcqol.so", 1], ["x/qol-run.sh", 2]]).size, 2, "a mpcqol.so release still resolves");
console.log(`installer ok (${src ? "real" : "synthetic"} SampQOL ${version}, ${out.size} files)`);
