#!/usr/bin/env python3
"""Declares the weight arrays in generated rade_*_data.c files RADE_WEIGHT_ALIGN.

The weight exporter writes each array as

    static const float enc_v2_dense1_weights_float[5376] = {

which the compiler aligns to 16 bytes only. This rewrites those lines as

    RADE_WEIGHT_ALIGN static const float enc_v2_dense1_weights_float[5376] = {

(see src/rade_weight_align.h for why). Lines that already have it are left
alone, so it's safe to run more than once. Run it after regenerating a data
file:

    python3 script/align_weights.py src/rade_*_data.c

With --check, nothing is changed, and the exit status is 1 if any array is
missing it.
"""

import argparse
import re
import sys

# An array at file scope, as the exporter writes it.
DECLARATION = re.compile(r"^static const (\w+) (\w+)\[", re.MULTILINE)
PREFIX = "RADE_WEIGHT_ALIGN "


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("files", nargs="+", help="rade_*_data.c files")
    parser.add_argument("--check", action="store_true", help="only report arrays that aren't aligned")
    args = parser.parse_args()

    missing = 0
    for path in args.files:
        with open(path, encoding="utf-8") as f:
            text = f.read()
        found = DECLARATION.findall(text)
        if args.check:
            for _, name in found:
                print("%s: %s is not declared RADE_WEIGHT_ALIGN" % (path, name))
            missing += len(found)
            continue
        if found:
            with open(path, "w", encoding="utf-8") as f:
                f.write(DECLARATION.sub(lambda m: PREFIX + m.group(0), text))
        print("%s: %d array(s) aligned" % (path, len(found)))

    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
