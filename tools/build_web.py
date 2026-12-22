#!/usr/bin/env python3
"""Build the offline web app for BookA11y Bridge.

Outputs (all under mvp_n_booka11y_bridge/web/):
  index.html   from web_src/index.template.html with launch URLs substituted
  app.js       esbuild bundle (libxml2-wasm + WASI reactor + inlined assets), wrapped in an async IIFE
  styles.css
  robots.txt, sitemap.xml

Every asset is embedded (gzip + base64) so index.html works from file:// with zero network requests.
"""
import base64, gzip, json, os, re, shutil, subprocess, sys

# Release-repository layout: this file lives in <repo>/tools/, the product is the repo root.
PROJ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOT = PROJ
SRC = os.path.join(PROJ, "web_src")
WEB = os.path.join(PROJ, "web")
SCHEMAS = os.path.join(PROJ, "schemas")
DIST = os.path.join(PROJ, "dist") if os.path.isdir(os.path.join(PROJ, "dist")) else os.path.join(PROJ, "build-cmake", "wasm")
LIBXML = os.environ.get("BOOKA11Y_LIBXML2_WASM") or os.path.join(PROJ, "node_modules/libxml2-wasm/lib/index.mjs")
ESBUILD = os.environ.get("BOOKA11Y_ESBUILD") or os.path.join(PROJ, "node_modules/.bin/esbuild")
CORPUS = os.path.join(PROJ, "corpus")

# Published launch URLs (override with BOOKA11Y_* env vars if you fork the project).
SITE_URL = os.environ.get("BOOKA11Y_SITE_URL", "https://pabloagudo01.github.io/booka11y-bridge")
REPO_URL = os.environ.get("BOOKA11Y_REPO_URL", "https://github.com/pabloagudo01/booka11y-bridge")
PRO_URL = os.environ.get(
    "BOOKA11Y_PRO_URL",
    "https://github.com/pabloagudo01/booka11y-bridge/issues/new?labels=pro-access&title=Pro%20access%20request",
)
VERSION = "1.0.0"

SCHEMA_KEYS = {
    "onix30-ref": "onix30/ONIX_BookProduct_3.0_reference.xsd",
    "onix30-short": "onix30/ONIX_BookProduct_3.0_short.xsd",
    "onix31-ref": "onix31/ONIX_BookProduct_3.1_reference.xsd",
    "onix31-short": "onix31/ONIX_BookProduct_3.1_short.xsd",
}
XSD_LABELS = {
    "onix30-ref": "ONIX 3.0 BookProduct XSD (reference tags)",
    "onix30-short": "ONIX 3.0 BookProduct XSD (short tag)",
    "onix31-ref": "ONIX 3.1 BookProduct XSD (reference tags)",
    "onix31-short": "ONIX 3.1 BookProduct XSD (short tag)",
}


def strip_decl(s: str) -> str:
    s = re.sub(r"<\?xml[^>]*\?>", "", s, count=1)
    return s.strip()


def inline_schema(schema_dir: str, filename: str, seen=None) -> str:
    """Recursively inline xs:include elements (chameleon includes)."""
    seen = seen or set()
    path = os.path.join(schema_dir, filename)
    text = strip_decl(open(path, encoding="utf-8").read())

    def repl(m):
        inc = m.group(1)
        if inc in seen:
            return ""
        seen.add(inc)
        inner = inline_schema(schema_dir, inc, seen)
        # Remove the included schema's outer <xs:schema ...> wrapper (and any leading comments);
        # keep its children.
        inner = re.sub(r"^.*?<xs:schema\b[^>]*>", "", inner, count=1, flags=re.S)
        inner = re.sub(r"</xs:schema>\s*(?:<!--.*?-->\s*)*$", "", inner, count=1, flags=re.S)
        return inner

    text = re.sub(r'<xs:include\s+schemaLocation="([^"]+)"\s*/>', repl, text)
    return text


def b64gz(data: bytes, level=9) -> str:
    return base64.b64encode(gzip.compress(data, compresslevel=level, mtime=0)).decode("ascii")


