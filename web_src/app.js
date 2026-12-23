// BookA11y Bridge — browser application.
// 100% local: libxml2-wasm validates ONIX XML against bundled EDItEUR XSDs; the C++17 audit engine
// (compiled to a WASI reactor) performs the ONIX <-> EPUB cross-audit inside the same tab.
// No fetch(), no XMLHttpRequest, no cookies, no analytics, no third-party requests of any kind.
import { XmlDocument, XsdValidator } from 'libxml2-wasm';
import { ASSETS } from './generated_assets.js';

const APP_VERSION = ASSETS.version;
const ENGINE_STR = 'booka11y-engine ' + APP_VERSION;
const XSD_ENGINE = 'libxml2-wasm 0.7.2';
const MAX_ONIX_BYTES = 16 * 1024 * 1024;
const MAX_EPUB_BYTES = 48 * 1024 * 1024;
const MAX_FILES_PER_SIDE = 24;

// ---------------------------------------------------------------- tiny helpers
const $ = (sel, root = document) => root.querySelector(sel);
const SVG_NS = 'http://www.w3.org/2000/svg';

function ico(name, cls) {
  const svg = document.createElementNS(SVG_NS, 'svg');
  svg.setAttribute('class', 'ico' + (cls ? ' ' + cls : ''));
  svg.setAttribute('aria-hidden', 'true');
  const use = document.createElementNS(SVG_NS, 'use');
  use.setAttribute('href', '#i-' + name);
  svg.append(use);
  return svg;
}

function scoreRing(score) {
  const pct = Math.max(0, Math.min(100, Number(score) || 0));
  const C = 333.01; // 2πr, r = 53 (viewBox 120)
  const svg = document.createElementNS(SVG_NS, 'svg');
  svg.setAttribute('class', 'score-ring');
  svg.setAttribute('viewBox', '0 0 120 120');
  svg.setAttribute('aria-hidden', 'true');
  for (const cls of ['ring-track', 'ring-fill']) {
    const circle = document.createElementNS(SVG_NS, 'circle');
    circle.setAttribute('class', cls);
    circle.setAttribute('cx', '60');
    circle.setAttribute('cy', '60');
    circle.setAttribute('r', '53');
    if (cls === 'ring-fill') circle.style.setProperty('--ring-offset', (C * (1 - pct / 100)).toFixed(2));
    svg.append(circle);
  }
  return svg;
}

function unb64(b64) {
  const bin = atob(b64);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}

async function gunzipB64(b64) {
  const bytes = unb64(b64);
  const stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream('gzip'));
  return new Uint8Array(await new Response(stream).arrayBuffer());
}

async function gunzipText(b64) {
  return new TextDecoder('utf-8').decode(await gunzipB64(b64));
}

function fmtBytes(n) {
  if (n < 1024) return n + ' B';
  if (n < 1024 * 1024) return (n / 1024).toFixed(n < 10240 ? 1 : 0) + ' KB';
  return (n / 1024 / 1024).toFixed(2) + ' MB';
}

function escHtml(s) {
  return String(s == null ? '' : s).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
}

function errText(e) {
  if (!e) return 'unknown error';
  if (Array.isArray(e.details) && e.details.length) {
    const d = e.details[0];
    return String(d.message || e.message || e).trim();
  }
  return String(e.message || e).slice(0, 400);
}

function h(tag, props, ...kids) {
  const el = document.createElement(tag);
  if (props) {
    for (const [k, v] of Object.entries(props)) {
      if (v == null || v === false) continue;
      if (k === 'class') el.className = v;
      else if (k === 'text') el.textContent = v;
      else if (k === 'on' && typeof v === 'object') {
        for (const [ev, fn] of Object.entries(v)) el.addEventListener(ev, fn);
      } else if (k === 'dataset') Object.assign(el.dataset, v);
      else if (k === 'style' && typeof v === 'object') Object.assign(el.style, v);
      else el.setAttribute(k, v === true ? '' : String(v));
    }
  }
  for (const kid of kids.flat(Infinity)) {
    if (kid == null || kid === false) continue;
    el.append(kid instanceof Node ? kid : document.createTextNode(String(kid)));
  }
  return el;
}

let toastTimer = null;
function toast(msg) {
  let t = $('#toast');
  if (!t) {
    t = h('div', { id: 'toast', class: 'toast', role: 'status', 'aria-live': 'polite' });
    document.body.append(t);
  }
  t.textContent = msg;
  t.classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => t.classList.remove('show'), 2200);
}

async function copyText(text) {
  try {
    if (navigator.clipboard && window.isSecureContext) {
      await navigator.clipboard.writeText(text);
    } else {
      const ta = h('textarea', { style: { position: 'fixed', left: '-9999px', top: '0' }, readonly: true });
      ta.value = text;
      document.body.append(ta);
      ta.select();
      document.execCommand('copy');
      ta.remove();
    }
    toast('Copied to clipboard');
    return true;
  } catch (e) {
    toast('Copy failed — select the text manually');
    return false;
  }
}

async function copyFromButton(btn, text) {
  const ok = await copyText(text);
  if (!ok || !btn) return;
  btn.classList.add('copied');
  btn.replaceChildren(ico('check'), 'Copied');
  clearTimeout(btn._resetTimer);
  btn._resetTimer = setTimeout(() => {
    btn.classList.remove('copied');
    btn.replaceChildren(ico('copy'), 'Copy snippet');
  }, 1800);
}

// ---------------------------------------------------------------- WASI reactor + engine
const wasiStubs = {
  fd_close: () => 8,
  fd_prestat_get: () => 8,
  fd_prestat_dir_name: () => 8,
  fd_seek: () => 8,
  fd_write: () => 0,
  poll_oneoff: () => 52,
  proc_exit: (code) => { throw new Error('engine exited with code ' + code); },
};

let enginePromise = null;
function getEngine() {
  if (!enginePromise) {
    enginePromise = (async () => {
      const bytes = await gunzipB64(ASSETS.engineWasmGz);
      const mod = new WebAssembly.Module(bytes);
      const imports = {};
      for (const im of WebAssembly.Module.imports(mod)) {
        imports[im.module] = imports[im.module] || {};
        if (im.module === 'wasi_snapshot_preview1' && wasiStubs[im.name]) imports[im.module][im.name] = wasiStubs[im.name];
        else imports[im.module][im.name] = () => 0;
      }
      const inst = new WebAssembly.Instance(mod, imports);
      const ex = inst.exports;
      if (typeof ex._initialize === 'function') ex._initialize();
      const enc = new TextEncoder();
      const dec = new TextDecoder('utf-8');
      return {
        audit(onixBytes, epubBytes, xsdJson) {
          const xsdBytes = enc.encode(xsdJson);
          const pO = ex.bn_alloc(onixBytes.length || 1);
          const pE = ex.bn_alloc(epubBytes.length || 1);
          const pX = ex.bn_alloc(xsdBytes.length || 1);
          try {
            new Uint8Array(ex.memory.buffer, pO, onixBytes.length).set(onixBytes);
            new Uint8Array(ex.memory.buffer, pE, epubBytes.length).set(epubBytes);
            new Uint8Array(ex.memory.buffer, pX, xsdBytes.length).set(xsdBytes);
            const len = ex.bn_audit(pO, onixBytes.length, pE, epubBytes.length, pX, xsdBytes.length);
            const ptr = ex.bn_out_ptr();
            return dec.decode(new Uint8Array(ex.memory.buffer, ptr, len));
          } finally {
            ex.bn_free(pO);
            ex.bn_free(pE);
            ex.bn_free(pX);
          }
        },
      };
    })();
  }
  return enginePromise;
}

