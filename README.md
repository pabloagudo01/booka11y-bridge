# BookA11y Bridge

**Your ONIX says the book is accessible. Does the EPUB agree?**

A **zero-upload, offline ONIX 3.0/3.1 ↔ EPUB 3 accessibility cross-audit** that runs entirely in your browser
tab (C++17 engine compiled to WebAssembly + `libxml2-wasm`), with a native CLI built from the same engine.

> EAA / ADA / Section 508 preflight for publishers, conversion vendors, libraries and accessibility testers.
> Not EPUBCheck, not DAISY Ace, not a legal certification — it tells you where ONIX accessibility claims and the
> EPUB itself disagree, and gives you review-ready repair snippets.

```
ONIX 3.0/3.1 XML  ──►  XSD (official EDItEUR) + List 196 / 143 semantics  ─┐
                                                                           ├─►  cross-audit  ─►  BLOCK / REVIEW / CLEAR + 20-row matrix
EPUB 3 (.epub)    ──►  OPF metadata (Ace 1.4.6 rules) + observed content ─┘                   + repair snippets + JSON/CSV/SARIF/HTML
```

## Try it in 10 seconds

1. Open `web/index.html` in any modern browser (or the deployed site — live URL: `https://pabloagudo01.github.io/booka11y-bridge/`,
   ). That is the whole product — no server, no network, no account. It works
   from `file://` with Wi-Fi off.
