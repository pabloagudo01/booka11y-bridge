# CLI reference (`booka11y 1.0.0`)

```
booka11y audit --onix FILE [--onix FILE ...] --epub FILE [--epub FILE ...] [options]
booka11y rules
booka11y version
booka11y --help
```

All processing is local; the CLI never opens a network connection.

## Options

| Option | Meaning |
|---|---|
| `--onix FILE` | ONIX 3.0/3.1 XML message (repeatable). `.onix` or `.xml`. |
| `--epub FILE` | EPUB 3 file (repeatable). |
| `--format json\|csv\|sarif\|html` | Output format (default `json`). |
| `-o, --out FILE` | Write output to `FILE` instead of stdout. |
| `--pretty` | Pretty-print JSON (2-space indent). |
| `--no-xsd` | Skip ONIX XSD validation; the report contains `ONIX_XSD_NOT_RUN` (`info`). |
| `--xsd-json FILE` | Use a precomputed host XSD-result JSON instead of running libxml2 (the same bridge the browser uses). Mutually exclusive with schema discovery. |
| `--schemas DIR` | Directory containing `onix30/` and `onix31/` (each with the 4 official XSD files). |
| `-h, --help` | Usage. |

Schema discovery when `--schemas` and `--xsd-json` are omitted and `--no-xsd` is not set:
`$BOOKA11Y_SCHEMAS` → `<exe>/schemas` → `<exe>/../schemas` → `<exe>/../share/booka11y/schemas` → `./schemas` →
`./mvp_n_booka11y_bridge/schemas` → `../schemas`. If nothing is found, a warning is printed and XSD is reported as
`not_run` (never silently valid).

## Exit codes

| Code | Meaning |
|---|---|
| `0` | All audits are CLEAR or REVIEW (no BLOCK), or `rules` / `version` succeeded |
| `1` | At least one audit verdict is **BLOCK** (errors > 0) — the report is still printed in full |
| `2` | Usage error, bad format value, missing/unreadable input, or output file cannot be written |

## Output models

### Single pair — `booka11y-bridge/audit/1.0`

Top-level keys (deterministic order, **no timestamps**):

| Key | Contents |
|---|---|
| `schema` | `"booka11y-bridge/audit/1.0"` |
| `engine` | `{name, version, ruleset}` |
| `onix` | `parsed`, `release` (`3.0`/`3.1`), `format` (`reference`/`short`), `namespace`, `parse_error`, `xsd{status,schema,engine,namespace,errors[],error_count}`, `product_count`, `products[]` (`record_reference`, `title`, `product_form`, `format_version`, `isbns`, `isbns_raw`, `a11y_codes`, `feature_codes`, `hazards`, `conformance`, `wcag_versions`, `wcag_levels`, `exemptions`, `summary`, `certifier`, `credential`, `certifier_report`, `assessment_date`) |
| `epub` | `zip_ok`, `parsed`, `error`, `package_version`, `opf_path`, `unique_identifier`, `title`, `modified`, `identifiers`, `isbns`, `isbns_raw`, `languages`, `creators`, `a11y{accessMode,accessModeSufficient,accessibilityFeature,accessibilityHazard,accessibilitySummary,accessibilityAPI,accessibilityControl,conformsTo,exemptions,certifiedBy,certifierCredential,certifierReport}`, `structure{...}`, `observed{toc,toc_source,landmarks,page_list,page_list_links,pagebreaks,headings,heading_max_depth,xhtml_docs,xhtml_parsed,docs_with_lang,images_total,images_with_alt,images_missing_alt,images_decorative,mathml,svg,aria_attrs,elements_with_role,tables,tables_with_th,scripts,audio_elements,video_elements,smil_overlays,fixed_layout,viewport_blocks_zoom,all_spine_resolved,spine_missing}`, `warnings[]` |
| `match` | `status` (`matched` / `unmatched` / `ambiguous`), `method` (`isbn13` / `title`), `product_index`, `record_reference`, `onix_isbns`, `epub_isbns`, `note` |
| `matrix[20]` | Only populated when matched. Each row: `key`, `label`, `onix_codes[]`, `epub_values[]`, `onix_claims`, `epub_declares`, `observed` (`yes`/`no`/`na`/`unknown`), `status`, `severity`, `detail` |
| `conformance` | `status`, `severity`, `detail`, `onix{spec,wcag,level,claims,codes[]}`, `epub{spec,wcag,level,declares,declared[]}` |
| `hazards` | `status`, `severity`, `detail`, `onix_codes[]`, `onix_state`, `epub_values[]`, `epub_state`, `mismatches[]` |
| `issues[]` | `{id, severity, area, title, detail, suggestion, evidence[]}` |
| `repairs[]` | `{id, target, safety, title, rationale, snippet}` — `safety` ∈ `verified_observed` \| `align_to_other_file` \| `manual_review` |
| `summary` | `{errors, warnings, infos, passes, score, verdict, claims_checked, claims_supported, claims_unsupported, claims_unverifiable}` |
| `limits[]` | Declared scope/limits (also rendered in HTML/web) |

