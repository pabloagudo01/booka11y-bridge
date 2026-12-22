# Launch and operations checklist

BookA11y Bridge 1.0.0 is published from this directory (`release_launch_v1/` is the repository root).

| Item | Value |
| --- | --- |
| Source repository | https://github.com/pabloagudo01/booka11y-bridge |
| Live web app (GitHub Pages) | https://pabloagudo01.github.io/booka11y-bridge/ |
| Release | https://github.com/pabloagudo01/booka11y-bridge/releases/tag/v1.0.0 |
| Pro / support CTA | https://github.com/pabloagudo01/booka11y-bridge/issues/new?labels=pro-access&title=Pro%20access%20request |
| Security reports | https://github.com/pabloagudo01/booka11y-bridge/security/advisories/new |

## How it is deployed

- **Web app:** `.github/workflows/ci.yml` runs static web checks; `.github/workflows/pages.yml` publishes `web/` to GitHub Pages using `actions/configure-pages` with `build_type: workflow`, `actions/upload-pages-artifact`, and `actions/deploy-pages`.
- **Release:** pushing a `v*` tag (or manual dispatch) runs `.github/workflows/release.yml`, which builds the native CLI on Linux x64, Windows x64 and macOS arm64, builds the WASI CLI and browser reactor, writes `SHA256SUMS`, and attaches the artifacts to the GitHub Release.
- **CI matrix:** Linux x64 (`ubuntu-24.04`), macOS arm64 (`macos-15`), Windows x64 (`msys2` MINGW64), WASM parity smoke and static web checks.

## Rebuild locally

```sh
cmake -S . -B build-cmake -DBOOKA11Y_BUILD_WASM=OFF
cmake --build build-cmake -j2
BOOKA11Y_BIN="$PWD/build-cmake/booka11y" sh tools/export_examples.sh
BOOKA11Y_LIBXML2_WASM=<path-to>/libxml2-wasm/lib/index.mjs \
BOOKA11Y_ESBUILD=<path-to>/esbuild \
python3 tools/build_web.py
python3 tests/ci_web_static.py
shasum -a 256 -c CHECKSUMS.sha256
```

## Honest limits (must stay visible)

BookA11y Bridge is a local EAA coherence preflight for ONIX 3.0/3.1 ↔ EPUB 3. It does **not** validate the OCF container (e.g. the `mimetype` entry) and does **not** replace EPUBCheck, DAISY Ace or issue legal certification. These limits are stated in the web app, the README, and the `limits` array of every exported report.

No private contact email is published. Pro/team/support requests go through the GitHub issue template `.github/ISSUE_TEMPLATE/pro-access.yml` (label `pro-access`).
