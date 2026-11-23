#!/usr/bin/env python3
"""Sweeps width and the grapheme properties over the whole codespace.

    python3 verify.py UCD_DIR KG_BINARY

Copies the package (without its tests) next to a throwaway `main` that prints
the run-length table of the compiled `width` and of the grapheme properties for
every scalar, builds and runs it natively, and diffs the output against what the
UCD files say. The expectations are derived here from the rules in width.kg's
doc comment, not from the generated tables. Exits non-zero if any scalar
disagrees. Surrogates are skipped because Char cannot hold them.
"""

import os
import shutil
import subprocess
import sys
import tempfile

import ucd

SURROGATES = range(0xD800, 0xE000)
CLASS_NAMES = [
    "Other", "CR", "LF", "Control", "Extend", "ZWJ", "Regional_Indicator",
    "Prepend", "SpacingMark", "L", "V", "T", "Pict", "LV", "LVT",
]
INCB_NAMES = ["None", "Consonant", "Linker", "Extend"]

PROGRAM = """\
fn main() -> Unit! {
    let mut w = -1
    let mut g = -1
    for p in 0..0x110000 {
        if p < 0xd800 || p > 0xdfff {
            let nw = width(Char.fromInt(p) || ' ')
            if nw != w {
                print "W ${p} ${nw}"
                w = nw
            }
            let pr = propOf(p)
            let ng = classCode(pr.class) * 4 + incbCode(pr.incb)
            if ng != g {
                print "G ${p} ${ng}"
                g = ng
            }
        }
    }
}

fn classCode(c: Class) -> Int {
    match c {
        Other -> 0
        Cr -> 1
        Lf -> 2
        Control -> 3
        Extend -> 4
        Zwj -> 5
        Ri -> 6
        Prepend -> 7
        SpacingMark -> 8
        HangL -> 9
        HangV -> 10
        HangT -> 11
        Pict -> 12
        HangLv -> 13
        HangLvt -> 14
    }
}

fn incbCode(i: Incb) -> Int {
    match i {
        NoIncb -> 0
        IncbConsonant -> 1
        IncbLinker -> 2
        IncbExtend -> 3
    }
}
"""


def parse(lines, tag):
    runs = []
    for line in lines:
        t, p, v = line.split()
        if t == tag:
            runs.append((int(p), int(v)))
    return runs


def expand(runs):
    out = [None] * ucd.CODESPACE
    for i, (start, v) in enumerate(runs):
        end = runs[i + 1][0] if i + 1 < len(runs) else ucd.CODESPACE
        for p in range(start, end):
            out[p] = v
    return out


def expected_width(d):
    eaw = ucd.east_asian_width(d)
    gc = ucd.general_category(d)
    gcb = ucd.grapheme_break(d)
    out = []
    for p in range(ucd.CODESPACE):
        if gc[p] in ("Cc", "Mn", "Me", "Cf", "Zl", "Zp") or gcb[p] in ("Control", "V", "T"):
            out.append(0)
        elif eaw[p] in ("W", "F"):
            out.append(2)
        else:
            out.append(1)
    return out


def expected_grapheme(d):
    gcb = ucd.grapheme_break(d)
    pict = ucd.extended_pictographic(d)
    incb = ucd.indic_conjunct_break(d)
    out = []
    for p in range(ucd.CODESPACE):
        name = "Pict" if pict[p] else gcb[p]
        out.append(CLASS_NAMES.index(name) * 4 + INCB_NAMES.index(incb[p]))
    return out


def report(label, got, want):
    bad = [p for p in range(ucd.CODESPACE) if p not in SURROGATES and got[p] != want[p]]
    total = ucd.CODESPACE - len(SURROGATES)
    print(f"{label}: {len(bad)} disagreements over {total} scalars")
    for p in bad[:20]:
        print(f"  U+{p:04X} got {got[p]} want {want[p]}")
    return len(bad)


def main():
    d, kg = sys.argv[1], os.path.abspath(sys.argv[2])
    pkg = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    with tempfile.TemporaryDirectory() as tmp:
        for name in os.listdir(pkg):
            if name.endswith(".kg") and not name.endswith("_test.kg"):
                shutil.copy(os.path.join(pkg, name), tmp)
        with open(os.path.join(tmp, "main.kg"), "w") as f:
            f.write(PROGRAM)
        build = subprocess.run([kg, "build", "."], cwd=tmp, capture_output=True, text=True)
        if build.returncode != 0:
            print(build.stdout, build.stderr)
            sys.exit(2)
        run = subprocess.run([os.path.join(tmp, "a.out")], capture_output=True, text=True)
    lines = run.stdout.splitlines()
    bad = report("width", expand(parse(lines, "W")), expected_width(d))
    bad += report("grapheme properties", expand(parse(lines, "G")), expected_grapheme(d))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
