#!/usr/bin/env node
// WASM reactor sanity check (Node, no dependencies): run a clean pair through the built reactor
// and validate the returned JSON report. Usage: node tests/ci_wasm_smoke.mjs <path-to-booka11y_reactor.wasm>
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const wasmPath = process.argv[2] ? path.resolve(process.argv[2]) : path.join(ROOT, 'build-cmake/wasm/booka11y_reactor.wasm');
const binary = fs.readFileSync(wasmPath);
const wasi = { proc_exit() {}, fd_write() { return 0; }, fd_close() { return 0; }, environ_sizes_get() { return 0; }, environ_get() { return 0; } };
const module = new WebAssembly.Module(binary);
const imports = {};
for (const im of WebAssembly.Module.imports(module)) {
  imports[im.module] ??= {};
  if (im.name === '__wasm_call_ctors' || im.name === 'memory') continue;
  imports[im.module][im.name] = wasi[im.name] ?? (() => 0);
}
const ex = new WebAssembly.Instance(module, imports).exports;
if (typeof ex._initialize === 'function') ex._initialize();
const enc = new TextEncoder(), dec = new TextDecoder();

function audit(onixBuf, epubBuf, xsdJson) {
  const xsdBuf = Buffer.from(xsdJson, 'utf8');
  const pO = ex.bn_alloc(onixBuf.length), pE = ex.bn_alloc(epubBuf.length), pX = ex.bn_alloc(xsdBuf.length);
  new Uint8Array(ex.memory.buffer, pO, onixBuf.length).set(onixBuf);
  new Uint8Array(ex.memory.buffer, pE, epubBuf.length).set(epubBuf);
  new Uint8Array(ex.memory.buffer, pX, xsdBuf.length).set(xsdBuf);
  const len = ex.bn_audit(pO, onixBuf.length, pE, epubBuf.length, pX, xsdBuf.length);
  const out = new Uint8Array(ex.memory.buffer, ex.bn_out_ptr(), len).slice();
  ex.bn_free(pO); ex.bn_free(pE); ex.bn_free(pX);
  return { out, text: dec.decode(out) };
}

const cleanOnix = fs.readFileSync(path.join(ROOT, 'corpus/onix/derived/clean_ref_30.xml'));
const cleanEpub = fs.readFileSync(path.join(ROOT, 'corpus/epub/derived/clean.epub'));
const demoOnix = fs.readFileSync(path.join(ROOT, 'corpus/onix/derived/overclaim_degruyter_style.xml'));
const demoEpub = fs.readFileSync(path.join(ROOT, 'corpus/epub/real/1342.epub3.images.epub'));
const validXsd = JSON.stringify({ items: [{ index: 0, status: 'valid', schema: 'ONIX 3.0 BookProduct XSD (reference tags)', engine: 'libxml2-wasm 0.7.2', namespace: 'http://ns.editeur.org/onix/3.0/reference', errors: [] }] });

const clean = JSON.parse(audit(cleanOnix, cleanEpub, validXsd).text);
if (clean.schema !== 'booka11y-bridge/audit/1.0' || clean.summary.verdict !== 'CLEAR' || clean.summary.score !== 100) {
  throw new Error('clean pair unexpected: ' + JSON.stringify(clean.summary));
}
const demo = JSON.parse(audit(demoOnix, demoEpub, JSON.stringify({ items: [{ index: 0, status: 'valid', schema: 'ONIX 3.0 BookProduct XSD (reference tags)', engine: 'libxml2-wasm 0.7.2', namespace: 'http://ns.editeur.org/onix/3.0/reference', errors: [] }] })).text);
if (demo.summary.verdict !== 'BLOCK' || demo.summary.score !== 64) {
  throw new Error('demo pair unexpected: ' + JSON.stringify(demo.summary));
}
// determinism: identical bytes across two runs
const a = audit(cleanOnix, cleanEpub, validXsd).out, b = audit(cleanOnix, cleanEpub, validXsd).out;
if (Buffer.compare(Buffer.from(a), Buffer.from(b)) !== 0) throw new Error('non-deterministic reactor output');
console.log(`WASM reactor smoke PASS: clean ${clean.summary.verdict} ${clean.summary.score}, demo ${demo.summary.verdict} ${demo.summary.score}, engine ${ex.bn_engine_version ? 'ok' : 'n/a'}`);
