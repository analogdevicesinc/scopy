#!/usr/bin/env python3
"""
space2xml.py - Convert a .space file to a Scopy regmap XML template.

Usage:
    python3 tools/regmap-converters/space2xml.py in.space out.xml [--check]

--check  converts out.xml to .space and back, and checks the XML comes out the same
         (XML -> .space -> XML must be exact). Exit code 1 if it differs.

The conversion is lossy (UIDs, UI hints and functional groups are dropped), so
.space -> XML -> .space is not expected to match the original .space file.
"""

import argparse
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import regmap_formats as rf  # noqa: E402
import xmldiff  # noqa: E402


def convert(src: str, dst: str, stats=None):
    doc = rf.read_space(src, stats)
    data = rf.write_scopy_xml(doc)
    with open(dst, 'wb') as f:
        f.write(data)
    return doc


def main(argv=None):
    p = argparse.ArgumentParser(description='.space -> Scopy regmap XML')
    p.add_argument('input')
    p.add_argument('output')
    p.add_argument('--check', action='store_true', help='check that XML -> .space -> XML is exact')
    args = p.parse_args(argv)

    try:
        stats = rf.SpaceStats()
        convert(args.input, args.output, stats)
    except ValueError as e:
        print(f'error: {e}', file=sys.stderr)
        return 1
    print(f'{args.input}: {stats.maps} maps, {stats.registers} registers '
          f'({stats.array_registers} arrays expanded), {stats.bitfields} bitfields '
          f'({stats.split_slices} split slices, {stats.paged} paged), {stats.options} options'
          + (f', {stats.missing_refs} refs to unknown bitfields skipped' if stats.missing_refs else '')
          + f' -> {args.output}')
    if args.check:
        xml = open(args.output, 'rb').read()
        with tempfile.TemporaryDirectory() as tmp:
            space = os.path.join(tmp, 'check.space')
            with open(space, 'wb') as f:
                f.write(rf.scopy_to_space(rf.read_scopy_xml(args.output)))
            back = rf.write_scopy_xml(rf.read_space(space))
        print('round trip:', xmldiff.describe(xml, back, args.output, 'round trip'))
        return 0 if back == xml else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
