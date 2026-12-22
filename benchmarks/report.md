# BookA11y Bridge — Benchmark, Hardening & Oracle Report

Track N · `discovery_track_n` · generated 2026-12-22 · all commands single-threaded (`nice -n 15`, `OMP_NUM_THREADS=1`, `OPENBLAS_NUM_THREADS=1`).

This file is the evidence index. Every number below is reproducible from the scripts in `tests/` and `tools/`; raw
results live next to it in `benchmarks/*.json`.

## 1. Environment

| Component | Version / path |
|---|---|
| Host | macOS arm64 (Apple Silicon), 8 CPUs, single-thread policy |
| Native C/C++ | Homebrew LLVM clang 23.1.7 (C and C++ for ASan/UBSan), C++17 `-O2` |
| libxml2 (native XSD) | Homebrew libxml2 2.15.4 (reported by engine as `libxml2 2.15.4`) |
| WASI SDK | 35.0 (`--target=wasm32-wasip1`, `-O3`), upstream at `../discovery_track_k/downloads/wasi/wasi-sdk-35.0-arm64-macos` |
| Browser | Google Chrome 159 headless via Playwright (Python), `file://` URL |
| Oracles | EPUBCheck **5.4.0** (Java 22), DAISY Ace **1.4.6**, `xmllint` 2.10.4, `libxml2-wasm` 0.7.2 |
| Node | v25.4.0 (WASM reactor parity) |

## 2. Test matrix (all green)

| Suite | Script | Result | Raw |
|---|---|---|---|
| Unit tests (release) | `sh tests/run_unit.sh` | **715 / 715 passed** | stdout |
| Unit tests (ASan+UBSan, detect_leaks=1) | `sh tests/run_unit.sh` | **715 / 715 passed**, 0 sanitizer reports | stdout |
| Corpus, determinism, invalid rejection, xmllint oracle | `python3 tests/run_corpus.py` | **PASS** | `corpus_results.json` |
| Native ↔ WASM reactor parity | `node tests/wasm_parity.mjs` | **15 / 15 byte-identical** (same sha256 of full report) | `wasm_parity.json` |
| Hardening fixtures + CLI contract | `python3 tests/run_hardening.py` | **7 / 7 fixtures, 14 / 14 CLI checks** | `hardening.json` |
| Fuzz release, 12,000 iterations, seed 20261222 | `tests/bin/fuzz_driver` | **0 failures**, 0 crashes (8.65 GB input, 84.4 s, mean 6.99 ms, max 41.5 ms) | `fuzz_release.json/.log` |
| Fuzz ASan+UBSan, 12,000 iterations, seed 20261222 | `tests/bin/fuzz_driver_asan` | **0 failures**, 0 sanitizer reports, 0 leaks (310.8 s wall, mean 25.4 ms, max 117.9 ms) | `fuzz_asan.json/.log` |
| Fuzz release, 12,000 iterations, seed 424242 | `tests/bin/fuzz_driver` | **0 failures**, 0 crashes (8.78 GB input, 84.3 s, mean 6.99 ms, max 53.8 ms) | `fuzz_release_seed2.json/.log` |
| Full CLI under ASan+UBSan (incl. `xsd_native.cpp` / libxml2) | `sh tests/sanitizers.sh` | **104 runs, 0 sanitizer reports, 0 leaks** | `sanitizers.log` (empty), `sanitizers.log.sweep` |
| Third-party oracle comparison | `python3 tests/run_oracles.py` | **9 / 9 EPUBs PASS** (EPUBCheck + Ace) | `oracles.json`, `oracle_runs/` |
| Headless Chrome web app check | `python3 tools/check_web.py` | **PASS**: 0 external requests, 0 console/page errors, 10 runs OK, 2-pass browser export determinism (4/4 SHA-256 identical) | `web_check.json`, `web_home.png`, `web_result_demo.png` |
| Web build sizes | `python3 tools/build_web.py` | raw **3,616,880 B**, gzip **2,128,868 B** | `web_build_sizes.json` |
| Benchmarks | `python3 tests/run_benchmarks.py` | see §8 | `bench.json` |