// ---------------------------------------------------------------- ONIX XSD validation (libxml2-wasm)
const XSD_LABELS = {
  'onix30-ref': 'ONIX 3.0 BookProduct XSD (reference tags)',
  'onix30-short': 'ONIX 3.0 BookProduct XSD (short tag)',
  'onix31-ref': 'ONIX 3.1 BookProduct XSD (reference tags)',
  'onix31-short': 'ONIX 3.1 BookProduct XSD (short tag)',
};

const validatorPromises = {};
function getValidator(key) {
  if (!validatorPromises[key]) {
    validatorPromises[key] = (async () => {
      const xml = await gunzipText(ASSETS.schemas[key].gz);
      const sdoc = XmlDocument.fromString(xml);
      return XsdValidator.fromDoc(sdoc);
    })();
    validatorPromises[key].catch(() => { delete validatorPromises[key]; });
  }
  return validatorPromises[key];
}

function disposeDoc(doc) {
  try {
    if (doc && typeof doc[Symbol.dispose] === 'function') doc[Symbol.dispose]();
    else if (doc && typeof doc.dispose === 'function') doc.dispose();
  } catch (e) { /* ignore */ }
}

function xsdBase(extra) {
  return Object.assign({ index: 0, status: 'not_run', schema: '', engine: XSD_ENGINE, namespace: '', errors: [] }, extra);
}

async function validateOnixXsd(onixBytes, timing) {
  const text = new TextDecoder('utf-8').decode(onixBytes).replace(/^\uFEFF/, '');
  if (!text.trim()) {
    return { items: [xsdBase({ status: 'skipped', errors: [{ line: 0, code: 'XML_PARSE', message: 'ONIX file is empty; schema validation was not attempted' }] })] };
  }
  // ONIX messages never need a DTD; refusing DOCTYPE/ENTITY keeps entity expansion out of the browser validator.
  if (/<!DOCTYPE|<!ENTITY/i.test(text)) {
    return { items: [xsdBase({ status: 'skipped', errors: [{ line: 0, code: 'XSD_DTD', message: 'DOCTYPE/ENTITY declarations are not accepted in ONIX messages; XSD validation skipped' }] })] };
  }
  let doc;
  try {
    doc = XmlDocument.fromString(text);
  } catch (e) {
    const line = (e && Array.isArray(e.details) && e.details[0] && e.details[0].line) || 0;
    return { items: [xsdBase({ status: 'skipped', errors: [{ line, code: 'XML_PARSE', message: 'XML is not well-formed; schema validation was not attempted: ' + errText(e) }] })] };
  }
  try {
    let rootName = '', ns = '';
    try {
      const r = doc.root;
      rootName = r.name || '';
      ns = r.namespaceUri || '';
    } catch (e) {
      return { items: [xsdBase({ status: 'skipped', errors: [{ line: 0, code: 'XML_PARSE', message: 'XML document has no root element' }] })] };
    }
    let key = '';
    if (ns.includes('/onix/3.0/')) key = ns.includes('/short') ? 'onix30-short' : 'onix30-ref';
    else if (ns.includes('/onix/3.1/')) key = ns.includes('/short') ? 'onix31-short' : 'onix31-ref';
    if (!key) {
      return { items: [xsdBase({ status: 'skipped', namespace: ns, errors: [{ line: 0, code: 'XSD_NS', message: "namespace '" + ns + "' is not an ONIX 3.0/3.1 namespace; no bundled schema applies" }] })] };
    }
    const label = XSD_LABELS[key];
    const rootOk = rootName === 'ONIXMessage' || (key.endsWith('-short') && rootName === 'ONIXmessage');
    if (!rootOk) {
      return { items: [xsdBase({ status: 'skipped', schema: label, namespace: ns, errors: [{ line: 0, code: 'XSD_ROOT', message: "root element '" + rootName + "' is not ONIXMessage; no BookProduct schema applies" }] })] };
    }
    let validator;
    const t0 = performance.now();
    try {
      validator = await getValidator(key);
    } catch (e) {
      return { items: [xsdBase({ status: 'skipped', schema: label, namespace: ns, errors: [{ line: 0, code: 'XSD_COMPILE', message: 'could not compile the bundled schema: ' + errText(e) }] })] };
    }
    timing.compileMs += performance.now() - t0;
    const t1 = performance.now();
    try {
      validator.validate(doc);
      timing.validateMs += performance.now() - t1;
      return { items: [xsdBase({ status: 'valid', schema: label, namespace: ns })] };
    } catch (e) {
      timing.validateMs += performance.now() - t1;
      let errs = [];
      if (Array.isArray(e.details)) {
        errs = e.details
          .map((d) => ({ line: (d.line | 0) || 0, code: 'XSD_INVALID', message: String(d.message || '').trim() }))
          .filter((x) => x.message);
        const seen = new Set();
        errs = errs.filter((x) => { const k = x.line + '\u0000' + x.message; if (seen.has(k)) return false; seen.add(k); return true; });
      }
      if (!errs.length) errs = [{ line: 0, code: 'XSD_INVALID', message: errText(e) || 'schema validator rejected the document' }];
      return { items: [xsdBase({ status: 'invalid', schema: label, namespace: ns, errors: errs.slice(0, 25) })] };
    }
  } finally {
    disposeDoc(doc);
  }
}

// ---------------------------------------------------------------- state
const state = {
  onix: [],       // [{name, bytes, size}]
  epub: [],       // [{name, bytes, size}]
  audits: [],     // [{report, jsonText, onixName, epubName, timings}] or [{error, onixName, epubName}]
  active: 0,
  running: false,
  issueFilter: 'all',
};

const els = {};
function cacheEls() {
  for (const id of ['drop-onix', 'drop-epub', 'input-onix', 'input-epub', 'list-onix', 'list-epub', 'btn-run', 'btn-demo', 'btn-clear',
    'run-status', 'run-status-text', 'progress', 'progress-bar', 'results', 'export-row', 'portfolio-bar', 'error-banner', 'report-root']) {
    els[id.replace(/-([a-z])/g, (m, c) => c.toUpperCase())] = document.getElementById(id);
  }
}

function setStatus(kind, text) {
  els.runStatus.classList.remove('busy', 'done', 'error');
  if (kind) els.runStatus.classList.add(kind);
  els.runStatusText.textContent = text;
}

function setProgress(frac) {
  if (frac == null) {
    els.progress.hidden = true;
    els.progressBar.style.width = '0%';
    return;
  }
  els.progress.hidden = false;
  els.progressBar.style.width = Math.max(0, Math.min(100, Math.round(frac * 100))) + '%';
}

