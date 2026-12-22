# Rule catalogue (53 rules)

Generated from `booka11y rules` (ruleset `2026-12-22`, schema `booka11y-bridge/rules/1.0`). Every issue carries `id`, `severity` (`error` / `warning` / `info`), `area`, `title`, `detail` (with concrete evidence), `evidence[]` and `suggestion`.

Score: `max(0, 100 - 8*errors - 3*warnings)` · **BLOCK** if any error, **REVIEW** if any warning, else **CLEAR**. `info` findings never lower the score, but they are shown in the report and the HTML export.


## ONIX — ONIX 3.0/3.1 message, XSD result, List 196 / 143 semantics (16 rules)

| Rule ID | Severity | Title |
|---|---|---|
| `ONIX_XML_PARSE` | error | ONIX message is not well-formed XML |
| `ONIX_VERSION_UNSUPPORTED` | error | Unsupported ONIX release |
| `ONIX_NO_PRODUCTS` | error | ONIX message contains no Product |
| `ONIX_XSD_INVALID` | error | ONIX message fails XSD validation |
| `ONIX_XSD_SKIPPED` | warning | XSD validation skipped for unknown namespace |
| `ONIX_XSD_NOT_RUN` | info | XSD validation not run |
| `ONIX_NO_A11Y_CODE` | warning | ONIX product lacks List 196 accessibility metadata |
| `ONIX_UNKNOWN_A11Y_CODE` | error | Unknown List 196 code |
| `ONIX_INVALID_HAZARD_CODE` | error | Type 12 value is not an accessibility hazard code |
| `ONIX_CONFORMANCE_WITHOUT_CERTIFIER` | warning | Conformance claim has no certifier (code 90) |
| `ONIX_CONFORMANCE_WITHOUT_DATE` | info | Conformance claim has no assessment date (code 91) |
| `ONIX_EAA_EXCEPTION_CONFLICT` | warning | EAA exception combined with conformance claim |
| `ONIX_DUPLICATE_FEATURE` | info | Duplicate List 196 code |
| `ONIX_ISBN_INVALID` | warning | ISBN checksum/length failure |
| `ONIX_SUMMARY_EMPTY` | warning | List 196 code 00 without description |
| `ONIX_PDF_CONFORMANCE_ON_EPUB` | warning | PDF/UA code on an EPUB product |

## EPUB — EPUB 3 container, accessibility metadata (Ace 1.4.6 rules), observed content (16 rules)

| Rule ID | Severity | Title |
|---|---|---|
| `EPUB_PACKAGE_INVALID` | error | EPUB container could not be analysed |
| `EPUB_VERSION_UNSUPPORTED` | warning | EPUB package version is not 3.x |
| `META_REQUIRED_MISSING` | error | Required EPUB accessibility metadata missing |
| `META_RECOMMENDED_MISSING` | info | Recommended EPUB accessibility metadata missing |
| `META_INVALID_VALUE` | warning | Accessibility metadata value outside vocabulary |
| `META_HAZARD_TYPO` | warning | Misspelled accessibility hazard value |
| `META_DUPLICATE_CONFLICT` | warning | Conflicting 'none' and specific values |
| `META_DISCOURAGED` | info | Discouraged accessibilityAPI/Control properties |
| `META_CERTIFIER_INCOMPLETE` | info | CertifiedBy without credential or report |
| `META_CONFORMS_MISSING` | warning | No dcterms:conformsTo statement |
| `META_CONFORMS_UNRECOGNIZED` | warning | Unrecognised dcterms:conformsTo |
| `EPUB_CONTENT_WARNING` | warning | Some content documents could not be read |
| `EPUB_CONTENT_IMG_NO_ALT` | warning | Images without alt text in spine content |
| `EPUB_CONTENT_NAV_MISSING` | warning | EPUB 3 nav document missing |
| `EPUB_CONTENT_NAV_TOC_MISSING` | warning | Nav document has no toc |
| `EPUB_CONTENT_LANG_MISSING` | info | Not every content document declares a language |

## CROSS — ONIX ↔ EPUB claim matrix, conformance, hazards, summary (21 rules)

