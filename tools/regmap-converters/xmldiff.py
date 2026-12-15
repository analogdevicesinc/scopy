#!/usr/bin/env python3
"""
xmldiff.py - Report the first difference between two text files (line endings included).

Usage:
    python3 tools/regmap-converters/xmldiff.py a.xml b.xml

Exit code 0 when both files are byte-identical, 1 otherwise.
"""

import sys


def first_difference(a: bytes, b: bytes):
    """Return None if equal, else (line number, line in a, line in b), lines with their endings."""
    if a == b:
        return None
    la = a.splitlines(keepends=True)
    lb = b.splitlines(keepends=True)
    for i in range(max(len(la), len(lb))):
        x = la[i] if i < len(la) else b''
        y = lb[i] if i < len(lb) else b''
        if x != y:
            return i + 1, x, y
    return len(la) + 1, b'', b''


def describe(a: bytes, b: bytes, name_a='a', name_b='b') -> str:
    diff = first_difference(a, b)
    if diff is None:
        return 'identical'
    line, x, y = diff
    return (f'first difference at line {line}:\n'
            f'  {name_a}: {x!r}\n'
            f'  {name_b}: {y!r}')


def main(argv):
    if len(argv) != 3:
        print(__doc__.strip())
        return 2
    a = open(argv[1], 'rb').read()
    b = open(argv[2], 'rb').read()
    print(describe(a, b, argv[1], argv[2]))
    return 0 if a == b else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