function updateButtons() {
  const ready = state.onix.length > 0 && state.epub.length > 0 && !state.running;
  els.btnRun.disabled = !ready;
  els.btnClear.disabled = state.running || (state.onix.length === 0 && state.epub.length === 0);
  els.btnDemo.disabled = state.running;
}

function renderFileLists() {
  for (const [kind, host, zone] of [['onix', els.listOnix, els.dropOnix], ['epub', els.listEpub, els.dropEpub]]) {
    host.replaceChildren();
    state[kind].forEach((f, i) => {
      host.append(h('span', { class: 'file-chip' },
        h('span', { class: 'name', title: f.name, text: f.name }),
        h('span', { class: 'size', text: fmtBytes(f.size) }),
        h('button', { type: 'button', 'aria-label': 'Remove ' + f.name, title: 'Remove', text: '×', on: { click: (e) => { e.stopPropagation(); state[kind].splice(i, 1); renderFileLists(); } } })
      ));
    });
    zone.classList.toggle('has-files', state[kind].length > 0);
  }
  updateButtons();
}

async function addFiles(kind, fileList) {
  const files = Array.from(fileList || []);
  if (!files.length) return;
  const arr = state[kind];
  const max = kind === 'onix' ? MAX_ONIX_BYTES : MAX_EPUB_BYTES;
  let added = 0, skipped = 0;
  for (const f of files) {
    if (arr.length >= MAX_FILES_PER_SIDE) { skipped++; continue; }
    if (f.size > max) {
      setStatus('error', `"${f.name}" is ${fmtBytes(f.size)} — the browser tool accepts ${kind === 'onix' ? 'ONIX' : 'EPUB'} files up to ${fmtBytes(max)}. Use the native CLI for larger files.`);
      skipped++;
      continue;
    }
    try {
      const bytes = new Uint8Array(await f.arrayBuffer());
      if (!arr.some((x) => x.name === f.name && x.size === bytes.length)) {
        arr.push({ name: f.name, bytes, size: bytes.length });
        added++;
      }
    } catch (e) {
      setStatus('error', `Could not read "${f.name}": ${errText(e)}`);
      skipped++;
    }
  }
  renderFileLists();
  if (added) {
    setStatus('', `${state.onix.length} ONIX × ${state.epub.length} EPUB = ${state.onix.length * state.epub.length} pair(s) queued. Nothing has left your browser.`);
  } else if (skipped && !els.runStatus.classList.contains('error')) {
    setStatus('error', 'No files were added.');
  }
}

function setupDropZone(zone, kind) {
  const input = kind === 'onix' ? els.inputOnix : els.inputEpub;
  zone.addEventListener('click', (e) => { if (e.target.closest('button')) return; input.click(); });
  zone.addEventListener('keydown', (e) => {
    if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); input.click(); }
  });
  zone.addEventListener('dragover', (e) => { e.preventDefault(); zone.classList.add('dragover'); });
  zone.addEventListener('dragleave', () => zone.classList.remove('dragover'));
  zone.addEventListener('drop', (e) => {
    e.preventDefault();
    zone.classList.remove('dragover');
    if (e.dataTransfer && e.dataTransfer.files) addFiles(kind, e.dataTransfer.files);
  });
  input.addEventListener('change', () => { const f = Array.from(input.files || []); input.value = ''; addFiles(kind, f); });
}

function setRunBusy(on) {
  if (!els.btnRun) return;
  els.btnRun.classList.toggle('is-busy', !!on);
  els.btnRun.setAttribute('aria-busy', on ? 'true' : 'false');
  const label = document.getElementById('btn-run-label');
  if (label) label.textContent = on ? 'Auditing locally…' : 'Run local cross-audit';
}

// ---------------------------------------------------------------- audit runner
async function runAudit() {
  if (state.running || !state.onix.length || !state.epub.length) return;
  state.running = true;
  state.audits = [];
  state.active = 0;
  state.issueFilter = 'all';
  setRunBusy(true);
  updateButtons();
  els.errorBanner.hidden = true;
  els.results.hidden = false;
  const pairs = [];
  for (const o of state.onix) for (const e of state.epub) pairs.push([o, e]);
  const tAll = performance.now();
  setProgress(0);
  setStatus('busy', 'Loading the local WASM engine…');
  try {
    await getEngine();
  } catch (e) {
    state.running = false;
    setRunBusy(false);
    updateButtons();
    setProgress(null);
    setStatus('error', 'The local WASM engine could not start: ' + errText(e));
    return;
  }
  for (let i = 0; i < pairs.length; i++) {
    const [o, e] = pairs[i];
    const t0 = performance.now();
    setStatus('busy', `Auditing ${i + 1} of ${pairs.length}: ${o.name} × ${e.name} — validating ONIX against the official EDItEUR XSD…`);
    setProgress((i + 0.1) / pairs.length);
    await new Promise((r) => setTimeout(r, 0));
    const timing = { compileMs: 0, validateMs: 0, engineMs: 0, totalMs: 0 };
    try {
      const xsd = await validateOnixXsd(o.bytes, timing);
      setStatus('busy', `Auditing ${i + 1} of ${pairs.length}: ${o.name} × ${e.name} — reading EPUB container, metadata and spine content…`);
      setProgress((i + 0.45) / pairs.length);
      await new Promise((r) => setTimeout(r, 0));
      const eng = await getEngine();
      const t1 = performance.now();
      const jsonText = eng.audit(o.bytes, e.bytes, JSON.stringify(xsd));
      timing.engineMs = performance.now() - t1;
      const report = JSON.parse(jsonText);
      timing.totalMs = performance.now() - t0;
      state.audits.push({ report, jsonText, onixName: o.name, epubName: e.name, onixSize: o.size, epubSize: e.size, timings: timing });
    } catch (err) {
      timing.totalMs = performance.now() - t0;
      state.audits.push({ error: errText(err), onixName: o.name, epubName: e.name, onixSize: o.size, epubSize: e.size, timings: timing });
    }
    setProgress((i + 1) / pairs.length);
    await new Promise((r) => setTimeout(r, 0));
  }
  state.running = false;
  setRunBusy(false);
  updateButtons();
  setProgress(null);
  const totalMs = performance.now() - tAll;
  const blocks = state.audits.filter((a) => a.report && a.report.summary.verdict === 'BLOCK').length;
  const errorsCount = state.audits.reduce((n, a) => n + (a.report ? a.report.summary.errors : 1), 0);
  const warnsCount = state.audits.reduce((n, a) => n + (a.report ? a.report.summary.warnings : 0), 0);
  const errCount = state.audits.filter((a) => a.error).length;
  if (errCount) {
    setStatus('error', `${errCount} of ${pairs.length} audit(s) failed internally; showing details in the report.`);
  } else if (blocks) {
    setStatus('done', `Done in ${(totalMs / 1000).toFixed(2)} s — ${blocks} of ${pairs.length} pair(s) BLOCK: ${errorsCount} error(s), ${warnsCount} warning(s). Everything stayed in this tab.`);
  } else {
    setStatus('done', `Done in ${(totalMs / 1000).toFixed(2)} s — ${pairs.length} pair(s) audited: ${errorsCount} error(s), ${warnsCount} warning(s). Everything stayed in this tab.`);
  }
  renderPortfolio();
  renderActive();
  els.results.scrollIntoView({ behavior: 'smooth', block: 'start' });
  try { els.results.focus({ preventScroll: true }); } catch (e) { /* ignore */ }
}

