#!/usr/bin/env python3
"""Differential test runner for the C++23 Lua implementation.

Reads a corpus JSON file of the shape:
  {"topics": [{"topic": str, "tests": [{"name": str, "code": str, "expected": str}]}]}

For each test it:
  - writes the .lua program under tests/corpus/<topic>/<name>.lua
  - runs the local ./lua interpreter (stdin from /dev/null, with a timeout)
  - compares stdout to the golden `expected` (captured from reference Lua)
  - optionally re-validates `expected` against the reference interpreter

Prints a summary and the details of every mismatch, and writes failing cases
to tests/corpus/_failures/ for inspection.
"""
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MINE = os.path.join(ROOT, "lua")
REF = "/usr/bin/lua"
CORPUS_DIR = os.path.join(ROOT, "tests", "corpus")


def run(interp, path, timeout=10):
    try:
        p = subprocess.run(
            [interp, path],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            timeout=timeout,
        )
        return p.returncode, p.stdout.decode("utf-8", "replace"), p.stderr.decode(
            "utf-8", "replace"
        )
    except subprocess.TimeoutExpired:
        return -1, "", "<timeout>"


def main():
    if len(sys.argv) < 2:
        print("usage: run_corpus.py <corpus.json> [--revalidate]")
        sys.exit(2)
    corpus_path = sys.argv[1]
    revalidate = "--revalidate" in sys.argv

    with open(corpus_path) as f:
        data = json.load(f)

    os.makedirs(CORPUS_DIR, exist_ok=True)
    fail_dir = os.path.join(CORPUS_DIR, "_failures")
    os.makedirs(fail_dir, exist_ok=True)

    total = 0
    passed = 0
    mismatches = []
    ref_disagreements = []

    for topic in data.get("topics", []):
        tname = topic.get("topic", "misc")
        tdir = os.path.join(CORPUS_DIR, tname)
        os.makedirs(tdir, exist_ok=True)
        for test in topic.get("tests", []):
            total += 1
            name = test["name"]
            code = test["code"]
            expected = test["expected"]
            lpath = os.path.join(tdir, name + ".lua")
            with open(lpath, "w") as f:
                f.write(code)

            if revalidate:
                rc, rout, rerr = run(REF, lpath)
                if rc != 0 or rout != expected:
                    ref_disagreements.append((tname, name, expected, rout, rc, rerr))
                    # trust the live reference output going forward
                    expected = rout

            rc, out, err = run(MINE, lpath)
            if rc == 0 and out == expected:
                passed += 1
            else:
                mismatches.append(
                    {
                        "topic": tname,
                        "name": name,
                        "code": code,
                        "expected": expected,
                        "got": out,
                        "rc": rc,
                        "stderr": err.strip(),
                    }
                )
                with open(os.path.join(fail_dir, f"{tname}__{name}.lua"), "w") as f:
                    f.write(code)
                with open(os.path.join(fail_dir, f"{tname}__{name}.diff"), "w") as f:
                    f.write(f"--- expected\n{expected}\n--- got (rc={rc})\n{out}\n--- stderr\n{err}\n")

    print(f"\n=== RESULTS: {passed}/{total} passed, {len(mismatches)} mismatches ===\n")
    if ref_disagreements:
        print(f"!! {len(ref_disagreements)} tests where stored 'expected' disagreed "
              f"with live reference (corpus quality issues), used live ref instead\n")

    for m in mismatches:
        print(f"\n######## MISMATCH {m['topic']}/{m['name']} (rc={m['rc']}) ########")
        print("---- code ----")
        print(m["code"])
        print("---- expected ----")
        print(repr(m["expected"]))
        print("---- got ----")
        print(repr(m["got"]))
        if m["stderr"]:
            print("---- stderr ----")
            print(m["stderr"])

    print(f"\n=== {passed}/{total} passed, {len(mismatches)} mismatches ===")
    sys.exit(0 if not mismatches else 1)


if __name__ == "__main__":
    main()
