#!/usr/bin/env python3
"""Hardening + CLI-contract tests for BookA11y Bridge.

Builds hostile EPUB containers (decompression bombs, oversized entries, too many entries, path traversal)
in a temp dir and checks the engine rejects/contains them quickly and safely. Also checks the CLI contract
(exit codes, multi-pair portfolio JSON, CSV/SARIF/HTML exports, --pretty, -o, rules, version).
Writes benchmarks/hardening.json.
"""
import json, os, shutil, subprocess, sys, tempfile, time, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Track layout: <track>/mvp_n_booka11y_bridge + <track>/corpus. Release repo layout: product at the repo root.
PROJ = os.path.join(ROOT, "mvp_n_booka11y_bridge") if os.path.isdir(os.path.join(ROOT, "mvp_n_booka11y_bridge")) else ROOT
CLI = os.environ.get("BOOKA11Y_BIN") or next(
    (p for p in (os.path.join(PROJ, "dist/booka11y"), os.path.join(PROJ, "build-cmake/booka11y")) if os.path.exists(p)),
    os.path.join(PROJ, "dist/booka11y"))
SCHEMAS = os.path.join(PROJ, "schemas")
CORPUS = os.path.join(ROOT, "corpus")
OUT = os.path.join(ROOT, "benchmarks/hardening.json")
CLEAN_ONIX = os.path.join(CORPUS, "onix/derived/clean_ref_30.xml")


def run(args, timeout=60):
    t0 = time.time()
    r = subprocess.run([CLI] + args, capture_output=True, timeout=timeout)
    return r, (time.time() - t0) * 1000


def audit(epub_path):
    r, ms = run(["audit", "--onix", CLEAN_ONIX, "--epub", epub_path, "--schemas", SCHEMAS])
    return r, ms


CONTAINER = ('<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">'
             '<rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')


def opf(chapter="OEBPS/ch.xhtml"):
    return ('<?xml version="1.0" encoding="utf-8"?><package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="uid">'
            '<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="uid">urn:uuid:hardening</dc:identifier>'
            '<dc:title>Hardening</dc:title><dc:language>en</dc:language>'
            '<meta property="dcterms:modified">2026-01-01T00:00:00Z</meta></metadata>'
            '<manifest><item id="ch" href="ch.xhtml" media-type="application/xhtml+xml"/><item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/></manifest>'
            '<spine><itemref idref="ch"/></spine></package>')


def write_epub(path, entries, compress=zipfile.ZIP_DEFLATED):
    with zipfile.ZipFile(path, "w", compression=compress, allowZip64=True) as z:
        z.writestr(zipfile.ZipInfo("mimetype"), "application/epub+zip", compress_type=zipfile.ZIP_STORED)
        for name, data in entries:
            z.writestr(name, data, compress_type=compress)


