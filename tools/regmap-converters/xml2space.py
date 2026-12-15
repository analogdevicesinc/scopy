#!/usr/bin/env python3
"""
xml2space.py - Convert a Scopy regmap XML template to a .space file.

Usage:
    python3 tools/regmap-converters/xml2space.py in.xml out.space [--check]

--check  converts out.space back to XML and compares it with in.xml byte by byte.
         Exit code 1 if they differ (the first difference is printed).
"""

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import regmap_formats as rf  # noqa: E402
import xmldiff  # noqa: E402


def convert(src: str, dst: str):
    doc = rf.read_scopy_xml(src)
    data = rf.scopy_to_space(doc)
    with open(dst, 'wb') as f:
        f.write(data)
    return doc


def main(argv=None):
    p = argparse.ArgumentParser(description='Scopy regmap XML -> .space')
    p.add_argument('input')
    p.add_argument('output')
    p.add_argument('--check', action='store_true', help='round trip back to XML and compare')
    args = p.parse_args(argv)

    doc = convert(args.input, args.output)
    print(f'{args.input}: {len(doc.registers)} registers, '
          f'{sum(len(r.bitfields) for r in doc.registers)} bitfields -> {args.output}')
    if args.check:
        back = rf.write_scopy_xml(rf.read_space(args.output))
        orig = open(args.input, 'rb').read()
        print('round trip:', xmldiff.describe(orig, back, args.input, 'round trip'))
        return 0 if back == orig else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