2. Click **Load demo pair**. The demo is a **real Project Gutenberg EPUB** (*Pride and Prejudice*, #1342) paired with a
   **derived ONIX fixture** modelled on a real publisher's accessibility block (not a real ONIX record for that edition).
3. Get **BLOCK · 64/100** in ~0.25 s: 3 errors, 4 warnings, 5 notes, 11 passing rows, 3 repair snippets.
4. Drop your own ONIX and EPUB files and press **Run local cross-audit**. Export JSON, CSV, SARIF or a standalone
   HTML report.

## What it checks

**ONIX side** — well-formedness, ONIX 3.0/3.1 BookProduct, reference **and** short tags; XSD validation against the
bundled official EDItEUR schemas (3.0.8 / 3.1.3) via `libxml2-wasm` in the browser or host libxml2 in the CLI
(status always reported: `valid` / `invalid` / `skipped` / `not_run`; an unavailable XSD result is an explicit issue,
never a silent pass); List 196 codes under `ProductFormFeatureType 09` (conformance 02–04, WCAG 80–82, level 84–86,
certifier 90, date 91, summary 00, exceptions 75–77, features, hazards List 143 under type 12 only: 00, 13–18,
24–26); ISBN-10/13 normalisation + checksums; duplicate codes; empty summary; PDF/UA code on an EPUB product; EAA
exception vs conformance conflicts.

**EPUB side** — ZIP/container/OPF integrity with entry-count, size and compression-ratio guards (fail closed, nothing
extracted); accessibility metadata (required/recommended properties, vocabulary, `none` conflicts, Ace's
`unknownMotionSimultationHazard` typo, discouraged `accessibilityAPI`/`accessibilityControl`, `dcterms:conformsTo`
profiles incl. legacy URLs); observed spine content (`<img>`/SVG-image alt and decorative marking, headings,
document language, MathML, ARIA attributes/roles, nav `toc`/`landmarks`/`page-list`, page-break markers, SMIL
overlays, audio/video items, fixed-layout and viewport zoom blocking).

**Cross-audit** — ISBN-13 product matching (title fallback flagged); 20-row claim matrix (ONIX code ↔ EPUB
declaration ↔ observed content); conformance profile comparison (over- and under-claims); hazard comparison per type
(flashing, sound, motion simulation); accessibility summary presence; deterministic findings, repair snippets with
safety labels (`verified_observed`, `align_to_other_file`, `manual_review`), score and verdict.

`score = max(0, 100 − 8 × errors − 3 × warnings)` · **BLOCK** if `errors > 0` · **REVIEW** if `warnings > 0` ·
**CLEAR** otherwise. CLI exit codes: `0` no BLOCK, `1` at least one BLOCK, `2` usage/IO error. Reports contain **no
timestamps**: identical inputs → byte-identical JSON (verified native vs WASM on 15/15 corpus pairs).

## CLI quickstart

```sh
booka11y audit --onix book.xml --epub book.epub               # JSON (schema booka11y-bridge/audit/1.0)
booka11y audit --onix book.xml --epub book.epub --format html -o report.html
booka11y audit --onix feed.xml --epub title.epub --format sarif -o booka11y.sarif
booka11y audit --onix a.xml --onix b.xml --epub a.epub --epub b.epub   # portfolio: every ONIX × EPUB
booka11y rules            # 53-rule catalogue as JSON
booka11y version
```

Options: `--format json|csv|sarif|html`, `-o/--out FILE`, `--pretty`, `--no-xsd`, `--schemas DIR`, `--xsd-json FILE`
(precomputed host XSD result — the same bridge as the browser). Schema discovery: `$BOOKA11Y_SCHEMAS`,
`<exe>/schemas`, `<exe>/../schemas`, `./schemas`, `../schemas`. Full reference: `docs/CLI.md`; rules: `docs/RULES.md`.

## Privacy & security

* **0 uploads, 0 telemetry, 0 backend.** Three static files (`index.html`, `styles.css`, `app.js`); verified in
  headless Chrome: 0 external requests, 0 console errors (`benchmarks/web_check.json`).
* Hardened parsers: no entity/DTD expansion (ONIX rejects any DOCTYPE), 64 MB / nesting 512 / ZIP entry-count /
  expansion-ratio caps, libxml2 with network disabled, nothing extracted to disk. See `SECURITY.md`, `PRIVACY.md`.
* Verified: 36,000 deterministic fuzz iterations (release + ASan/UBSan, 2 seeds, 0 failures), full native CLI under
  ASan+UBSan+LSan (104 runs, 0 reports), EPUBCheck 5.4.0 + DAISY Ace 1.4.6 oracle comparison (9/9). Evidence:
  `benchmarks/report.md` + JSON files.

## Build from source

Requirements: C++17 compiler, CMake ≥ 3.16 (optional), libxml2 headers (native XSD), wasi-sdk 35 (optional, WASM),
Node + npm (web bundle only: `esbuild`, `libxml2-wasm@0.7.2`).

```sh
# canonical build: native CLI + WASI CLI + WASI reactor → dist/
./build.sh                      # set WASI_SDK=... if wasi-sdk is not auto-discovered; skip message = native only

# or with CMake (native target + optional WASM targets in build-cmake/wasm/)
cmake -S . -B build-cmake -DBOOKA11Y_BUILD_WASM=ON && cmake --build build-cmake -j2

# rebuild the offline web app (inlines the 4 official XSDs + engine reactor + libxml2-wasm via esbuild)
npm install --no-save libxml2-wasm@0.7.2 esbuild
python3 tools/build_web.py      # → web/{index.html,app.js,styles.css,robots.txt,sitemap.xml}
```

Environment variables: `CXX`, `CC`, `WASI_SDK`, `LIBXML_PREFIX` (build.sh), `LIBXML2_PREFIX` (CMake),
`BOOKA11Y_SITE_URL`, `BOOKA11Y_REPO_URL`, `BOOKA11Y_PRO_URL` (web build; replace placeholders before launch),
`BOOKA11Y_LIBXML2_WASM`, `BOOKA11Y_ESBUILD` (override node_modules paths), `BOOKA11Y_BIN` (test harnesses).

### Tests in this repository

| Command | What it proves |
|---|---|
| `python3 tests/ci_smoke.py` | 15/15 pair expectations + determinism + exit codes, official ONIX 4/4, real ONIX 47/47 XSD-valid (87 products), invalid ONIX 8/8 rejected, real EPUB 11/11 parsed |
| `sh tests/run_unit_release.sh` | 715 unit checks (ISBN, XML hardening, ZIP guards, ONIX codes, XSD bridge, audit determinism) |
| `sh tests/build_fuzz_release.sh` + `tests/bin/fuzz_driver 12000 424242 corpus out.json` | deterministic fuzz driver (release / ASan+UBSan) |
| `python3 tests/run_hardening.py` | 7 hostile ZIP fixtures + 14 CLI contract checks |
| `node tests/ci_wasm_smoke.mjs <reactor.wasm>` | WASM reactor runs `bn_audit` in Node and returns a schema-valid report (used in the CI `wasm` job) |
| `python3 tests/ci_web_static.py` | static checks: no network APIs in `web/app.js`, no external assets in `web/index.html` |

The full Track N evidence harnesses (xmllint/EPUBCheck/Ace oracles, sanitizer CLI sweep, native↔WASM parity, browser
Playwright check, benchmarks, independent `verify.py`) live in the working tree `discovery_track_n/` next to this
snapshot, with results in `benchmarks/`.

## Honest scope / declared limits

* Automated **preflight** only — not EPUBCheck, not Ace, not a legal accessibility certification and not a substitute
  for manual assistive-technology testing. Every report carries this in `limits[]`.
* ONIX XSD covers **BookProduct 3.0.8 and 3.1.3**, reference and short tags. ONIX 2.1 and other message types are out
  of scope.
* Observed-content checks cover spine XHTML only. JS-rendered/encrypted content, CSS-hidden text, reading-order
  quality and alt-text semantics are not judged. If any spine document cannot be parsed, dependent absence claims are
  downgraded to “not verified”.
* Non-observable claims (contrast, TTS hinting, transcripts, audio descriptions, extended/described math) are compared
  as metadata declarations only and reported as **unverifiable**.
* Corpus honesty: real ONIX feeds and real Gutenberg EPUBs are unmodified; the 15 *matched pairs* are declared
  **derived fixtures** (`corpus/README.md`).
* XSD pass/fail agrees with `xmllint` on 69/69 comparable corpus files, but validators differ in error wording
  (reported verbatim with the engine name).

## Repository layout

```
engine/            C++17 engine: xml/dom parser, json, onix, epub, zip (miniz), audit, xsd_native/xsd_stub, main, wasm_api
schemas/           vendored official EDItEUR ONIX 3.0.8 / 3.1.3 BookProduct XSDs (reference + short, unmodified)
dist/              prebuilt verified artifacts: booka11y (native), booka11y.wasm (WASI CLI), booka11y_reactor.wasm (browser ABI; embedded in web/app.js)
web/               deployable offline site (index.html, app.js, styles.css, robots.txt, sitemap.xml)
web_src/           web source: app.js, index.template.html, styles.css, generated_assets.js
tools/build_web.py rebuild the web bundle (esbuild + inlined XSDs + reactor + libxml2-wasm)
docs/              ARCHITECTURE.md, RULES.md, CLI.md, LAUNCH_COPY.md
examples/          sample inputs + exported reports (JSON/CSV/SARIF/HTML) + rules.json
corpus/            official samples, 47 real ONIX, 11 real EPUB, derived fixtures, pairs/cases.json, README
tests/             ci_smoke.py, unit_tests.cpp, run_unit_release.sh, fuzz_driver.cpp, run_hardening.py, wasm/web smoke
benchmarks/        report.md + web_check.json, corpus_results.json, wasm_parity.json, oracles.json, hardening.json, fuzz_*.json, bench.json
.github/workflows/ ci.yml (Linux + macOS build/tests, WASM job, web static checks)
build.sh · CMakeLists.txt · README.md · LICENSE · SECURITY.md · PRIVACY.md · THIRD_PARTY_NOTICES.md · HUMAN_LAUNCH_CHECKLIST.md
```

## Free vs Pro

**Free (this repository)** — unlimited local cross-audits, full matrix, repair snippets, all exports, CLI.
**Pro (request via GitHub Issues)** — CI gate with policy thresholds and baseline regression diffs, portfolio rules per
imprint/collection, saved baselines, custom crosswalk packs and private rule toggles, priority support.

Request Pro access (opened only if you click):
`https://github.com/pabloagudo01/booka11y-bridge/issues/new?labels=pro-access&title=Pro%20access%20request`

## Scope and honest limits

BookA11y Bridge is a local EAA coherence preflight for ONIX 3.0/3.1 ↔ EPUB 3. It **does not validate the OCF container** (for example the `mimetype` entry, or full OCF structure beyond what is needed to locate the OPF) and **does not replace EPUBCheck, DAISY Ace or issue legal certification**. Run EPUBCheck, DAISY Ace and manual assistive-technology testing before claiming conformance. The same limits appear in the web app and in every exported report (`limits` array in JSON, and the HTML/CSV/SARIF exports).

## License

MIT for BookA11y Bridge code (`LICENSE`). Bundled third-party components: miniz (MIT, with a documented local
hardening patch), libxml2 / libxml2-wasm (MIT), official EDItEUR ONIX XSDs (© EDItEUR, unmodified, under EDItEUR's
terms). Details in `THIRD_PARTY_NOTICES.md`.