### 2.1 Corpus details (`corpus_results.json`)

* 15 / 15 matched ONIX↔EPUB regression pairs produce the expected verdict, required and forbidden issue IDs,
  are byte-identical across two runs, and return the documented exit codes (0 CLEAR/REVIEW, 1 BLOCK).
* 4 / 4 official EDItEUR ONIX 3.0 samples validate as `valid` (engine) and are comparable with `xmllint`.
* **47 / 47 real ONIX files** (87 products, downloaded from public ONIX feeds) are XSD-valid according to the bundled
  official ONIX 3.0.8 BookProduct schema — this is the empirical proof that real-world ONIX validates against the
  full schema, not just hand-made fixtures.
* 8 / 8 invalid ONIX files are rejected with the expected issue IDs (`ONIX_XML_PARSE`, `ONIX_XSD_INVALID`,
  `ONIX_VERSION_UNSUPPORTED`, `ONIX_NO_PRODUCTS`, …).
* 11 / 11 real Gutenberg EPUB 3 files are parsed, their structure observed and paired (unmatched → `CROSS_NO_ISBN_MATCH`).
* **xmllint oracle: 69 / 69 comparable files agree** (72 files total; 3 non-comparable skips are ONIX inputs that are
  not well-formed XML, where `xmllint` only reports well-formedness and the engine also reports `invalid`/`skipped`).

## 3. Fuzzing

The fuzz driver (`tests/fuzz_driver.cpp`) is deterministic, in-process and uses an xorshift64* PRNG. For each
iteration it picks one of six categories and feeds the engine through the same `audit_to_json()` entry point the
CLI and WASM reactor use:

| Category | Iterations (seed 20261222) | What it mutates |
|---|---|---|
| `onix_mutation` | 1,715 | byte flips, deletions, insertions, truncations, tag duplication, attribute garbling of a real ONIX message |
| `epub_mutation` | 1,715 | ZIP central-directory / local-header / payload mutations of a real EPUB |
| `both_mutated` | 1,714 | ONIX and EPUB mutated together |
| `xml_attack_shapes` | 1,714 | DOCTYPE/ENTITY, million-laughs, deep nesting, NUL bytes, invalid UTF-8, huge attributes, PI/CDATA abuse |
| `xsd_json_mutation` | 1,714 | hostile `xsd_json` bridge payloads (the host→engine XSD contract) |
| `mixed_and_truncation` | 3,428 | cross-category combinations and truncations |

Totals: **36,000 iterations across three campaigns** (3 × 12,000), 26.1 GB of ONIX/EPUB input bytes processed, 0 failures.
Release seed 20261222: mean 6.99 ms/audit, max 41.5 ms, wall 84.4 s. Release seed 424242: mean 6.99 ms/audit, max
53.8 ms, wall 84.3 s. ASan+UBSan: mean 25.4 ms/audit, max 117.9 ms, wall 310.8 s, no AddressSanitizer/UBSan/LeakSanitizer
output.

### 3.1 Bugs found by sanitizers and hardened

1. **miniz UBSan pointer-overflow** (`mz_zip_mem_read_func`, vendored `engine/miniz.c`): corrupt central-directory
   offsets could form a `mem + 0` / out-of-range pointer; patched to only form the source pointer when `s != 0`.
   Documented in `THIRD_PARTY_NOTICES.md`; the real-file behaviour is unchanged (69/69 xmllint agreement, 15/15 parity).
2. **libxml2 schema-cache leak** (`engine/xsd_native.cpp`): cached `xmlSchemaPtr` objects (≈14.5 MB per process)
   were never freed at exit; LeakSanitizer flagged every CLI invocation. Fixed with an owning `SchemaCache`
   destructor; the 104-run ASan/UBSan CLI sweep is now completely clean (`sanitizers.log` is 0 bytes).
