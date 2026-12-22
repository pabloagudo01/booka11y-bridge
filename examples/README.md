# Examples

Regenerate everything with `sh tools/export_examples.sh` (from `mvp_n_booka11y_bridge/`). Inputs are in `inputs/`.

| File | What it is |
|---|---|
| `inputs/demo_onix_overclaim.xml` | Derived ONIX 3.0 fixture modelled on a real publisher's accessibility block, re-keyed to Gutenberg #1342's ISBN/title — **not a real ONIX record for that edition** |
| `inputs/1342.epub3.images.epub` | Real Project Gutenberg EPUB 3 of *Pride and Prejudice* (#1342), unmodified |
| `inputs/clean_ref_30.xml`, `inputs/clean.epub` | Clean matched pair (derived fixtures) |
| `demo_overclaim_1342.json` | Single-audit JSON (`booka11y-bridge/audit/1.0`): **BLOCK · 64** — 3 errors, 4 warnings, 5 infos, 11 passing rows, 3 repairs |
| `demo_overclaim_1342.csv` | One row per issue (CSV export) |
| `demo_overclaim_1342.sarif` | SARIF 2.1.0 export for code-scanning / CI |
| `demo_overclaim_1342.html` | Standalone printable HTML report (no external assets) |
| `clean_pair.{json,csv,sarif,html}` | CLEAR · 100 report for the clean pair (XSD valid, 20/20 rows pass) |
| `rules.json` | Full 53-rule catalogue (`booka11y rules`) |
| `version.txt` | `booka11y version` output |

The demo JSON is the exact report the offline web app produces for **Load demo pair** (the web app's XSD engine
string is `libxml2-wasm 0.7.2`; the CLI example says `libxml2 2.15.4`). Everything else — issues, matrix, score —
is identical because native and WASM share one engine (see `benchmarks/wasm_parity.json`).

What the demo finds (short version):

* **Errors (BLOCK):** ONIX claims List 196 `19` (print-equivalent page numbering) and `41` (page list navigation)
  while the EPUB has no page-list nav and no pagebreak markers; ONIX claims conformance (spec 1.1, WCAG 2.0, level A)
  while the EPUB has no `dcterms:conformsTo` statement at all.
* **Warnings:** ONIX conformance has no certifier (code 90); EPUB has no `dcterms:conformsTo`; ONIX claims TOC
  navigation that the content supports but the EPUB metadata doesn't declare; EPUB declares `readingOrder` that
  ONIX doesn't claim.
* **Infos:** missing assessment date (code 91); features observed in content but declared in neither file
  (structural navigation, ARIA, display transformability); 2 ONIX claims that cannot be verified from the package
  (alternative text `14`, index `12`).
* **Repairs (3):** add `readingOrder` (13) to ONIX (`verified_observed`), add `tableOfContents` to the EPUB OPF
  (`verified_observed`), and a commented manual checklist to remove/replace the unsupported ONIX claims
  (`manual_review`).
