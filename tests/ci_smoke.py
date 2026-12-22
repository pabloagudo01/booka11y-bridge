#!/usr/bin/env python3
"""CI corpus smoke test for the BookA11y Bridge repository (native CLI with XSD).

Checks, against the vendored official XSDs:
  * all 15 matched pair cases: expected verdict, must/must-not issues, exit code, byte-identical repeat output
  * official EDItEUR ONIX samples: XSD valid + parsed
  * real publisher ONIX feeds: XSD valid + parsed
  * invalid/hostile ONIX files: rejected with the expected issue IDs and no entity/DTD expansion
  * real Project Gutenberg EPUBs: parsed and paired

CLI path: $BOOKA11Y_BIN, else build-cmake/booka11y, else dist/booka11y (relative to the repository root).
"""
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCHEMAS = os.path.join(ROOT, "schemas")
CORPUS = os.path.join(ROOT, "corpus")
CLI = os.environ.get("BOOKA11Y_BIN") or next(
    (p for p in (os.path.join(ROOT, "build-cmake/booka11y"), os.path.join(ROOT, "dist/booka11y")) if os.path.exists(p)),
    os.path.join(ROOT, "build-cmake/booka11y"),
)
CLEAN_EPUB = os.path.join(CORPUS, "epub/derived/clean.epub")


def audit(onix, epub, extra=None):
    cmd = [CLI, "audit", "--onix", onix, "--epub", epub, "--schemas", SCHEMAS] + (extra or [])
    r = subprocess.run(cmd, capture_output=True, timeout=120)
    if r.returncode not in (0, 1):
        raise RuntimeError(f"CLI rc={r.returncode} for {onix}: {r.stderr.decode()[:400]}")
    return r.stdout, r.returncode


def main():
    fails = []
    print(f"CLI: {CLI}")
    cases = json.load(open(os.path.join(CORPUS, "pairs/cases.json")))["cases"]
    for c in cases:
        onix, epub = os.path.join(CORPUS, c["onix"]), os.path.join(CORPUS, c["epub"])
        out1, rc1 = audit(onix, epub)
        out2, _ = audit(onix, epub)
        rep = json.loads(out1)
        ids = [i["id"] for i in rep["issues"]]
        want_rc = 1 if rep["summary"]["verdict"] == "BLOCK" else 0
        errs = []
        if rep["summary"]["verdict"] != c["expect_verdict"]:
            errs.append(f"verdict {rep['summary']['verdict']} != {c['expect_verdict']}")
        for m in c.get("must_issues", []):
            if m not in ids:
                errs.append(f"missing {m}")
        for m in c.get("must_not_issues", []):
            if m in ids:
                errs.append(f"unexpected {m}")
        if out1 != out2:
            errs.append("non-deterministic JSON")
        if rc1 != want_rc:
            errs.append(f"exit code {rc1} != {want_rc}")
        if errs:
            fails.append(f"pair {c['id']}: {'; '.join(errs)}")
    print(f"pairs: {len(cases) - sum(1 for f in fails if f.startswith('pair '))}/{len(cases)} pass")

    def section(subdir, check, label):
        files = sorted(os.listdir(os.path.join(CORPUS, subdir)))
        bad = []
        for f in files:
            p = os.path.join(CORPUS, subdir, f)
            rep = json.loads(audit(p, CLEAN_EPUB)[0])
            ok, why = check(rep, f)
            if not ok:
                bad.append(f"{subdir}/{f}: {why}")
        fails.extend(bad)
        print(f"{label}: {len(files) - len(bad)}/{len(files)} ok")
        return len(files) - len(bad), len(files)

    n, _ = section("onix/official",
                   lambda rep, f: (rep["onix"]["xsd"]["status"] == "valid" and rep["onix"]["parsed"] and rep["onix"]["product_count"] >= 1,
                                   f"xsd={rep['onix']['xsd']['status']} parsed={rep['onix']['parsed']}"),
                   "official ONIX XSD-valid")
    if n != 4:
        fails.append(f"expected 4 official ONIX samples, got {n}")

    n, _ = section("onix/real",
                   lambda rep, f: (rep["onix"]["xsd"]["status"] == "valid" and rep["onix"]["parsed"],
                                   f"xsd={rep['onix']['xsd']['status']} parsed={rep['onix']['parsed']}"),
                   "real ONIX XSD-valid")

    inv_expect = {
        "empty.xml": ["ONIX_XML_PARSE"], "invalid_isbn.xml": ["ONIX_ISBN_INVALID"], "not_onix.xml": ["ONIX_XML_PARSE"],
        "ns_tag_mismatch.xml": ["ONIX_XSD_INVALID"], "truncated.xml": ["ONIX_XML_PARSE"],
        "unknown_element.xml": ["ONIX_XSD_INVALID"],
        "wrong_release.xml": ["ONIX_VERSION_UNSUPPORTED", "ONIX_XSD_INVALID"], "xxe_attempt.xml": ["ONIX_XML_PARSE"],
    }
    bad = []
    for f in sorted(os.listdir(os.path.join(CORPUS, "onix/invalid"))):
        p = os.path.join(CORPUS, "onix/invalid", f)
        out, rc = audit(p, CLEAN_EPUB)
        rep = json.loads(out)
        ids = [i["id"] for i in rep["issues"]]
        exp = inv_expect[f]
        if not (rep["summary"]["verdict"] in ("BLOCK", "REVIEW") and all(e in ids for e in exp) and b"root:" not in out
                and b"/etc/passwd" not in out):
            bad.append(f"invalid/{f}: verdict={rep['summary']['verdict']} issues={ids}")
    fails.extend(bad)
    print(f"invalid ONIX rejected: {len(inv_expect) - len(bad)}/{len(inv_expect)}")

    bad = []
    files = sorted(os.listdir(os.path.join(CORPUS, "epub/real")))
    for f in files:
        out, rc = audit(os.path.join(CORPUS, "onix/derived/overclaim_degruyter_style.xml"), os.path.join(CORPUS, "epub/real", f))
        e = json.loads(out)["epub"]
        if not (e["zip_ok"] and e["parsed"] and e["package_version"].startswith("3")):
            bad.append(f"epub/real/{f}: zip_ok={e['zip_ok']} parsed={e['parsed']} version={e['package_version']}")
    fails.extend(bad)
    print(f"real EPUB parsed: {len(files) - len(bad)}/{len(files)}")

    if fails:
        print("\nFAILURES:")
        for f in fails:
            print(" -", f)
        return 1
    print("\nCI smoke PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