3. **DOCTYPE policy split**: ONIX now rejects *any* DOCTYPE (`allow_doctype=false`), while EPUB XHTML skips
   `<!DOCTYPE html>` without fetching or expanding entities. This keeps real Gutenberg content documents working
   and closes the XXE/DTD surface on the ONIX side.
4. **`ONIX_XSD_NOT_RUN` on empty XSD result**: when the host supplies no XSD item (e.g. `--no-xsd` or an empty
   bridge), the report now contains an explicit info issue instead of a silent absence.
5. **Hostile `xsd_json` status normalisation** (found in the final red-team pass): `parse_xsd_set` now maps any
   unknown status string to `not_run`, treats a `valid` status that carries validator diagnostics as `invalid`, and
   the audit emits a single `ONIX_XSD_NOT_RUN` for an unreadable/empty result (previously two). Covered by unit tests
   and the adversarial mutation suite in `verify.py`.
6. **Unresolved spine idref was silent** (`engine/epub.cpp`, found while building the adversarial mutation suite):
   a `<itemref>` pointing to an unknown manifest id incremented `spine_missing` but added no warning, so an EPUB with
   a broken spine could still score CLEAR while content checks were incomplete. It now records a warning with the
   dangling idref, which surfaces as `EPUB_CONTENT_WARNING` + `CROSS_CLAIM_PARTIAL` (REVIEW) and downgrades
   absence claims as designed.

## 4. Hardening fixtures (`run_hardening.py`)

All run against the release CLI with full XSD enabled, < 8 s budget each (actual ≈50–70 ms):

| Fixture | Attack | Observed |
|---|---|---|
| `content_bomb` | 40 MB of spaces in one XHTML inside a small ZIP | rejected as unreadable content, `EPUB_CONTENT_WARNING`, findings downgraded, ~69 ms |
| `opf_bomb` | 40 MB OPF | `entry exceeds size limit`, `epub.parsed=false`, BLOCK |
| `ratio_bomb` | 2 MB spaces, expansion ratio ≫ 250 | content refused, warnings, BLOCK |
| `too_many_entries` | 4,200 ZIP entries | `ZIP archive has too many entries` (limit 4,096), BLOCK |
| `path_traversal` | `../../../../tmp/...` and absolute entry names | never extracted to disk, no file written outside the archive |
| `truncated` | 60 % of a valid EPUB | central directory unreadable, BLOCK, no crash |
| `random_bytes` | 4 KB of random bytes | not a ZIP, BLOCK, no crash |

CLI contract checks (14/14): `version`, `rules` catalogue (≥25 rules), exit 2 on no args / missing file / bad format,
exit 0 on CLEAR, exit 1 on BLOCK, 2 ONIX × 2 EPUB portfolio = 4 audits, `--pretty -o FILE`, CSV/SARIF/HTML exports,
`--no-xsd` explicit `ONIX_XSD_NOT_RUN`, `--xsd-json` host bridge drives `ONIX_XSD_INVALID` with the host message.

## 5. Third-party oracles (`oracles.json`)

EPUBCheck 5.4.0 and DAISY Ace 1.4.6 were run on 6 derived fixtures and 3 real Gutenberg EPUBs.

| EPUB | Engine | EPUBCheck E/W | Ace failing metadata assertions | Engine `META_*` issues |
|---|---|---|---|---|
| `derived/clean` | CLEAR 100 | 0 / 0 | — | — |
| `derived/clean_wcag22` | REVIEW 97 | 0 / 0 | — | — (note: `CROSS_CONFORMANCE_UNDERCLAIM` is an ONIX-vs-EPUB cross-check, not a metadata error) |
| `derived/bad_meta` | REVIEW 91 | 0 / 0 | `metadata-accessibilityfeature-invalid` | `META_INVALID_VALUE`, `META_HAZARD_TYPO` |
| `derived/no_hazard` | BLOCK 89 | 0 / 0 | `metadata-accessibilityhazard` | `META_REQUIRED_MISSING` |
| `derived/img_no_alt` | REVIEW 94 | 0 / 0 | — | — (+ `EPUB_CONTENT_IMG_NO_ALT`) |
| `derived/drift` | BLOCK 77 | 0 / 0 | — | `META_CONFORMS_MISSING` (+ cross-check issues) |
| `real/1342` | BLOCK 77 | **2 / 0** | — | `META_CONFORMS_MISSING` |
| `real/pg_11` | BLOCK 89 | **1 / 0** | — | `META_CONFORMS_MISSING` |
| `real/pg_1260` | BLOCK 86 | **1 / 0** | — | `META_CONFORMS_MISSING` |

