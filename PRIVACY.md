# Privacy statement (short, auditable)

**BookA11y Bridge never receives your files, and has no infrastructure that could.**

* The web app is a static page (`index.html`, `styles.css`, `app.js`). Open it from the hosted site, from a
  downloaded folder, or from a `file://` URL — all processing happens in your browser tab via WebAssembly.
* There is **no backend, no upload endpoint, no database, no account system, no cookies, no analytics, no
  fingerprinting, no third-party scripts, no fonts or images loaded from other domains**.
* Your ONIX and EPUB files are read with the browser's `File` API and handled by the bundled engine
  (`booka11y_reactor.wasm`) and the bundled `libxml2-wasm` XSD validator. Nothing is stored beyond the lifetime of
  the tab; exports are generated locally with `Blob`/`URL.createObjectURL`.
* The native CLI (`booka11y`) performs no network I/O whatsoever. It reads the paths you pass and writes the report
  to stdout or the `-o` file you choose.
* **External links** (only fetched if you click them): the GitHub Issues “Pro access request” link, and
  documentation links in the text. The host of the static page (e.g. GitHub Pages / Cloudflare Pages) may keep
  ordinary web-server access logs like any static website; the app itself does not contact the host after loading
  its three files.
* **Proof you can reproduce:** open DevTools → Network, load the page and run an audit: you will see three
  `file://` (or same-origin) requests for `index.html`, `styles.css`, `app.js` and nothing else. Our test harness
  asserts exactly that: `../benchmarks/web_check.json` → `external_requests: []`, `console_errors: []`.

Legal surface: the hosted static page (when you deploy it) may be subject to standard access logs; the tool does
not create profiles, does not process data for advertising, and does not transfer personal data to third parties.
For an on-premise or air-gapped run, copy the `web/` folder to the machine and open `index.html` — or use the CLI.
