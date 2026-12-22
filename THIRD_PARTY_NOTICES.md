# Third-party notices

BookA11y Bridge is MIT-licensed (see `LICENSE`). It bundles, links or embeds the following third-party components:

## 1. miniz 3.x (vendored in `engine/miniz.c`, `engine/miniz.h`)

Copyright 2013-2014 RAD Game Tools and Valve Software; Copyright 2010-2014 Rich Geldreich and Tenacious Software LLC.
MIT licence (full text in `engine/LICENSE`).

**Local patch (must be kept when updating miniz):** in `mz_zip_mem_read_func`, the `memcpy` is guarded by
`if (s)` so the source pointer is only formed when there are bytes to copy. Without this guard, an archive with a corrupt
central-directory offset could form an out-of-range pointer (`mem + 0` past a zero-sized buffer), which UBSan flags
as pointer-overflow. The patch was found by the ASan/UBSan fuzz driver and is documented in `../phase0/04_red_team.md`
and `../benchmarks/report.md`.

## 2. libxml2 (native CLI, dynamically linked; WASM via `libxml2-wasm`)

* **Native:** Homebrew libxml2 2.15.4 (`/opt/homebrew/opt/libxml2`), MIT licence. Not redistributed; linked at build
  time by `build.sh` / `CMakeLists.txt`.
* **Browser:** `libxml2-wasm@0.7.2` (npm, MIT licence), © the libxml2-wasm authors; bundles libxml2 compiled to
  WebAssembly. Its `lib/index.mjs` (with the embedded wasm) is bundled into `web/app.js` by esbuild.

## 3. Official EDItEUR ONIX 3.0.8 and 3.1.3 XSDs (vendored unmodified in `schemas/` and embedded in the web bundle)

All ONIX standards and documentation — including these schema files — are copyright materials of EDItEUR, made
available free of charge for general use under EDItEUR's licence agreement (see the copyright header inside each
`.xsd`, e.g. `schemas/onix30/ONIX_BookProduct_3.0_reference.xsd`). They are included **unmodified** (byte-identical to
the official Issue 75 release packages) for XML schema validation. BookA11y Bridge is not affiliated with or
endorsed by EDItEUR. “ONIX for Books” is a trademark of EDItEUR.

Sources: `downloads/onix30_xsd/ONIX_BookProduct_3.0_XSDs+codes_Issue_75` and
`downloads/onix31_xsd/ONIX_BookProduct_3.1_XSDs+codes_Issue_75`.

## 4. W3C / DAISY vocabulary and rules (not redistributed)

The rule matrix is based on the public W3C “EPUB Accessibility ↔ ONIX” crosswalk (`downloads/docs/`) and the
EPUB Accessibility 1.1 / schema.org accessibility metadata vocabulary. Metadata checks mirror the rules of
**DAISY Ace 1.4.6** (`@daisy/ace-core`, BSD-3-Clause) by re-implementation in C++; no Ace code is bundled.
“EPUB” and “EPUBCheck” are marks of the W3C; “DAISY” and “Ace” are marks of the DAISY Consortium. BookA11y Bridge
is not affiliated with or endorsed by W3C or the DAISY Consortium.

## 5. esbuild (build-time only)

`web_src/app.js` is bundled with esbuild (MIT licence) into `web/app.js`. esbuild itself is not redistributed.

## 6. Development/test-only tools (not part of the distributed product)

* **EPUBCheck 5.4.0** (W3C, BSD-3-Clause) — oracle used by `tests/run_oracles.py`; jar under `downloads/epubcheck/`.
* **DAISY Ace 1.4.6** (DAISY Consortium, BSD-3-Clause) — oracle used by `tests/run_oracles.py`; installed under
  `exploration/node/`.
* **Playwright** (Apache-2.0) — drives headless Chrome in `tools/check_web.py`.
* **Sample/corpus data:** ONIX feed samples were downloaded from public publisher/aggregator resources
  (De Gruyter via RUA, UTS ePress, RUA, …) and Project Gutenberg EPUBs (public domain); used only as test fixtures,
  not redistributed in the product. Derived fixtures are clearly marked in `corpus/README.md`.

## 7. What is NOT bundled

No analytics, no trackers, no fonts, no server-side code, no third-party scripts in the web page. The only
network-capable links in the UI point to the user's own GitHub Issues Pro-request URL (opened only on click) and
to documentation references in text.