Findings:

* Every derived fixture is **EPUBCheck-clean (0 errors / 0 warnings)** after the derived-fixture hygiene fix
  (Gutenberg #1342's `aria-label` on `<nav>` triggers 2 EPUBCheck RSC-005 errors; the *real* Gutenberg file is kept
  unmodified, while derived fixtures drop those two attributes). The 3 real Gutenberg files keep their 1–2 genuine
  EPUBCheck errors, and the engine reports them as `BLOCK` for unrelated metadata reasons — the engine is not a
  replacement for EPUBCheck and says so in its `limits`.
* Ace's `a11y-metadata` and assertion outcomes agree with the engine's mirrored metadata rules on every fixture:
  missing `schema:accessibilityHazard` → Ace fail + `META_REQUIRED_MISSING`; invalid
  `schema:accessibilityFeature` → Ace fail + `META_INVALID_VALUE`; missing `dcterms:conformsTo` → Ace
  `a11y-metadata.missing` + `META_CONFORMS_MISSING`; missing `schema:accessibilitySummary` → both flag it.
  Ace additionally lists the optional `a11y:certifiedBy` / `a11y:certifierCredential` / `a11y:certifierReport`
  properties under `missing`; the engine treats them as recommended (`META_RECOMMENDED_MISSING`), matching Ace's
  own assertion outcomes (no failure).
* `unknownMotionSimultationHazard` (Ace's spelling) is accepted and normalised for the hazard comparison, and
  reported as `META_HAZARD_TYPO` so authors can fix the typo; Ace 1.4.6 does not flag it.

Timings: EPUBCheck 2.4–4.1 s, Ace 1.1–3.9 s per EPUB (JVM / Node startup dominates), vs engine 49–135 ms.

## 6. Native ↔ WASM parity

`tests/wasm_parity.mjs` runs the compiled `booka11y_reactor.wasm` in Node's WebAssembly engine (WASI shims only,
no filesystem or network) and the native CLI with the **same host XSD-result JSON** (the native CLI obtains it
from libxml2 once, then both sides receive the identical string via `--xsd-json FILE`, the documented host bridge).
All **15 / 15** corpus pairs produce byte-identical JSON reports (same SHA-256 prefix). The single engine code
path therefore behaves identically in the browser, WASI CLI and native CLI.

## 7. Web app (`web_check.json`)

* Chrome headless, `file://` load: **3 requests, all `file://`**, 0 external requests, 0 console errors, 0 page errors.
* Demo pair (real Gutenberg #1342 EPUB + derived over-claiming ONIX): **BLOCK 64** (3 errors, 4 warnings, 5 notes,
  11 passing rows, 3 repair snippets) rendered in **≈220 ms** end-to-end including `libxml2-wasm` XSD validation
  and the WASI reactor audit (page load + warm-up 1.4 s).
* Exports: JSON (`booka11y-bridge/audit/1.0`, XSD engine `libxml2-wasm 0.7.2`), CSV, SARIF, HTML — all downloaded
  and validated by the test. **Two-pass determinism:** the demo is run twice and all four exports are byte-identical
  (SHA-256 recorded per export in `web_check.json → determinism`). The browser JSON parses to the same object as the
  CLI `examples/demo_overclaim_1342.json` except for the declared XSD validator engine string
  (`libxml2-wasm 0.7.2` vs `libxml2 2.15.4`).
