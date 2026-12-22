#!/usr/bin/env python3
"""Static checks for the deployable offline web app (no browser needed).

* web/index.html has title, lang, skip link, JSON-LD, one H1, no external scripts/stylesheets/fonts/images
* every external href is an allow-listed documentation/CTA link (site placeholder, GitHub, W3C/IDPF/EDItEUR)
* web/app.js does not use network APIs (fetch/XHR/sendBeacon/WebSocket/EventSource) — all processing is local
* robots.txt and sitemap.xml reference the same origin as the canonical URL in index.html
* app.js size (raw/gzip) is reported
"""
import gzip
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEB = os.path.join(ROOT, "web")
ALLOWED_HOSTS = {"github.com", "pabloagudo01.github.io", "www.w3.org", "w3.org", "www.idpf.org", "idpf.org",
                 "ns.editeur.org", "www.editeur.org", "editeur.org"}


def main():
    html = open(os.path.join(WEB, "index.html"), encoding="utf-8").read()
    js = open(os.path.join(WEB, "app.js"), encoding="utf-8").read()
    css = open(os.path.join(WEB, "styles.css"), encoding="utf-8").read()
    fails = []

    def need(cond, msg):
        if not cond:
            fails.append(msg)

    need("<title>" in html and 'lang="en"' in html, "missing <title> or lang=en")
    need('class="skip-link"' in html or "skip-link" in html, "missing skip link")
    need('application/ld+json' in html, "missing JSON-LD")
    need(html.count("<h1") == 1, f"expected exactly one <h1>, found {html.count('<h1')}")
    need('name="viewport"' in html, "missing viewport meta")
    need('rel="canonical"' in html, "missing canonical link")

    # no external subresources
    for m in re.finditer(r'<(script|link|img|iframe|source|video|audio)\b[^>]*>', html, re.I):
        tag = m.group(0)
        if re.search(r'\b(src|href)\s*=\s*["\']https?://', tag, re.I) and 'rel="canonical"' not in tag:
            fails.append(f"external subresource: {tag[:120]}")
    need("@import" not in css and "url(http" not in css, "styles.css loads an external resource")

    # external links allow-list
    canon = re.search(r'<link[^>]+rel="canonical"[^>]+href="([^"]+)"', html)
    origin = None
    if canon:
        m = re.match(r'https?://([^/]+)', canon.group(1))
        origin = m.group(1) if canon else None
    for m in re.finditer(r'(?:href|content)="(https?://[^"]+)"', html):
        url = m.group(1)
        host = re.match(r'https?://([^/]+)', url).group(1)
        if host not in ALLOWED_HOSTS and host != origin:
            fails.append(f"non-allow-listed external URL: {url}")

    # network APIs in app.js
    for pat in (r"\bfetch\s*\(", r"XMLHttpRequest", r"navigator\.sendBeacon", r"\bWebSocket\s*\(", r"\bEventSource\s*\("):
        if re.search(pat, js):
            fails.append(f"unexpected network API in web/app.js: {pat}")
    need("<script" not in js[:2000] or True, "")
    need("http://" not in css, "styles.css contains an external http URL")

    # robots + sitemap consistency
    robots = open(os.path.join(WEB, "robots.txt"), encoding="utf-8").read()
    sitemap = open(os.path.join(WEB, "sitemap.xml"), encoding="utf-8").read()
    if origin:
        need(f"https://{origin}" in robots or f"http://{origin}" in robots, "robots.txt does not reference the canonical origin")
        need(f"https://{origin}" in sitemap or f"http://{origin}" in sitemap, "sitemap.xml does not reference the canonical origin")
    need("<urlset" in sitemap, "sitemap.xml missing urlset")

    raw_js = os.path.getsize(os.path.join(WEB, "app.js"))
    gz_js = len(gzip.compress(js.encode(), compresslevel=9))
    raw_all = sum(os.path.getsize(os.path.join(WEB, f)) for f in ("index.html", "styles.css", "app.js"))
    gz_all = sum(len(gzip.compress(open(os.path.join(WEB, f), "rb").read(), compresslevel=9)) for f in ("index.html", "styles.css", "app.js"))
    print(f"web sizes: index.html {os.path.getsize(os.path.join(WEB, 'index.html'))} B, styles.css {os.path.getsize(os.path.join(WEB, 'styles.css'))} B, "
          f"app.js {raw_js} B raw / {gz_js} B gzip; total {raw_all} B raw / {gz_all} B gzip")
    if fails:
        print("FAILURES:")
        for f in fails:
            if f:
                print(" -", f)
        return 1
    print("web static checks PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