// ---------------------------------------------------------------- exports
function allReports() {
  return state.audits.filter((a) => a.report);
}

function portfolioJson(pretty) {
  const reports = allReports();
  if (reports.length === 1 && state.audits.length === 1) return reports[0].jsonText;
  const obj = { schema: 'booka11y-bridge/portfolio/1.0', tool: 'booka11y-web/' + APP_VERSION, audits: reports.map((a) => a.report) };
  return JSON.stringify(obj, null, pretty ? 2 : 0) + '\n';
}

function csvField(s) {
  s = String(s == null ? '' : s);
  if (!/[",\n\r]/.test(s)) return s;
  return '"' + s.replace(/"/g, '""') + '"';
}

function buildCsv() {
  const lines = ['audit,onix_file,epub_file,verdict,score,errors,warnings,infos,issue_id,severity,area,title,detail,suggestion'];
  state.audits.forEach((a, i) => {
    const n = i + 1;
    if (!a.report) {
      lines.push([n, csvField(a.onixName), csvField(a.epubName), 'ERROR', '', '', '', '', 'INTERNAL_ERROR', 'error', 'runtime', a.error || 'audit failed', ''].join(','));
      return;
    }
    const r = a.report;
    const pre = [n, csvField(a.onixName), csvField(a.epubName), r.summary.verdict, r.summary.score, r.summary.errors, r.summary.warnings, r.summary.infos].join(',') + ',';
    if (!r.issues.length) {
      lines.push(pre + 'NONE,pass,,No findings,,,');
    } else {
      for (const is of r.issues) {
        lines.push(pre + [csvField(is.id), csvField(is.severity), csvField(is.area), csvField(is.title), csvField(is.detail), csvField(is.suggestion)].join(','));
      }
    }
  });
  const limSeen = new Set();
  for (const a of state.audits) {
    if (!a.report || !Array.isArray(a.report.limits)) continue;
    for (const l of a.report.limits) {
      const t = String(l).replace(/[\r\n]+/g, ' ');
      if (!limSeen.has(t)) { limSeen.add(t); lines.push('# limits: ' + t); }
    }
  }
  return lines.join('\n') + '\n';
}

function buildSarif() {
  const ruleIds = new Set();
  for (const a of allReports()) for (const is of a.report.issues) ruleIds.add(is.id);
  const rules = Array.from(ruleIds).sort().map((id) => ({ id, shortDescription: { text: 'BookA11y Bridge rule ' + id } }));
  const results = [];
  state.audits.forEach((a, i) => {
    if (!a.report) return;
    for (const is of a.report.issues) {
      const level = is.severity === 'error' ? 'error' : is.severity === 'warning' ? 'warning' : 'note';
      const msg = is.title + ': ' + is.detail + (is.suggestion ? ' Suggestion: ' + is.suggestion : '');
      results.push({
        ruleId: is.id, level, message: { text: msg },
        locations: [{ physicalLocation: { artifactLocation: { uri: a.epubName } } }],
        properties: { audit: i, area: is.area, onixFile: a.onixName, epubFile: a.epubName, suggestion: is.suggestion },
      });
    }
  });
  return JSON.stringify({
    $schema: 'https://json.schemastore.org/sarif-2.1.0.json', version: '2.1.0',
    runs: [{ tool: { driver: { name: 'BookA11y Bridge', semanticVersion: APP_VERSION, informationUri: ASSETS.repo, rules } }, results }],
  }, null, 2) + '\n';
}

const MATRIX_LABELS = {
  agree: 'Agree', agree_declared: 'Agree (declared)', agree_content: 'Verified in content', onix_unverified: 'Unverifiable claim',
  onix_underclaim: 'Underclaimed in ONIX', epub_undeclares: 'Missing from EPUB metadata', undeclared_both: 'Content only · undeclared',
  onix_overclaim: 'Overclaimed in ONIX', epub_overclaim: 'EPUB overclaims', both_overclaim: 'Both overclaim',
  onix_overclaim_partial: 'Partially supported', neither: 'Not applicable',
};

function buildStandaloneHtml() {
  const reports = allReports();
  let body = '';
  state.audits.forEach((a, idx) => {
    if (!a.report) {
      body += `<h2>Audit ${idx + 1} — runtime error</h2><p>${escHtml(a.onixName)} × ${escHtml(a.epubName)}: ${escHtml(a.error)}</p>`;
      return;
    }
    const r = a.report, s = r.summary;
    body += `<h2>Audit ${idx + 1} <span class="badge ${escHtml(s.verdict)}">${escHtml(s.verdict)}</span></h2>`;
    body += `<div class="card"><div><b>ONIX:</b> <code>${escHtml(a.onixName)}</code> · ${escHtml(r.onix.release || '?')} ${escHtml(r.onix.format)} · XSD ${escHtml(r.onix.xsd.status)}<br><b>EPUB:</b> <code>${escHtml(a.epubName)}</code> · <i>${escHtml(r.epub.title || '?')}</i><br><b>Match:</b> ${escHtml(r.match.status)} / ${escHtml(r.match.method || '—')} · ${escHtml(r.match.record_reference)}</div>`;
    body += `<p class="meta">Score ${s.score}/100 · errors ${s.errors} · warnings ${s.warnings} · notes ${s.infos} · passes ${s.passes} · claims supported ${s.claims_supported}/${s.claims_checked}</p></div>`;
    body += '<h3>Findings</h3>';
    if (!r.issues.length) body += '<div class="card">No findings.</div>';
    else {
      body += '<div class="card"><table><thead><tr><th>Severity</th><th>Rule</th><th>Finding</th><th>Evidence</th><th>Next step</th></tr></thead><tbody>';
      for (const is of r.issues) {
        body += `<tr><td class="sev-${escHtml(is.severity)}">${escHtml(is.severity)}</td><td><code>${escHtml(is.id)}</code></td><td><b>${escHtml(is.title)}</b><br><span class="muted">${escHtml(is.detail)}</span></td><td>${(is.evidence || []).map((e) => `<div><code>${escHtml(e)}</code></div>`).join('')}</td><td>${escHtml(is.suggestion)}</td></tr>`;
      }
      body += '</tbody></table></div>';
    }
    body += '<h3>Claim matrix</h3><div class="card"><table><thead><tr><th>Feature</th><th>ONIX codes</th><th>EPUB values</th><th>Observed content</th><th>Status</th><th>Detail</th></tr></thead><tbody>';
    for (const rw of r.matrix) {
      body += `<tr><td><b>${escHtml(rw.label)}</b></td><td>${(rw.onix_codes || []).map((c) => `<code>${escHtml(c)}</code>`).join(' ')}</td><td>${(rw.epub_values || []).map((c) => `<code>${escHtml(c)}</code>`).join(' ')}</td><td>${escHtml(rw.observed)}</td><td><b>${escHtml(MATRIX_LABELS[rw.status] || rw.status)}</b></td><td>${escHtml(rw.detail)}</td></tr>`;
    }
    body += '</tbody></table></div>';
    if (r.repairs.length) {
      body += '<h3>Repair snippets</h3>';
      for (const rp of r.repairs) {
        body += `<div class="card"><b>${escHtml(rp.target)} — ${escHtml(rp.title)}</b> <span class="pill">${escHtml(rp.safety)}</span><p class="muted">${escHtml(rp.rationale)}</p><pre>${escHtml(rp.snippet)}</pre></div>`;
      }
    }
    body += '<h3>Scope &amp; limits</h3><div class="card"><ul>' + r.limits.map((l) => `<li>${escHtml(l)}</li>`).join('') + '</ul></div>';
  });
  return `<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>BookA11y Bridge — audit report</title><style>
:root{--paper:#f4efe4;--sheet:#fffdf8;--ink:#1b1a17;--muted:#5e584c;--rule:#d5ccba;--rule2:#e6dfd0;--reds:#f8e2de;--ambers:#f7ebd3;--greens:#e0efe6}
*{box-sizing:border-box}body{font-family:"Avenir Next",Avenir,"Segoe UI","Helvetica Neue",Helvetica,Arial,sans-serif;margin:0;background:var(--paper);color:var(--ink);line-height:1.6;font-size:15px}
main{max-width:1120px;margin:0 auto;padding:36px 24px 64px}
h1,h2,h3{font-family:"Iowan Old Style","Palatino Linotype",Palatino,Georgia,serif;letter-spacing:-.015em}
h1{font-size:30px;line-height:1.08;margin:0 0 8px}
h2{font-size:23px;line-height:1.15;margin:36px 0 10px;padding-bottom:8px;border-bottom:1px solid var(--ink)}
h3{font-size:18px;margin:24px 0 8px}
header.doc{border-bottom:2px solid var(--ink);padding-bottom:14px;margin-bottom:22px}
.card{background:var(--sheet);border:1px solid var(--rule);border-radius:4px;padding:16px 18px;margin:10px 0}
.meta,.muted{color:var(--muted);font-size:12.5px}
.badge{display:inline-block;padding:3px 9px;border-radius:2px;font-weight:800;font-size:10.5px;letter-spacing:.08em;vertical-align:middle;border:1px solid transparent}
.badge.BLOCK{background:var(--reds);color:#7c1b14;border-color:#e2b3ac}.badge.REVIEW{background:var(--ambers);color:#6d4100;border-color:#e1c489}.badge.CLEAR{background:var(--greens);color:#0f4d32;border-color:#b3d6c2}
table{width:100%;border-collapse:collapse;font-size:12.5px;margin:6px 0}
th,td{text-align:left;padding:8px 9px;border-bottom:1px solid var(--rule2);vertical-align:top}
th{background:#ebe4d5;font-size:10px;text-transform:uppercase;letter-spacing:.09em;color:var(--ink)}
code,pre{font-family:"SF Mono","JetBrains Mono",Menlo,Consolas,monospace;font-size:11.5px}
pre{background:#171612;color:#ece5d8;padding:12px 14px;border-radius:3px;overflow:auto;white-space:pre-wrap;line-height:1.55}
code{background:#ebe4d5;padding:1px 4px;border-radius:2px;overflow-wrap:anywhere}
pre code{background:transparent;padding:0}
.sev-error{color:#7c1b14;font-weight:700}.sev-warning{color:#6d4100;font-weight:700}.sev-info{color:#163f78;font-weight:700}
.pill{display:inline-block;background:#ebe4d5;border:1px solid var(--rule);border-radius:2px;padding:2px 7px;font-family:ui-monospace,Menlo,Consolas,monospace;font-size:10px}
@media print{body{background:#fff}main{padding:0}.card,pre,table{break-inside:avoid}}
</style></head><body><main><header class="doc"><h1>BookA11y Bridge — ONIX ↔ EPUB accessibility cross-audit</h1><p class="meta">Generated locally by BookA11y Bridge ${escHtml(APP_VERSION)} · EAA preflight only — not EPUBCheck, not Ace, not a legal certification. · ${new Date().toISOString().slice(0, 10)}</p></header>${body}<p class="meta">BookA11y Bridge · zero-upload local audit report · v${escHtml(APP_VERSION)}</p></main></body></html>\n`;
}

function download(name, text, mime) {
  const blob = new Blob([text], { type: mime });
  const url = URL.createObjectURL(blob);
  const a = h('a', { href: url, download: name });
  document.body.append(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 4000);
}

function safeStem(name) {
  return String(name).replace(/\.[^.]+$/, '').replace(/[^A-Za-z0-9._-]+/g, '_').slice(0, 40) || 'audit';
}

function renderExports() {
  const host = els.exportRow;
  host.replaceChildren();
  if (!state.audits.length) return;
  const multi = state.audits.length > 1;
  const stem = multi ? 'booka11y-portfolio' : 'booka11y-' + safeStem(state.audits[state.active] ? state.audits[state.active].epubName : 'audit');
  const btn = (label, title, fn, iconName) => h('button', { type: 'button', class: 'btn btn-secondary btn-sm', title, on: { click: fn } }, ico(iconName), label);
  host.append(
    btn('JSON', 'Download deterministic JSON audit report', () => download(stem + '.json', portfolioJson(!multi), 'application/json'), 'download'),
    btn('CSV', 'Download findings as CSV', () => download(stem + '.csv', buildCsv(), 'text/csv'), 'download'),
    btn('SARIF', 'Download SARIF 2.1.0 for code scanning', () => download(stem + '.sarif', buildSarif(), 'application/sarif+json'), 'download'),
    btn('HTML', 'Download a standalone report', () => download(stem + '.html', buildStandaloneHtml(), 'text/html'), 'download'),
    btn('Print', 'Print the current report', () => window.print(), 'printer'),
  );
}

// ---------------------------------------------------------------- rendering
function verdictHeadline(r) {
  const v = r.summary.verdict;
  if (v === 'BLOCK') return r.match.status === 'matched'
    ? 'Do not publish these accessibility claims as they stand.'
    : 'The pair does not line up — fix the blocking errors before comparing claims.';
  if (v === 'REVIEW') return 'Almost aligned — review the warnings before publishing.';
  return 'ONIX and EPUB agree on everything this audit can verify.';
}

function verdictSub(r) {
  const s = r.summary;
  const parts = [];
  parts.push(s.errors ? `${s.errors} error${s.errors === 1 ? '' : 's'}` : 'no errors');
  parts.push(s.warnings ? `${s.warnings} warning${s.warnings === 1 ? '' : 's'}` : 'no warnings');
  parts.push(`${s.claims_supported} of ${s.claims_checked} checkable ONIX claims supported by content`);
  return parts.join(' · ') + '.';
}

function renderPortfolio() {
  const bar = els.portfolioBar;
  bar.replaceChildren();
  if (state.audits.length <= 1) { bar.hidden = true; return; }
  bar.hidden = false;
  state.audits.forEach((a, i) => {
    const verdict = a.report ? a.report.summary.verdict : 'ERROR';
    const b = h('button', {
      type: 'button', class: 'pf-chip' + (i === state.active ? ' active' : ''), 'aria-pressed': i === state.active ? 'true' : 'false',
      title: `${a.onixName} × ${a.epubName}`,
      on: { click: () => { state.active = i; state.issueFilter = 'all'; renderPortfolio(); renderActive(); } },
    },
      h('span', { class: 'vdot ' + (verdict === 'ERROR' ? 'BLOCK' : verdict), 'aria-hidden': 'true' }),
      h('span', { text: String(i + 1) }),
      h('span', { class: 'pf-name', text: a.epubName }),
      h('span', { class: 'badge ' + (verdict === 'ERROR' ? 'sev-error' : verdict), style: { fontSize: '10px', padding: '1px 7px' }, text: verdict === 'ERROR' ? 'Error' : verdict }),
    );
    bar.append(b);
  });
}

function renderActive() {
  renderExports();
  const host = els.reportRoot;
  host.replaceChildren();
  const a = state.audits[state.active];
  if (!a) return;
  if (a.error) {
    host.append(h('div', { class: 'banner banner-error', role: 'alert' }, h('strong', { text: 'Audit failed. ' }), a.error));
    return;
  }
  const r = a.report;
  const s = r.summary;
  const v = s.verdict;

  // --- summary card
  const timing = a.timings;
  const meta = [
    ['ONIX', `${r.onix.release || '?'} · ${r.onix.format || '?'} · ${r.onix.product_count} product${r.onix.product_count === 1 ? '' : 's'}`],
    ['ONIX XSD', `${r.onix.xsd.status}${r.onix.xsd.error_count ? ' (' + r.onix.xsd.error_count + ' errors)' : ''}`],
    ['EPUB', `${r.epub.parsed ? 'EPUB ' + (r.epub.package_version || '?') : 'unreadable'} · ${fmtBytes(a.epubSize || 0)}`],
    ['Match', r.match.status === 'matched' ? `${r.match.method === 'isbn13' ? 'ISBN-13' : 'title'}${r.match.record_reference ? ' · ' + r.match.record_reference : ''}` : r.match.status],
    ['ONIX file', a.onixName],
    ['EPUB file', a.epubName],
    ['Local time', `${(timing.totalMs / 1000).toFixed(2)} s (XSD compile ${(timing.compileMs / 1000).toFixed(2)} s, validate ${timing.validateMs.toFixed(0)} ms, engine ${timing.engineMs.toFixed(0)} ms)`],
    ['Engine', `${r.engine.name} ${r.engine.version} · ruleset ${r.engine.ruleset}`],
  ];
  const summaryCard = h('div', { class: 'summary-card verdict-' + v },
    h('div', { class: 'score-box ' + v, role: 'img', 'aria-label': `Score ${s.score} out of 100, verdict ${v}` },
      scoreRing(s.score),
      h('span', { class: 'score-num', text: String(s.score) }), h('span', { class: 'score-den', text: 'of 100' })),
    h('div', { class: 'summary-main' },
      h('div', { class: 'summary-badges' },
        h('span', { class: 'badge ' + v, text: v === 'BLOCK' ? 'BLOCK · fix required' : v === 'REVIEW' ? 'REVIEW · warnings' : 'CLEAR · no findings' }),
        h('span', { class: 'pill pill-neutral', text: `${a.onixName} × ${a.epubName}` }),
      ),
      h('h3', { text: verdictHeadline(r) }),
      h('p', { class: 'summary-sub', text: verdictSub(r) }),
      h('div', { class: 'summary-counts' },
        h('span', { class: 'count-pill err', text: `${s.errors} error${s.errors === 1 ? '' : 's'}` }),
        h('span', { class: 'count-pill warn', text: `${s.warnings} warning${s.warnings === 1 ? '' : 's'}` }),
        h('span', { class: 'count-pill info', text: `${s.infos} note${s.infos === 1 ? '' : 's'}` }),
        h('span', { class: 'count-pill pass', text: `${s.passes} passing row${s.passes === 1 ? '' : 's'}` }),
        h('span', { class: 'count-pill', text: `${r.repairs.length} repair snippet${r.repairs.length === 1 ? '' : 's'}` }),
      ),
      h('div', { class: 'meta-grid' }, meta.map(([k, val]) => h('div', { class: 'meta-item' }, h('span', { class: 'meta-k', text: k }), h('span', { class: 'meta-v', text: val })))),
    ),
  );

  // --- conformance + hazards cards
  const conf = r.conformance;
  const onixConf = conf.onix, epubConf = conf.epub;
  const profile = (o) => (!o.claims && !o.declares) ? 'not declared' : ([o.spec ? 'EPUB Accessibility ' + o.spec : '', o.wcag ? 'WCAG ' + o.wcag : '', o.level ? 'Level ' + o.level : ''].filter(Boolean).join(' · ') || 'partial');
  const confCard = h('div', { class: 'card' },
    h('h3', {}, 'Conformance profile ', h('span', { class: 'badge sev-' + (conf.severity === 'pass' ? 'pass' : conf.severity) , text: conf.status.replace(/_/g, ' ') })),
    h('p', { class: 'card-sub' }, 'EPUB Accessibility specification and WCAG version/level declared by each file.'),
    h('div', { class: 'kv-rows' },
      h('div', { class: 'kv-row' }, h('span', { class: 'k', text: 'ONIX' }), h('span', { class: 'v' },
        h('strong', { text: profile(onixConf) }),
        (onixConf.codes && onixConf.codes.length) ? h('span', {}, ' · ', onixConf.codes.map((c) => h('span', { class: 'code-chip', text: c }))) : h('span', { class: 'muted', text: ' · no conformance codes' }))),
      h('div', { class: 'kv-row' }, h('span', { class: 'k', text: 'EPUB' }), h('span', { class: 'v' },
        h('strong', { text: profile(epubConf) }),
        (epubConf.declared && epubConf.declared.length) ? h('span', {}, ' · ', epubConf.declared.map((c) => h('span', { class: 'code-chip', text: c }))) : h('span', { class: 'muted', text: ' · no dcterms:conformsTo' }))),
    ),
    h('div', { class: 'status-line ' + (conf.severity === 'pass' ? 'pass' : conf.severity), text: conf.detail || (conf.status === 'not_evaluated' ? 'Not evaluated because the pair could not be matched.' : '') }),
  );

  const hz = r.hazards;
  const hzNames = [['Flashing', 0], ['Sound', 1], ['Motion simulation', 2]];
  const onixStates = (hz.onix_state || 'unstated,unstated,unstated').split(',');
  const epubStates = (hz.epub_state || 'unstated,unstated,unstated').split(',');
  const hzWord = { present: 'Present', absent: 'Absent', unknown: 'Unknown', unstated: 'Not stated' };
  const hzCard = h('div', { class: 'card' },
    h('h3', {}, 'Hazard disclosure ', h('span', { class: 'badge sev-' + (hz.severity === 'pass' ? 'pass' : hz.severity), text: (hz.status || 'not evaluated').replace(/_/g, ' ') })),
    h('p', { class: 'card-sub' }, 'Per-type comparison of ONIX List 143 codes (type 12) with EPUB schema:accessibilityHazard.'),
    h('div', { class: 'hazard-grid' }, hzNames.map(([label, i]) => h('div', { class: 'hazard-cell' },
      h('span', { class: 'hz-name', text: label }),
      h('div', { class: 'hz-row' }, h('span', { text: 'ONIX' }), h('span', { class: 'hz-' + onixStates[i], text: hzWord[onixStates[i]] || onixStates[i] })),
      h('div', { class: 'hz-row' }, h('span', { text: 'EPUB' }), h('span', { class: 'hz-' + epubStates[i], text: hzWord[epubStates[i]] || epubStates[i] })),
    ))),
    h('div', { class: 'status-line ' + (hz.severity === 'pass' ? 'pass' : hz.severity), text: hz.detail || (hz.status === 'not_evaluated' ? 'Not evaluated because the pair could not be matched.' : '') }),
  );

  // --- findings
  const counts = { all: r.issues.length, error: 0, warning: 0, info: 0 };
  for (const is of r.issues) counts[is.severity] = (counts[is.severity] || 0) + 1;
  const filters = h('div', { class: 'filters', role: 'group', 'aria-label': 'Filter findings by severity' });
  for (const [key, label] of [['all', `All (${counts.all})`], ['error', `Errors (${counts.error})`], ['warning', `Warnings (${counts.warning})`], ['info', `Notes (${counts.info})`]]) {
    filters.append(h('button', {
      type: 'button', class: 'filter-btn' + (state.issueFilter === key ? ' active' : ''), 'aria-pressed': state.issueFilter === key ? 'true' : 'false', text: label,
      on: { click: () => { state.issueFilter = key; renderActive(); } },
    }));
  }
  const issueList = h('div', { id: 'issue-list' });
  const shown = r.issues.filter((is) => state.issueFilter === 'all' || is.severity === state.issueFilter);
  if (!shown.length) {
    issueList.append(h('div', { class: 'empty-state', text: state.issueFilter === 'all' ? 'No findings. Every rule that could be evaluated passed.' : 'No findings at this severity.' }));
  }
  shown.forEach((is, idx) => {
    issueList.append(h('article', { class: 'issue ' + is.severity, style: '--i:' + idx },
      h('div', { class: 'issue-head' },
        h('span', { class: 'badge sev-' + is.severity, text: is.severity }),
        h('code', { class: 'issue-id', text: is.id }),
        h('span', { class: 'issue-area', text: is.area }),
      ),
      h('h4', { text: is.title }),
      is.detail ? h('p', { text: is.detail }) : null,
      (is.evidence && is.evidence.length) ? h('div', {}, h('span', { class: 'ev-label', text: 'Evidence' }), h('ul', { class: 'ev-list' }, is.evidence.map((e) => h('li', { text: e })))) : null,
      is.suggestion ? h('div', {}, h('span', { class: 'next-label', text: 'Next step' }), h('div', { class: 'suggestion', text: is.suggestion })) : null,
    ));
  });
  const findingsBlock = h('section', { class: 'section-block', 'aria-labelledby': 'findings-title' },
    h('h3', { id: 'findings-title', text: 'Findings' }),
    h('p', { class: 'section-sub', text: 'Every finding cites the ONIX code, EPUB metadata value or observed content fact it is based on.' }),
    filters, issueList,
  );

  // --- matrix
  const matrixBlock = h('section', { class: 'section-block', 'aria-labelledby': 'matrix-title' },
    h('h3', { id: 'matrix-title', text: 'Claim agreement matrix' }),
    h('p', { class: 'section-sub', text: 'Each row places an ONIX List 196 feature code beside the EPUB feature declaration and what the EPUB content actually shows. Rows marked “declaration-only” cannot be observed reliably and are compared as declarations.' }),
    renderMatrix(r),
    h('div', { class: 'matrix-legend' },
      h('span', { text: 'Status legend:' }),
      ['agree', 'agree_declared', 'agree_content'].map((st) => h('span', { class: 'badge sev-pass', text: MATRIX_LABELS[st] })),
      ['onix_underclaim', 'epub_undeclares', 'undeclared_both'].map((st) => h('span', { class: 'badge sev-warning', text: MATRIX_LABELS[st] })),
      ['onix_overclaim', 'both_overclaim', 'epub_overclaim', 'onix_overclaim_partial'].map((st) => h('span', { class: 'badge sev-info', text: MATRIX_LABELS[st] })),
      ['onix_unverified', 'neither'].map((st) => h('span', { class: 'badge sev-neutral', text: MATRIX_LABELS[st] })),
    ),
  );

  // --- repairs
  let repairsBlock = null;
  if (r.repairs.length) {
    repairsBlock = h('section', { class: 'section-block', 'aria-labelledby': 'repairs-title' },
      h('h3', { id: 'repairs-title', text: 'Repair snippets' }),
      h('p', { class: 'section-sub', text: 'Copy-paste drafts, never auto-applied. verified_observed = generated from a fact observed in the EPUB content; align_to_other_file = matches an explicit statement in the other file; manual_review = a commented checklist for a human.' }),
      r.repairs.map((rp) => h('div', { class: 'repair' },
        h('div', { class: 'repair-head' },
          h('span', { class: 'pill ' + (rp.target === 'ONIX' ? 'pill-onix' : 'pill-opf'), text: rp.target }),
          h('strong', { text: rp.title }),
          h('span', { class: 'safety ' + rp.safety, text: rp.safety }),
        ),
        h('p', { class: 'rationale', text: rp.rationale }),
        h('pre', { tabindex: '0', 'aria-label': 'Repair snippet' }, h('code', { text: rp.snippet })),
        h('div', { class: 'repair-actions' },
          h('button', { type: 'button', class: 'btn btn-secondary btn-sm', on: { click: (e) => copyFromButton(e.currentTarget, rp.snippet) } }, ico('copy'), 'Copy snippet'),
        ),
      )),
    );
  }

  // --- limits
  const limitsBlock = h('section', { class: 'section-block', 'aria-labelledby': 'limits-title' },
    h('h3', { id: 'limits-title', text: 'Scope & limits' }),
    h('details', { class: 'limits', open: true },
      h('summary', { text: 'What this audit does and does not claim' }),
      h('ul', {}, r.limits.map((l) => h('li', { text: l }))),
    ),
  );

  // --- Pro CTA
  const cta = h('section', { class: 'section-block', 'aria-labelledby': 'cta-title' },
    h('div', { class: 'callout' },
      h('h3', { id: 'cta-title', text: 'Want this as a gate in your release pipeline?' }),
      h('p', {}, 'The free tool already exports JSON, CSV, SARIF and HTML, and the native CLI returns exit code 1 on BLOCK. Pro adds portfolio policy thresholds, baseline regression diffs, custom crosswalk packs and priority support. ', h('a', { href: ASSETS.proUrl, target: '_blank', rel: 'noopener', text: 'Request Pro access on GitHub Issues ↗' })),
    ),
  );

  host.append(summaryCard, h('div', { class: 'two-col' }, confCard, hzCard), findingsBlock, matrixBlock, repairsBlock, limitsBlock, cta);
}

function renderMatrix(r) {
  const wrap = h('div', { class: 'table-wrap' });
  const table = h('table', { class: 'matrix' });
  table.append(h('caption', { class: 'sr-only', text: 'Claim agreement matrix: ONIX codes, EPUB values, observed content and status' }));
  table.append(h('thead', {}, h('tr', {},
    h('th', { scope: 'col', text: 'Feature' }), h('th', { scope: 'col', text: 'ONIX codes' }), h('th', { scope: 'col', text: 'EPUB values' }),
    h('th', { scope: 'col', text: 'Observed in EPUB content' }), h('th', { scope: 'col', text: 'Status' }), h('th', { scope: 'col', text: 'Evidence detail' }),
  )));
  const tbody = h('tbody');
  if (!r.matrix.length) {
    tbody.append(h('tr', {}, h('td', { colspan: '6', class: 'det', text: 'No product could be matched, so the claim matrix was not evaluated. Fix the blocking errors above first.' })));
  }
  const obsWord = { yes: 'yes', no: 'no', partial: 'partial', na: 'n/a', unknown: 'declaration-only' };
  for (const row of r.matrix) {
    const sev = row.severity === 'pass' ? 'pass' : row.severity;
    const obsKey = row.observed || 'unknown';
    tbody.append(h('tr', {},
      h('td', { class: 'feat' }, row.label, h('small', { text: row.key })),
      h('td', {}, row.onix_codes.length ? row.onix_codes.map((c) => h('span', { class: 'code-chip', text: c })) : h('span', { class: 'no-mark', text: '—' })),
      h('td', {}, row.epub_values.length ? row.epub_values.map((c) => h('span', { class: 'code-chip', text: c })) : h('span', { class: 'no-mark', text: '—' })),
      h('td', {}, h('span', { class: 'obs ' + (obsKey === 'unknown' ? 'decl' : obsKey), text: obsWord[obsKey] || obsKey })),
      h('td', {}, h('span', { class: 'badge sev-' + (sev === 'info' ? 'info' : sev), text: MATRIX_LABELS[row.status] || row.status })),
      h('td', { class: 'det', text: row.detail || '' }),
    ));
  }
  table.append(tbody);
  wrap.append(table);
  return wrap;
}

// ---------------------------------------------------------------- demo + init
async function loadDemo() {
  if (state.running) return;
  try {
    setStatus('busy', 'Loading the demo pair (embedded, no network)…');
    const [epubBytes] = await Promise.all([gunzipB64(ASSETS.demo.epubGz)]);
    const onixBytes = new TextEncoder().encode(ASSETS.demo.onixXml);
    state.onix = [{ name: ASSETS.demo.onixName, bytes: onixBytes, size: onixBytes.length }];
    state.epub = [{ name: ASSETS.demo.epubName, bytes: epubBytes, size: epubBytes.length }];
    renderFileLists();
    await runAudit();
  } catch (e) {
    setStatus('error', 'Could not load the demo pair: ' + errText(e));
  }
}

function setupNav() {
  const header = document.getElementById('site-header');
  if (header) {
    let ticking = false;
    const onScroll = () => {
      if (ticking) return;
      ticking = true;
      requestAnimationFrame(() => { header.classList.toggle('is-scrolled', window.scrollY > 6); ticking = false; });
    };
    window.addEventListener('scroll', onScroll, { passive: true });
    onScroll();
  }
  const toggle = document.getElementById('nav-toggle');
  const nav = document.getElementById('site-nav');
  if (toggle && nav) {
    const close = () => {
      document.body.classList.remove('nav-open');
      toggle.setAttribute('aria-expanded', 'false');
      toggle.setAttribute('aria-label', 'Open menu');
    };
    toggle.addEventListener('click', () => {
      const open = !document.body.classList.contains('nav-open');
      document.body.classList.toggle('nav-open', open);
      toggle.setAttribute('aria-expanded', open ? 'true' : 'false');
      toggle.setAttribute('aria-label', open ? 'Close menu' : 'Open menu');
    });
    nav.addEventListener('click', (e) => { if (e.target.closest('a')) close(); });
    document.addEventListener('keydown', (e) => {
      if (e.key === 'Escape' && document.body.classList.contains('nav-open')) { close(); toggle.focus(); }
    });
    document.addEventListener('click', (e) => {
      if (document.body.classList.contains('nav-open') && !e.target.closest('.site-header')) close();
    });
  }
  const links = Array.from(document.querySelectorAll('.site-nav a[data-nav]'));
  const targets = links.map((a) => document.getElementById(a.dataset.nav)).filter(Boolean);
  if ('IntersectionObserver' in window && targets.length) {
    const spy = new IntersectionObserver((entries) => {
      for (const en of entries) {
        if (!en.isIntersecting) continue;
        const id = en.target.id;
        links.forEach((a) => a.classList.toggle('is-active', a.dataset.nav === id));
      }
    }, { rootMargin: '-35% 0px -55% 0px', threshold: 0 });
    targets.forEach((t) => spy.observe(t));
  }
}

function setupReveal() {
  const nodes = Array.from(document.querySelectorAll('[data-reveal]'));
  if (!nodes.length) return;
  const reduced = window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  if (!('IntersectionObserver' in window) || reduced) {
    nodes.forEach((n) => n.classList.add('is-visible'));
    return;
  }
  nodes.forEach((n) => n.classList.add('reveal-init'));
  const io = new IntersectionObserver((entries) => {
    for (const en of entries) {
      if (en.isIntersecting) { en.target.classList.add('is-visible'); io.unobserve(en.target); }
    }
  }, { rootMargin: '0px 0px -8% 0px', threshold: 0.06 });
  requestAnimationFrame(() => nodes.forEach((n) => io.observe(n)));
}

function init() {
  cacheEls();
  setupDropZone(els.dropOnix, 'onix');
  setupDropZone(els.dropEpub, 'epub');
  els.btnRun.addEventListener('click', runAudit);
  els.btnDemo.addEventListener('click', loadDemo);
  els.btnClear.addEventListener('click', () => {
    if (state.running) return;
    state.onix = []; state.epub = []; state.audits = []; state.active = 0;
    renderFileLists();
    els.results.hidden = true;
    els.reportRoot.replaceChildren();
    els.portfolioBar.replaceChildren();
    setStatus('', 'Cleared. Add one ONIX file and one EPUB file to start. Nothing is sent anywhere.');
  });
  setupNav();
  setupReveal();
  updateButtons();
  // Warm up the WASM engine while the browser is idle so the first audit starts instantly.
  const warmEngine = () => { getEngine().catch(() => {}); };
  if (typeof window.requestIdleCallback === 'function') window.requestIdleCallback(warmEngine, { timeout: 2200 });
  else setTimeout(warmEngine, 450);
}

if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', init);
else init();