* Clean pairs across all four XSD variants (3.0 ref/short, 3.1 ref/short): CLEAR 100 + XSD `valid`.
* Official ONIX samples: `valid`, BLOCK 89 (no ISBN match).
* Invalid ONIX: `invalid (1 errors)`, BLOCK 92. XXE/DOCTYPE ONIX: XSD `skipped (1 errors)`, BLOCK, no `/etc/passwd`
  content anywhere in the output.
* Accessibility smoke: one `h1`, 0 unlabeled buttons, `lang=en`, skip link, all inputs labelled.
* Build sizes: `index.html` 27,634 B, `styles.css` 28,095 B, `app.js` 3,561,151 B (**gzip 2,114,483 B**); total raw
  **3,616,880 B**, total gzip **2,128,868 B**. The bundle contains the official ONIX 3.0.8 / 3.1.3 XSDs (four
  variants, inlined and gzip+base64 embedded), `libxml2-wasm` with its embedded wasm, and the 589,378 B engine reactor.

## 8. Performance (`bench.json`)

Native CLI, single thread, full libxml2 XSD validation, output to pipe (JSON unless noted):

| Case | ONIX / EPUB size | Median | RSS |
|---|---|---|---|
| clean pair (ONIX 3.0 reference) | 4.3 KB / 0.58 MB | **59.6 ms** | 26.7 MB |
| demo pair (derived over-claim ONIX + real Gutenberg #1342) | 3.5 KB / 0.58 MB | **60.2 ms** | 26.6 MB |
| short-tag ONIX 3.1 pair | 2.6 KB / 0.58 MB | **59.3 ms** | 26.9 MB |
| largest real ONIX in corpus (`utsepress_21.xml`) | 223 KB / 0.58 MB | **66.1 ms** | 28.2 MB |
| largest real EPUB in corpus (`pg_98.epub`) | 4.3 KB / 7.92 MB | **86.0 ms** | 56.0 MB |
| real pair (Gutenberg #1342 EPUB + demo ONIX, 5 reps) | 3.5 KB / 0.58 MB | **60.2 ms** | 26.7 MB |
| clean pair, `--no-xsd` | 4.3 KB / 0.58 MB | **20.9 ms** | 6.2 MB |
| 15-pair corpus sweep (15 invocations incl. process start) | — | **948 ms total, 63.2 ms/pair** | — |

Most of the ~60 ms is the one-time libxml2 schema compile inside each process (the native CLI caches schemas
per process; the browser compiles each XSD once per page load). Actual engine audit time is single-digit
milliseconds (release fuzzing mean 7.0 ms with schema cache warm).

## 9. Declared limits & threats to validity

* Automated preflight only — not EPUBCheck, not Ace, not a legal accessibility certification, not a substitute
  for assistive-technology testing. Stated in every report's `limits[]`, README and the web UI.
* XSD validation covers **ONIX 3.0.8 and 3.1.3 BookProduct** messages (reference and short tags), not
  ONIX-for-other-media or ONIX 2.1. The cross-audit works on the parsed ONIX regardless of XSD status.
* Real-ONIX corpus: 47 public files, 87 products; only a minority carry accessibility metadata, so real-world
  cross-audit effectiveness is demonstrated mainly by derived fixtures built from a real EPUB and the official
  W3C crosswalk. This is declared in `corpus/README.md` and docs.
* Content observation covers spine XHTML: `img`/`svg image` alt, headings, MathML, nav toc/landmarks/page-list,
  pagebreak markers, ARIA, SMIL, audio/video items, fixed-layout and viewport. Absence claims are downgraded to
  “not verified” when any content document fails to parse.
* Non-observable claims (contrast, TTS hinting, transcripts, audio description, extended descriptions) are
  compared as metadata declarations only and reported unverified.
* EPUBCheck/Ace/`libxml2-wasm` are different builds/versions of libxml2; XSD pass/fail results were cross-checked
  and agree on 69/69 comparable corpus files, but error message wording differs and is reported verbatim per engine.