def main():
    os.makedirs(WEB, exist_ok=True)
    schemas = {}
    for key, rel in SCHEMA_KEYS.items():
        d, f = os.path.split(rel)
        xml = inline_schema(os.path.join(SCHEMAS, d), f)
        gz = b64gz(xml.encode("utf-8"))
        schemas[key] = {"label": XSD_LABELS[key], "gz": gz, "bytes": len(xml), "gz_bytes": len(gz)}
        print(f"schema {key}: inlined {len(xml):,} chars, b64gz {len(gz):,}")

    engine_wasm = open(os.path.join(DIST, "booka11y_reactor.wasm"), "rb").read()
    engine_b64 = b64gz(engine_wasm)
    print(f"engine reactor: {len(engine_wasm):,} bytes -> b64gz {len(engine_b64):,}")

    # Demo pair: derivative ONIX fixture modelled on a real publisher record + real Gutenberg #1342 EPUB.
    demo_onix = open(os.path.join(CORPUS, "onix/derived/overclaim_degruyter_style.xml"), encoding="utf-8").read()
    demo_epub = open(os.path.join(CORPUS, "epub/real/1342.epub3.images.epub"), "rb").read()
    demo_epub_b64 = b64gz(demo_epub, 6)
    print(f"demo epub: {len(demo_epub):,} bytes -> b64gz {len(demo_epub_b64):,}")

    assets = {
        "version": VERSION,
        "siteUrl": SITE_URL,
        "repo": REPO_URL,
        "proUrl": PRO_URL,
        "xsdEngine": "libxml2-wasm 0.7.2",
        "engine": {"sha256_prefix": __import__("hashlib").sha256(engine_wasm).hexdigest()[:16], "bytes": len(engine_wasm)},
        "engineWasmGz": engine_b64,
        "schemas": schemas,
        "demo": {
            "onixName": "overclaim_degruyter_style.xml",
            "onixXml": demo_onix,
            "epubName": "1342.epub3.images.epub",
            "epubGz": demo_epub_b64,
            "note": "EPUB: real Project Gutenberg #1342. ONIX: derived fixture modelled on a real De Gruyter accessibility block, re-keyed to the Gutenberg ISBN. Not a live publisher record.",
        },
    }
    with open(os.path.join(SRC, "generated_assets.js"), "w", encoding="utf-8") as f:
        f.write("// GENERATED by tools/build_web.py — do not edit.\nexport const ASSETS = ")
        json.dump(assets, f, ensure_ascii=False, separators=(",", ":"))
        f.write(";\n")

    tmp_bundle = os.path.join(SRC, ".bundle.mjs")
    cmd = [
        ESBUILD, os.path.join(SRC, "app.js"),
        "--bundle", "--format=esm", "--target=es2022", "--minify",
        "--define:import.meta.url=\"file:///booka11y/app.js\"",
        f"--alias:libxml2-wasm={LIBXML}",
        f"--outfile={tmp_bundle}",
        "--log-level=warning",
    ]
    subprocess.run(cmd, check=True)
    bundle = open(tmp_bundle, encoding="utf-8").read()
    os.remove(tmp_bundle)
    # Sanity: no static import/export may survive (the wrapper is a classic script).
    if re.search(r"^\s*(import|export)\s", bundle, flags=re.M):
        raise SystemExit("bundle still contains static import/export; cannot wrap as classic script")
    wrapped = (
        "/* BookA11y Bridge web bundle — generated by tools/build_web.py. Contains libxml2-wasm (MIT) and the BookA11y engine (MIT). */\n"
        "(async function () {\n'use strict';\n"
        + bundle
        + "\n})().catch(function (e) { console.error('BookA11y Bridge failed to start:', e); var s = document.getElementById('run-status-text'); if (s) s.textContent = 'BookA11y Bridge failed to start: ' + (e && e.message ? e.message : e); });\n"
    )
    with open(os.path.join(WEB, "app.js"), "w", encoding="utf-8") as f:
        f.write(wrapped)

    # index.html with placeholders substituted
    tpl = open(os.path.join(SRC, "index.template.html"), encoding="utf-8").read()
    html = (tpl.replace("%%SITE_URL%%", SITE_URL + "/")
               .replace("%%REPO_URL%%", REPO_URL)
               .replace("%%PRO_URL%%", PRO_URL)
               .replace("%%VERSION%%", VERSION))
    with open(os.path.join(WEB, "index.html"), "w", encoding="utf-8") as f:
        f.write(html)
    shutil.copyfile(os.path.join(SRC, "styles.css"), os.path.join(WEB, "styles.css"))

    # SEO files
    with open(os.path.join(WEB, "robots.txt"), "w", encoding="utf-8") as f:
        f.write(f"User-agent: *\nAllow: /\nSitemap: {SITE_URL}/sitemap.xml\n")
    with open(os.path.join(WEB, "sitemap.xml"), "w", encoding="utf-8") as f:
        f.write(
            '<?xml version="1.0" encoding="UTF-8"?>\n'
            '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n'
            f"  <url><loc>{SITE_URL}/</loc><changefreq>monthly</changefreq><priority>1.0</priority></url>\n"
            "</urlset>\n"
        )

    report = {
        "version": VERSION,
        "site_url": SITE_URL,
        "repo_url": REPO_URL,
        "pro_url": PRO_URL,
        "assets": {
            "index.html": os.path.getsize(os.path.join(WEB, "index.html")),
            "app.js": os.path.getsize(os.path.join(WEB, "app.js")),
            "styles.css": os.path.getsize(os.path.join(WEB, "styles.css")),
            "app.js.gz": len(gzip.compress(open(os.path.join(WEB, "app.js"), "rb").read(), 9, mtime=0)),
            "index.html.gz": len(gzip.compress(open(os.path.join(WEB, "index.html"), "rb").read(), 9, mtime=0)),
            "styles.css.gz": len(gzip.compress(open(os.path.join(WEB, "styles.css"), "rb").read(), 9, mtime=0)),
        },
        "schemas": {k: {"label": v["label"], "inlined_bytes": v["bytes"], "embedded_b64gz_bytes": v["gz_bytes"]} for k, v in schemas.items()},
        "engine_reactor_bytes": len(engine_wasm),
        "engine_reactor_sha256_prefix": assets["engine"]["sha256_prefix"],
        "demo_epub_bytes": len(demo_epub),
    }
    report["assets"]["total_raw"] = sum(v for k, v in report["assets"].items() if not k.endswith(".gz"))
    report["assets"]["total_gz"] = sum(v for k, v in report["assets"].items() if k.endswith(".gz"))
    os.makedirs(os.path.join(ROOT, "benchmarks"), exist_ok=True)
    with open(os.path.join(ROOT, "benchmarks/web_build_sizes.json"), "w", encoding="utf-8") as f:
        json.dump(report, f, indent=2)
    print(json.dumps(report["assets"], indent=2))
    print("built", WEB)


if __name__ == "__main__":
    main()