def main():
    tmp = tempfile.mkdtemp(prefix="booka11y_hard_")
    results = {"fixtures": [], "cli": [], "pass": False}
    ok_all = True
    try:
        # 1. content-document decompression bomb: 40 MB of spaces in a content XHTML (deflates to ~40 KB)
        p1 = os.path.join(tmp, "content_bomb.epub")
        big = "<html xmlns='http://www.w3.org/1999/xhtml'><body><p>" + (" " * (40 * 1024 * 1024)) + "</p></body></html>"
        write_epub(p1, [("META-INF/container.xml", CONTAINER), ("OEBPS/content.opf", opf()),
                        ("OEBPS/ch.xhtml", big), ("OEBPS/nav.xhtml", "<html xmlns='http://www.w3.org/1999/xhtml'><body><nav/></body></html>")])
        # 2. OPF itself oversized (40 MB)
        p2 = os.path.join(tmp, "opf_bomb.epub")
        write_epub(p2, [("META-INF/container.xml", CONTAINER), ("OEBPS/content.opf", opf() + (" " * (40 * 1024 * 1024)))])
        # 3. high expansion ratio at modest absolute size (2 MB spaces, ratio >> 250)
        p3 = os.path.join(tmp, "ratio_bomb.epub")
        write_epub(p3, [("META-INF/container.xml", CONTAINER), ("OEBPS/content.opf", opf()),
                        ("OEBPS/ch.xhtml", "<html xmlns='http://www.w3.org/1999/xhtml'><body>" + (" " * (2 * 1024 * 1024)) + "</body></html>")])
        # 4. too many entries (> 4096)
        p4 = os.path.join(tmp, "too_many.epub")
        entries = [("META-INF/container.xml", CONTAINER), ("OEBPS/content.opf", opf())] + [("junk/f%05d.txt" % i, "x") for i in range(4200)]
        write_epub(p4, entries)
        # 5. path traversal / absolute entry names: engine must never write to disk
        p5 = os.path.join(tmp, "traversal.epub")
        evil_abs = "/tmp/booka11y_should_not_exist_abs.txt"
        evil_rel = os.path.join(tmp, "booka11y_should_not_exist_rel.txt")
        entries = [("META-INF/container.xml", CONTAINER), ("OEBPS/content.opf", opf()),
                   ("OEBPS/ch.xhtml", "<html xmlns='http://www.w3.org/1999/xhtml'><body><p>ok</p></body></html>"),
                   ("../../../../../../tmp/booka11y_should_not_exist_abs.txt", "pwned"),
                   ("../booka11y_should_not_exist_rel.txt", "pwned")]
        write_epub(p5, entries)
        # 6. truncated archive (first 60% of a valid EPUB)
        p6 = os.path.join(tmp, "truncated.epub")
        src = open(os.path.join(CORPUS, "epub/derived/clean.epub"), "rb").read()
        open(p6, "wb").write(src[: int(len(src) * 0.6)])
        # 7. empty file / random bytes
        p7 = os.path.join(tmp, "random.epub")
        open(p7, "wb").write(os.urandom(4096))

        exp = [
            (p1, "content_bomb", {"BLOCK", "REVIEW"}),
            (p2, "opf_bomb", {"BLOCK", "REVIEW"}),
            (p3, "ratio_bomb", {"BLOCK", "REVIEW"}),
            (p4, "too_many_entries", {"BLOCK", "REVIEW"}),
            (p5, "path_traversal", {"CLEAR", "REVIEW", "BLOCK"}),
            (p6, "truncated", {"BLOCK", "REVIEW"}),
            (p7, "random_bytes", {"BLOCK", "REVIEW"}),
        ]
        for path, name, allowed in exp:
            r, ms = audit(path)
            try:
                rep = json.loads(r.stdout)
            except Exception:
                rep = None
            verdict = rep["summary"]["verdict"] if rep else None
            issues = [i["id"] for i in rep["issues"]] if rep else []
            extra = ""
            if name in ("content_bomb", "ratio_bomb"):
                ok = verdict in allowed and ms < 8000 and any("EPUB_CONTENT_WARNING" in i or "EPUB" in i for i in issues)
                extra = ";".join(issues[:6])
            elif name in ("opf_bomb", "too_many_entries", "truncated", "random_bytes"):
                ok = verdict in allowed and ms < 8000 and rep is not None and rep["epub"]["parsed"] is False
                extra = (rep["epub"].get("error") or "")[:80] if rep else ""
            else:
                ok = verdict in allowed and ms < 8000 and not os.path.exists("/tmp/booka11y_should_not_exist_abs.txt") and not os.path.exists(evil_rel)
                extra = "no files written outside archive"
            ok_all &= ok
            results["fixtures"].append({"fixture": name, "ok": ok, "verdict": verdict, "ms": round(ms, 1), "issues": issues[:8], "note": extra})
        print("fixtures:", sum(1 for f in results["fixtures"] if f["ok"]), "/", len(results["fixtures"]))

        # ---------------- CLI contract
        def check(name, cond, note=""):
            nonlocal ok_all
            ok_all &= bool(cond)
            results["cli"].append({"name": name, "ok": bool(cond), "note": note})

        r, _ = run(["version"]); check("version", r.returncode == 0 and b"1.0.0" in r.stdout, r.stdout.decode().strip())
        r, _ = run(["rules"]); rules = json.loads(r.stdout) if r.returncode == 0 else {}
        check("rules_catalogue", r.returncode == 0 and len(rules.get("rules", [])) >= 25, f"{len(rules.get('rules', []))} rules")
        r, _ = run([]); check("no_args_exit_2", r.returncode == 2)
        r, _ = run(["audit", "--onix", "/nonexistent.xml", "--epub", os.path.join(CORPUS, "epub/derived/clean.epub")])
        check("missing_file_exit_2", r.returncode == 2)
        r, _ = run(["audit", "--onix", CLEAN_ONIX, "--epub", os.path.join(CORPUS, "epub/derived/clean.epub"), "--format", "xml"])
        check("bad_format_exit_2", r.returncode == 2)
        r, _ = run(["audit", "--onix", CLEAN_ONIX, "--epub", os.path.join(CORPUS, "epub/derived/clean.epub"), "--schemas", SCHEMAS])
        check("exit_0_on_clear", r.returncode == 0)
        r, _ = run(["audit", "--onix", os.path.join(CORPUS, "onix/derived/overclaim_degruyter_style.xml"),
                    "--epub", os.path.join(CORPUS, "epub/real/1342.epub3.images.epub"), "--schemas", SCHEMAS])
        check("exit_1_on_block", r.returncode == 1)
        # multi-pair portfolio 2 ONIX x 2 EPUB = 4 audits
        pairs = []
        for o in ("onix/derived/clean_ref_30.xml", "onix/derived/overclaim_degruyter_style.xml"):
            pairs += ["--onix", os.path.join(CORPUS, o)]
        for e in ("epub/derived/clean.epub", "epub/real/1342.epub3.images.epub"):
            pairs += ["--epub", os.path.join(CORPUS, e)]
        r, _ = run(["audit"] + pairs + ["--schemas", SCHEMAS])
        pf = json.loads(r.stdout) if r.stdout else {}
        check("portfolio_4_audits", r.returncode == 1 and pf.get("schema") == "booka11y-bridge/portfolio/1.0" and len(pf.get("audits", [])) == 4,
              f"{len(pf.get('audits', []))} audits")
        # pretty + -o
        out_file = os.path.join(tmp, "out.json")
        r, _ = run(["audit", "--onix", CLEAN_ONIX, "--epub", os.path.join(CORPUS, "epub/derived/clean.epub"), "--schemas", SCHEMAS, "--pretty", "-o", out_file])
        pretty = open(out_file, encoding="utf-8").read() if os.path.exists(out_file) else ""
        check("pretty_and_out_file", r.returncode == 0 and pretty.startswith("{\n  ") and json.loads(pretty)["summary"]["verdict"] == "CLEAR")
        # formats
        for fmt, marker in [("csv", "audit,onix_file,epub_file,verdict"), ("sarif", '"version":"2.1.0"'), ("html", "<!DOCTYPE html>")]:
            r, _ = run(["audit", "--onix", os.path.join(CORPUS, "onix/derived/overclaim_degruyter_style.xml"),
                        "--epub", os.path.join(CORPUS, "epub/real/1342.epub3.images.epub"), "--schemas", SCHEMAS, "--format", fmt])
            txt = r.stdout.decode("utf-8", "replace")
            check(f"format_{fmt}", r.returncode == 1 and marker in txt, f"{len(txt)} bytes")
        # no-xsd path is explicit (never silently XSD-valid)
        r, _ = run(["audit", "--onix", CLEAN_ONIX, "--epub", os.path.join(CORPUS, "epub/derived/clean.epub"), "--no-xsd"])
        rep = json.loads(r.stdout)
        check("no_xsd_reports_not_run", any(i["id"] == "ONIX_XSD_NOT_RUN" for i in rep["issues"]) and rep["summary"]["verdict"] == "CLEAR")
        # precomputed host XSD JSON (browser bridge) drives the same verdict
        xsdj = os.path.join(tmp, "xsd.json")
        json.dump({"items": [{"index": 0, "status": "invalid", "schema": "ONIX 3.0", "engine": "host-test", "namespace": "http://ns.editeur.org/onix/3.0/reference", "errors": [{"line": 5, "code": "XSD_INVALID", "message": "synthetic host error"}]}]}, open(xsdj, "w"))
        r, _ = run(["audit", "--onix", CLEAN_ONIX, "--epub", os.path.join(CORPUS, "epub/derived/clean.epub"), "--xsd-json", xsdj])
        rep = json.loads(r.stdout)
        check("xsd_json_bridge_invalid", r.returncode == 1 and any(i["id"] == "ONIX_XSD_INVALID" for i in rep["issues"]) and "synthetic host error" in r.stdout.decode())
        print("cli:", sum(1 for c in results["cli"] if c["ok"]), "/", len(results["cli"]))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    results["pass"] = ok_all
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8") as f:
        json.dump(results, f, indent=2)
    for x in results["fixtures"]:
        print(" ", "OK " if x["ok"] else "FAIL", x["fixture"], x["verdict"], str(x["ms"]) + "ms", x["note"])
    for c in results["cli"]:
        if not c["ok"]:
            print("  FAIL cli", c)
    print("OVERALL:", "PASS" if results["pass"] else "FAIL")
    return 0 if results["pass"] else 1


if __name__ == "__main__":
    sys.exit(main())
