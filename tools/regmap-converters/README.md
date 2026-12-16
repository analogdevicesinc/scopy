# Register map converters

Convert between `.space` register map files and Scopy regmap XML templates, and from CSV register lists
to Scopy regmap XML. Python 3 standard library only.

| Script | Does |
|---|---|
| `space2xml.py in.space out.xml [--check]` | `.space` -> Scopy XML |
| `xml2space.py in.xml out.space [--check]` | Scopy XML -> `.space` |
| `xmldiff.py a b` | Prints the first difference between two files (line endings included) |
| `regmap_formats.py` | The shared mapping and the Verilog literal parser, used by both converters |
| `csvToXml.py` | CSV -> Scopy XML. Asks for the CSV in a file dialog (tkinter) and writes `<csv name>.xml` in the current folder, one bitfield per register. Columns used: 0 name, 2 address, 4 reg offset, 5 width, 8 read, 9 write, 12 default value |

`--check` runs the round trip: for `xml2space.py` it converts the result back and compares it with the
input; for `space2xml.py` it checks that the XML survives XML -> `.space` -> XML. Exit code 1 on a difference.

## What round-trips
- **XML -> .space -> XML is exact** (byte-identical), for every regmap XML in the repo. Things `.space` has
  no slot for are kept in `<User>` elements as JSON: the file layout (header comment, line endings, usual
  indentation) on `Properties`, and on `Register`/`BitField` only what differs from the usual (number text
  such as `0x0000`, a missing `DefaultValue`, `Exists`, odd whitespace, access names like `RW1C`).
- **.space -> XML is lossy by design**: UIDs, UI hints (`UI*`), functional groups, parameters and paging
  details are dropped, so `.space` -> XML -> `.space` doesn't give back the original `.space` file.

## .space -> Scopy mapping
| Scopy | From .space |
|---|---|
| Register Name / Address / Width | `Name` / RegisterMap `Address` + Register `Address` / `Width` |
| Register Description | `Description`, else `SWDescription` (placeholder texts such as "Your module description, here." are dropped) |
| Register Notes | `Documentation`, plus `map: <name>` when the file has several RegisterMaps |
| Bitfield Name | `Name`, plus `[hi:lo]` when the BitFieldRef is one slice of a split field |
| Bitfield Width / SliceWidth | `SliceWidth` for a slice, else the BitField `Width` |
| Bitfield DefaultValue | `DefaultValue`, shifted by `BitOffset` and masked to `SliceWidth` for a slice |
| Bitfield Description / Notes | `Description` (else `SWDescription`) / `Documentation`, plus `paged: <mask>` |
| Options | `EnumElements`: `Value` -> value, `Name` (plus `: Description` if different) -> text |

- A BitFieldRef is a slice of a split field when its `SliceWidth` is smaller than the BitField `Width`.
- Array registers (`ArrayEnabled`) are expanded: `NAME[n]` becomes `NAME0`, `NAME1`, ... at
  `Address + k * ArrayStride`.
- With several RegisterMaps, all registers end up in one device, sorted by address.
- Literals: `'h1F`, `'d16`, `'b0`, `'o7`, `8'h00`, `1'b1`, `'N` (decimal), with or without `_`.

## Examples
```sh
python3 tools/regmap-converters/xml2space.py packages/ad936x/resources/regmap-xml/ad9361-phy.xml /tmp/ad9361-phy.space --check
python3 tools/regmap-converters/space2xml.py /tmp/ad9361-phy.space /tmp/ad9361-phy.xml
python3 tools/regmap-converters/xmldiff.py packages/ad936x/resources/regmap-xml/ad9361-phy.xml /tmp/ad9361-phy.xml
```
