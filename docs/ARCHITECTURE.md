# Architecture

## Principles

1. **One engine, three hosts.** The whole audit is a dependency-light C++17 library (`engine/`) compiled to:
   * native CLI `dist/booka11y` (host libxml2 for XSD),
   * WASI CLI `dist/booka11y.wasm` (no XSD at runtime; `xsd_stub.cpp`),
   * WASI reactor `dist/booka11y_reactor.wasm` (browser ABI: `bn_alloc`, `bn_free`, `bn_out_ptr`, `bn_out_len`,
     `bn_audit`, `bn_rules`, `bn_engine_version`, `bn_abi_version`).
   The audit path after XSD validation is identical everywhere, which is why native↔WASM reports are byte-identical.
2. **XSD is a host service, not part of the engine.** Native libxml2 and browser `libxml2-wasm` produce a small JSON
   document (`{ "items": [ { "index", "status", "schema", "engine", "namespace", "errors": [...] } ] }`) that is
   passed to the engine (`--xsd-json FILE` natively, the 4th `bn_audit` argument in WASM). The engine owns the
   policy for what an invalid/skipped/not-run XSD result means in the report.
3. **Deterministic by construction.** No timestamps, no locale-dependent formatting, no hash-map iteration order in
   output; all arrays are explicitly ordered. Same inputs → byte-identical JSON.
4. **Fail closed, declare limits.** Every unreadable file, skipped XSD, unparseable content document or unsupported
   version becomes a visible issue and, where needed, downgrades dependent findings to “not verified”. Nothing is
   silently treated as valid.
5. **Untrusted host input.** The XSD-result JSON from either host is re-validated in the engine: only `valid`,
   `invalid`, `skipped` and `not_run` are accepted (anything else becomes `not_run`), a `valid` claim carrying
   validator diagnostics is treated as `invalid`, and a missing/unreadable result always yields an explicit
   `ONIX_XSD_NOT_RUN` issue (once).

6. **Zero upload.** The web app is static HTML/CSS/JS with the engine, schemas and `libxml2-wasm` inlined; no
   `fetch`/XHR for user data.

## Engine modules (`engine/`)

| File | Responsibility |
|---|---|
| `common.hpp` | version strings, small helpers, ISBN normalisation (`normalize_isbn`), title normalisation, string utilities, severity ordering |
| `xml.hpp/.cpp` | Own XML 1.0 parser: UTF-8 validation, BOM/CRLF normalisation, namespaces, attributes, entities (`&amp; &lt; &gt; &quot; &apos;` and numeric char refs only), line/column tracking, tree in document order. Policy switch `allow_doctype` (ONIX: reject any DOCTYPE; EPUB XHTML: skip DOCTYPE, never fetch/expand). Limits: 64 MB input, nesting 512. Rejects NUL, duplicate attributes, mismatched tags, unknown entity references |
| `json.hpp` | Minimal JSON value model + parser (for the XSD bridge) and serializer (compact / pretty) with correct escaping |
| `dom.hpp` | Small helpers over the XML tree (children by local name, string value, attribute lookup) |
| `onix.hpp/.cpp` | ONIX 3.0/3.1 message parsing (reference + short tags via `shortmap.inc`), List 196 feature codes with official labels + observable flags, List 143 hazard codes, conformance/WCAG/level code sets, ISBN extraction, summary/certifier/date, warning-level structural checks |
| `zip.hpp/.cpp` | Thin C++ wrapper over vendored **miniz** (patched, see `THIRD_PARTY_NOTICES.md`): open ZIP from memory, entry limits (4,096 entries), per-entry uncompressed limit, 250× expansion-ratio guard, CRC check, read only into memory |
| `epub.hpp/.cpp` | EPUB container/OPF/spine/nav/NCX reading; accessibility metadata (`schema:*`, `dcterms:conformsTo`, `a11y:*`); spine XHTML observation: `img` alt/decorative, SVG images, headings, MathML, ARIA attrs/roles, nav toc/landmarks/page-list, pagebreak markers, SMIL overlays, audio/video elements, fixed-layout/viewport, language tags; warnings for unparseable content |
| `audit.hpp/.cpp` | The rules engine (53 issue IDs): metadata rules mirroring Ace 1.4.6, ONIX structural rules, product matching, 20-row claim matrix, conformance + hazard + summary comparison, repair snippet generation with safety labels, score/verdict, JSON/CSV/SARIF/HTML rendering, portfolio wrapper |
| `xsd_native.hpp/.cpp` | Native XSD validation with libxml2: namespace/root dispatch → one of four official BookProduct schemas, schema compiled once and cached (owning `SchemaCache`), structured error collection, JSON bridge output |
| `xsd_stub.cpp` | WASM replacement: returns `not_run` for the CLI wasm; not used by the reactor |
| `wasm_api.cpp` | Reactor exports: copies inputs from WASM memory, runs `audit_to_json`, returns pointer/length into a static result buffer |
| `main.cpp` | CLI: argument parsing, schema discovery, `xsd_validate_onix_native`, portfolio cartesian product, formats, exit codes, `rules`, `version` |
| `miniz.c/.h` | Vendored miniz 3.x (MIT) with the local pointer-overflow guard patch |

