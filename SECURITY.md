# Security policy and threat model

BookA11y Bridge processes **untrusted ONIX XML and EPUB ZIP archives locally** (native CLI, WASI and browser).
No data leaves the user's machine. The attack surface is therefore the parsers, the ZIP reader and the
browser/WASM boundary — not a server.

## Reporting a vulnerability

Open a private security advisory on the GitHub repository: `https://github.com/pabloagudo01/booka11y-bridge/security/advisories/new`
or a GitHub issue marked `security` if advisories are unavailable. Please include: input file (or minimised
reproducer), command / browser used, engine version (`booka11y version`), and observed vs expected behaviour.
Do not attach unpublished manuscripts or confidential ONIX files; a minimised synthetic reproducer is enough.

## Hardening measures in the current release (1.0.0)

| Area | Limit / control |
|---|---|
| XML parser | Own C++17 parser; no DTD/entity expansion performed; ONIX rejects **any** `<!DOCTYPE>`; EPUB XHTML skips `<!DOCTYPE html>` without fetching or expanding; external DTDs/entities are never fetched; strict UTF-8; NUL bytes rejected; max nesting 512; max input 64 MB |
| Native XSD | libxml2 with `XML_PARSE_NONET`; schema files resolved only from the local `schemas/` directory; no network loader |
| Browser XSD | `libxml2-wasm` with the four official schemas inlined; no fetch/XHR; compiled schemas cached per page |
| ZIP/EPUB | max 4,096 entries; per-entry and per-EPUB uncompressed size caps; 250× expansion-ratio guard for entries > 1 MB; entries are read into memory only — **nothing is extracted to disk** (path traversal names are inert); CRC checked by miniz |
| XSD host bridge | Bounded JSON parser; malformed or missing result is reported (`ONIX_XSD_NOT_RUN`), never treated as valid |
| Web page | Static HTML/CSS/JS; no backend, no cookies, no analytics, no third-party scripts; CSP-friendly (no `eval`); the only outbound links are the GitHub Issues Pro-request URL and documentation links, opened on user click |
| CLI | No sockets/network code in the engine; exit codes 0/1/2 documented; all failures fail closed |

## Verified by

* **Fuzzing:** 36,000 deterministic iterations (3 × 12,000; release + ASan/UBSan, two seeds) across ONIX mutation,
  EPUB mutation, both mutated, XML attack shapes, hostile `xsd_json` and mixed/truncation inputs — 0 failures,
  0 sanitizer reports (`../benchmarks/fuzz_*.json/.log`).
* **Sanitizers:** engine unit tests and the full native CLI (incl. libxml2 XSD path) under AddressSanitizer +
  UndefinedBehaviorSanitizer + LeakSanitizer — 0 reports (`../benchmarks/sanitizers.log` is empty;
  `../tests/sanitizers.sh`, `../tests/run_unit.sh`).
* **Hardening fixtures:** decompression bombs, ratio bomb, 4,200-entry ZIP, path traversal, truncation, random
  bytes — all rejected/contained in < 70 ms, nothing written outside the archive (`../tests/run_hardening.py`).
* **Browser checks:** headless Chrome over `file://`: 0 external requests, 0 console/page errors, XXE ONIX payload
  never reaches the page (`../tools/check_web.py`, `../benchmarks/web_check.json`).

## Known limitations (not vulnerabilities, but do not rely on the tool beyond them)

* Automated preflight only — not a certification, not EPUBCheck, not Ace, not a substitute for manual
  assistive-technology testing.
* XSD coverage is limited to ONIX 3.0.8 / 3.1.3 BookProduct messages (reference and short tags).
* Content observation covers spine XHTML only; JS-rendered/encrypted content, CSS-hidden text and alt-text quality
  are not judged; absence claims are downgraded to “not verified” when content cannot be parsed.
* Denial-of-service limits are tuned for single titles/feeds on a laptop; a hostile 64 MB ONIX file can take
  hundreds of milliseconds to parse. Run the CLI on untrusted bulk input in a sandboxed process with timeouts.
* We are not aware of any memory-safety bug in 1.0.0; this is not a guarantee. Please report anything suspicious.