| Rule ID | Severity | Title |
|---|---|---|
| `CROSS_MATCH_AMBIGUOUS` | info | Several ONIX products share the EPUB ISBN |
| `CROSS_MATCHED_BY_TITLE` | info | Matched by title only |
| `CROSS_NO_ISBN_MATCH` | error | ONIX and EPUB do not describe the same product |
| `CROSS_CLAIM_UNSUPPORTED` | error | ONIX feature claim contradicted by EPUB content |
| `CROSS_CLAIM_PARTIAL` | warning | ONIX feature claim only partially supported |
| `CROSS_FEATURE_UNDECLARED_IN_EPUB` | warning | ONIX claim supported by content but missing from EPUB metadata |
| `CROSS_FEATURE_UNDECLARED` | warning | EPUB feature not reflected in ONIX |
| `CROSS_EPUB_CLAIM_UNSUPPORTED` | warning | EPUB metadata claims feature unsupported by content |
| `CROSS_FEATURE_UNDECLARED_BOTH` | info | Feature observed but declared in neither file |
| `CROSS_CLAIM_UNVERIFIED` | info | ONIX claims not verifiable from the package |
| `CROSS_CONFORMANCE_UNDECLARED` | info | No conformance profile declared |
| `CROSS_CONFORMANCE_OVERCLAIM` | error | ONIX conformance overstates EPUB declaration |
| `CROSS_CONFORMANCE_MISSING_ONIX` | warning | EPUB conformance missing from ONIX |
| `CROSS_CONFORMANCE_UNDERCLAIM` | warning | ONIX conformance understates EPUB declaration |
| `CROSS_INACCESSIBLE_CONFLICT` | warning | ONIX 'inaccessible' combined with EPUB conformance |
| `CROSS_HAZARD_MISSING_ONIX` | warning | No ONIX hazard metadata |
| `CROSS_HAZARD_MISSING_EPUB` | warning | ONIX hazards missing from EPUB |
| `CROSS_HAZARD_MISMATCH` | error | ONIX and EPUB hazards contradict |
| `CROSS_HAZARD_INCONSISTENT` | warning | ONIX and EPUB hazards differ in certainty |
| `CROSS_SUMMARY_MISSING_ONIX` | warning | EPUB accessibility summary missing from ONIX |
| `CROSS_SUMMARY_MISSING_EPUB` | warning | ONIX accessibility summary missing from EPUB |

## Rule design notes

### Mirrored from DAISY Ace 1.4.6 (`META_*`)
`META_REQUIRED_MISSING` covers the required EPUB accessibility metadata (accessMode, accessibilityFeature,
accessibilityHazard, accessibilitySummary, dcterms:conformsTo — the first four via the Ace metadata rule list,
`dcterms:conformsTo` via `META_CONFORMS_MISSING`). `META_RECOMMENDED_MISSING` covers optional but recommended
`a11y:certifiedBy` / `a11y:certifierCredential` / `a11y:certifierReport` (reported as `info`; Ace does not fail on
them). `META_INVALID_VALUE` mirrors Ace's vocabulary checks for `schema:accessibilityFeature`, `accessMode`,
`accessModeSufficient`, `accessibilityHazard` and `accessibilityAPI`/`accessibilityControl`; `META_HAZARD_TYPO`
additionally recognises Ace's own historical typo `unknownMotionSimultationHazard`, normalises it for the hazard
comparison and asks the author to fix it. `dcterms:conformsTo` accepts the current strings
(`EPUB Accessibility 1.1 - WCAG 2.x Level A/AA/AAA`, `EPUB Accessibility 1.0 - WCAG 2.0 Level A/AA/AAA`) and the
legacy `http://www.idpf.org/epub/a11y/accessibility-20170105.html#wcag-*` URLs.

### Observed-content verification
The engine observes, in spine XHTML only: `img`/SVG-image alt text and decorative marking, headings and their
depth, document `lang`/`xml:lang`, MathML elements, `aria-*` attributes and `role` attributes, nav `toc` /
`landmarks` / `page-list`, `epub:type="pagebreak"` markers, SMIL items and audio/video elements, fixed-layout
metadata and viewport `user-scalable=no` / `maximum-scale=1`. A claim is **contradicted** only when the content was
fully parsed and the observation is conclusive (`observed=no`); if any spine document failed to parse, dependent
checks downgrade to `CROSS_CLAIM_PARTIAL` / "not verified". Declaration-only properties (index, long description,
described math, contrast, high-contrast audio, audio description, TTS hinting, transcript) are never asserted from
content; claims on them are `CROSS_CLAIM_UNVERIFIED` (`info`).

### ONIX hazards (List 143 under ProductFormFeatureType 12)
Accepted: `00` (no known hazards), `13`/`15`/`17` (flashing/sound/motion warning), `14`/`16`/`18`
(no flashing/sound/motion hazard), `24`/`25`/`26` (risk unknown). `01` and other non-List-143 values are rejected
with `ONIX_INVALID_HAZARD_CODE`. The hazard comparison normalises `00` and EPUB `none` to
`absent,absent,absent`, and treats warning vs unknown vs absent per hazard type as mismatch/inconsistency.

### Repair snippets
Repairs are generated only from verified observed facts (`verified_observed`, e.g. add a feature the content
demonstrably supports), from an explicit statement in the other file (`align_to_other_file`), or as a commented
manual checklist (`manual_review`, e.g. remove an unsupported ONIX claim). Nothing is auto-applied; every snippet
is labelled and must be reviewed before publication.