## Web app (`web_src/` → `web/`)

* `index.template.html`: single-page site (hero, tool, results, how-it-works, checks, comparison table, pricing,
  FAQ, privacy, footer) with SEO meta, canonical/OG tags, JSON-LD (`WebApplication` + `FAQPage`), skip link,
  ARIA landmarks/labels. Placeholders `%%SITE_URL%%`, `%%PRO_URL%%`, `%%REPO_URL%%` filled by `tools/build_web.py`.
* `styles.css`: self-contained responsive stylesheet (no webfonts, no external assets), light/dark-friendly contrast,
  focus styles, reduced-motion friendliness.
* `generated_assets.js` (generated): base64+gzip of the four inlined official XSDs, the engine reactor bytes and the
  demo EPUB/ONIX pair. Keeps `index.html` small and the JS bundle as one cacheable file.
* `app.js`: UI state, drag/drop and file inputs (copies `Array.from(input.files)` before resetting), ZIP-free XSD
  selection: decompress schema with `DecompressionStream('gzip')`, validate ONIX with `libxml2-wasm` 0.7.2, call
  the reactor `bn_audit(onixPtr, onixLen, epubPtr, epubLen, xsdJsonPtr, xsdJsonLen)`, parse the report, render:
  verdict/score cards, summary counts, issues grouped by severity, 20-row matrix, conformance/hazard cards,
  repair snippets with copy buttons, raw JSON viewer; export JSON/CSV/SARIF/HTML via Blob downloads; portfolio
  view for multiple pairs; demo loader; error banner.
* `tools/build_web.py` (track root): inlines XSD includes into single schema strings (stripping XML declaration +
  leading comments, resolving `<xs:include schemaLocation>`), gzip+base64 embeds, runs esbuild on `app.js` as
  ESM with `--define:import.meta.url="file:///booka11y/app.js"` and alias `libxml2-wasm`, wraps the bundle in
  `(async () => { ... })();`, checks no static import/export remains, writes `web/` and
  `benchmarks/web_build_sizes.json` with sha256 prefixes.

## Data flow (browser)

```
File API ──► ONIX bytes ──► gzip-inflate XSD (DecompressionStream) ──► libxml2-wasm validate ──► xsd_json
         └─► EPUB bytes ─────────────────────────────────────────────────────────────────────────────┐
                                                                                                      ▼
             report JSON  ◄──  booka11y_reactor.wasm  bn_audit(onix, epub, xsd_json)  ◄── WASM memory copies
                  │
                  ├─► DOM rendering (cards, matrix, issues, repairs)
                  └─► exports: JSON (verbatim) · CSV · SARIF 2.1.0 · standalone HTML
```

## Sizes (release build)

| Artifact | Size |
|---|---|
| `dist/booka11y` (native) | ~702 KB |
| `dist/booka11y.wasm` (WASI CLI) | ~915 KB |
| `dist/booka11y_reactor.wasm` | 589,378 bytes |
| `web/index.html` | 27,634 B |
| `web/styles.css` | 28,095 B |
| `web/app.js` | 3,561,151 B (gzip 2,114,483 B) |
| Web total | 3,616,880 B raw / 2,128,868 B gzip |

## Memory / performance

Single-threaded; ~60 ms and ~27 MB RSS per native audit including one-time XSD compile (~21 ms / 6.2 MB without XSD);
engine audit alone ~7 ms mean in release fuzzing. Browser demo pair end-to-end (XSD + engine + render) ≈ 220 ms
after the page load. See `../benchmarks/report.md`.