### Multiple files — `booka11y-bridge/portfolio/1.0`

With N ONIX files and M EPUB files the CLI runs N×M audits (one per pair, same schema `audit/1.0` inside) and
returns `{schema:"booka11y-bridge/portfolio/1.0", tool:{...}, audits:[...]}`; exit code 1 if any audit is BLOCK.

### CSV / SARIF / HTML

* **CSV** — one row per issue: `audit,onix_file,epub_file,verdict,score,errors,warnings,infos,issue_id,severity,area,title,detail,suggestion`
  (RFC 4180 quoting; UTF-8).
* **SARIF 2.1.0** — `$schema` + `version:"2.1.0"`, tool driver `BookA11y Bridge` with rule metadata, one `result`
  per issue (level `error` / `warning` / `note`, ruleId, message, locations/artifact URI).
* **HTML** — standalone, escaped, print-friendly report with score, issues, matrix and repairs; no external assets.

## `--xsd-json` host-bridge format

```json
{"items":[{"index":0,"status":"valid|invalid|skipped|not_run","schema":"ONIX 3.0 BookProduct XSD (reference tags)",
  "engine":"libxml2 2.15.4","namespace":"http://ns.editeur.org/onix/3.0/reference",
  "errors":[{"line":27,"code":"XSD_INVALID","message":"Element 'X': This element is not expected."}]}]}
```

`status`: `valid` → pass; `invalid` → `ONIX_XSD_INVALID` (error, details become evidence);
`skipped` → `ONIX_XSD_SKIPPED` (warning); `not_run` / missing item → `ONIX_XSD_NOT_RUN` (info);
unreadable JSON → `ONIX_XSD_NOT_RUN` info with the parse error. Max size 8 MB.

The host result is treated as untrusted input: any status other than the four listed is normalised to `not_run`, a
`valid` item that still carries validator diagnostics is reclassified as `invalid` (fail closed), and an
empty/unreadable result produces exactly one `ONIX_XSD_NOT_RUN` issue.

## Examples

```sh
# BLOCK demo (score 64, 3 errors, 4 warnings, 5 infos, 3 repairs)
dist/booka11y audit \
  --onix ../corpus/onix/derived/overclaim_degruyter_style.xml \
  --epub ../corpus/epub/real/1342.epub3.images.epub --schemas schemas

# CLEAR pair, HTML report
dist/booka11y audit --onix ../corpus/onix/derived/clean_ref_30.xml \
  --epub ../corpus/epub/derived/clean.epub --format html -o clean.html

# CI gate: fail the job on BLOCK
dist/booka11y audit --onix feed.xml --epub title.epub --schemas schemas --format sarif -o booka11y.sarif || exit 1
```

## GitHub Actions step

```yaml
- name: BookA11y Bridge cross-audit
  run: |
    ./dist/booka11y audit --onix feed.xml --epub title.epub --schemas schemas --format sarif -o booka11y.sarif
```

(The binary exits 1 on BLOCK; add `|| true` only if you upload the SARIF in a later `if: always()` step.)

## WASI CLI

`dist/booka11y.wasm` is the same CLI compiled for `wasm32-wasip1` without host XSD (XSD status `not_run`):
`wasmtime dist/booka11y.wasm audit --onix ... --epub ...` (or any WASI runtime). The browser uses the reactor ABI
in `dist/booka11y_reactor.wasm` instead.
