# Launch copy (landing page, directories, SEO)

All copy below is ready to paste for `https://pabloagudo01.github.io/booka11y-bridge/` and `https://github.com/pabloagudo01/booka11y-bridge`.
The web app already contains the headline, meta description, OG tags, JSON-LD `WebApplication` + `FAQPage`, and
the FAQ shown publicly.

## One-liner (≤ 100 chars)

> Catch ONIX accessibility claims your EPUB doesn’t support — locally, in seconds, with zero uploads.

## Meta description (156 chars)

> Free browser tool that cross-audits ONIX 3.0/3.1 accessibility metadata against EPUB 3 metadata and content. No uploads, no accounts.

## Taglines

* Your ONIX says the book is accessible. Does the EPUB agree?
* Two files enter. One honest answer comes out.
* EAA preflight for ONIX ↔ EPUB, in one browser tab.
* Ace for the EPUB. XSD for the ONIX. The bridge for the claims between them.

## Short pitch (Product Hunt / directories, ~300 chars)

BookA11y Bridge is a free, 0-upload browser tool that cross-audits ONIX 3.0/3.1 accessibility metadata against the
EPUB itself — metadata rules mirroring DAISY Ace 1.4.6 plus observed content (alt text, lang, headings, nav
toc/landmarks/page-list, MathML, ARIA, media overlays). Official EDItEUR XSD validation runs in your tab via
WebAssembly. You get a 20-row claim matrix, BLOCK/REVIEW/CLEAR verdict, repair snippets and JSON/CSV/SARIF/HTML
exports. Not EPUBCheck, not Ace, not certification — the missing preflight between publisher metadata and the book.

## Long pitch (README / GitHub “About” / newsletter)

European Accessibility Act (from 28 June 2025) and ADA/Section 508 procurement make accessibility metadata
mandatory — but a book can pass ONIX XSD validation, pass EPUBCheck, and still tell retailers, libraries and
auditors something different from what the EPUB actually contains. BookA11y Bridge closes that gap. Drop an ONIX
message and an EPUB into the browser: the official EDItEUR XSD validates the ONIX locally, the EPUB is opened and
inspected (metadata + spine content), and every accessibility claim is compared with the EPUB's own declarations
and observable facts. The report lists unsupported, undeclared, partial and unverifiable claims, shows the 20-row
agreement matrix, and suggests review-ready repair snippets. Everything stays on your machine — no upload, no
account, no telemetry; works offline. A native CLI (`booka11y`) built from the same engine provides JSON, CSV,
SARIF and HTML reports for CI.

## Directory / community pitches

| Where | What to post | Notes |
|---|---|---|
| **Product Hunt** | Tagline: “Catch ONIX accessibility claims your EPUB doesn’t support — 0 uploads”. First comment: the 4-step “How it works” from the landing page + demo pair note (“demo ONIX is a derived fixture, not a live publisher record”). | Lead with the 10-second demo, not the tech stack. |
| **Awesome Accessibility** (GitHub PR) | One bullet under “Tools / Publishing”: `[BookA11y Bridge](https://pabloagudo01.github.io/booka11y-bridge) — free offline browser cross-audit of ONIX 3.0/3.1 accessibility metadata against EPUB 3 metadata and content (0 uploads, open source).` | Check the list’s contributing guidelines; one line, no marketing. |
| **DAISY / Ace community** (GitHub Discussions or mailing list) | “We built a local browser cross-audit that mirrors Ace 1.4.6 metadata rules and compares ONIX List 196/143 claims with Ace-observable EPUB content. It is not a replacement for Ace — it answers a different question. Oracle comparison vs Ace 1.4.6 and EPUBCheck 5.4.0 on 9 EPUBs is in `benchmarks/oracles.json`.” | Be explicit that Ace remains the reference; invite rule corrections. |
| **EPUBCheck community** | “BookA11y Bridge calls EPUBCheck a validity oracle, not an a11y oracle, and declares that it is not EPUBCheck. Derived fixtures are EPUBCheck 5.4.0-clean.” | Link the oracle table, not just the site. |
| **EDItEUR / ONIX forums, BISG, BookNet, publishing-tech Slack/LinkedIn** | “ONIX ↔ EPUB accessibility cross-audit: validates ONIX 3.0.8/3.1.3 BookProduct XSDs in-browser and checks List 196/143 claims against actual EPUB metadata and spine content. Feedback on the rule matrix welcome.” | Domain credibility: mention official XSDs and the W3C crosswalk basis. |
| **Hacker News (`Show HN`)** | “Show HN: Local ONIX ↔ EPUB accessibility cross-audit (C++17 → WASM, 0 uploads)” — first comment on architecture (one engine native/WASI/browser, libxml2-wasm, deterministic reports, 36k fuzz iterations + 104-run ASan/UBSan sweep). | HN prefers “what is it / why” over launch rhetoric. |
| **r/accessibility, r/selfpublish, r/publishing** | Tailor per subreddit: accessibility testers → rule matrix + limits; self-publishers → “does your retailer metadata match your EPUB?” | Disclose you are the author. |
| **AlternativeTo / Slant / SaaS directories** | List as free alternative/complement to “ONIX validators” and “EPUB accessibility checkers”; category: Accessibility / Publishing / Developer Tools. | Use the logo/favicon data-URI from `index.html` or the SVG below. |

## SEO keyword clusters (inbound only — no outreach)

The landing page targets these phrases through the H1/meta/FAQ/JSON-LD and body copy. Suggested separate pages or
section updates after launch (keep them inside the same static site):

1. **“epub accessibility metadata validator” / “check epub accessibility metadata”** — Ace rules mirrored, offline.
2. **“ONIX accessibility metadata” / “ONIX List 196” / “ONIX accessibility summary”** — code meanings, common mistakes
   (missing 90/91, type 12 vs 09 confusion, PDF/UA code on EPUB).
3. **“ONIX epub accessibility mismatch” / “ONIX says WCAG AA but EPUB”** — the core long-tail; the demo report is
   the proof.
4. **“EAA ebook compliance checklist” / “European Accessibility Act ebooks”** — preflight checklist page linking to
   the tool + honest “not legal advice” disclaimer.
5. **“EPUBCheck vs Ace vs ONIX”** — comparison table (already on the page) and “what each tool catches”.
6. **“ONIX 3.0 validator online free” / “ONIX 3.1 XSD validator browser”** — the browser XSD feature, with the
   difference that it validates offline and cross-audits.
7. **“EPUB accessibility preflight CI” / “booka11y CLI”** — Pro/CI intent keywords; link to CLI docs.

## Social / OG

* Title: `BookA11y Bridge — ONIX ↔ EPUB accessibility cross-audit`
* Description: `Catch ONIX accessibility claims that the EPUB does not support — locally, in seconds, with zero uploads.`
* Suggested post image: run the demo in Chrome at 1280×900 and use `benchmarks/web_result_demo.png` as a start
  (replace with a fresh capture of the deployed URL once live).

## Honest-claims guardrails (do not drop these)

Always say: **free, 0-upload, works offline, not EPUBCheck, not Ace, not a legal certification, ONIX 3.0/3.1
BookProduct only, observed spine content only, declaration-only claims reported unverifiable, demo ONIX is a
derived fixture.** Never say: “certifies accessibility”, “replaces Ace/EPUBCheck”, “WCAG compliant”, “checks everything”.
