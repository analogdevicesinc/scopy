"""
regmap_formats.py - Shared mapping between .space files and Scopy regmap XML.

Used by space2xml.py and xml2space.py, so the mapping is written once. The C++
SpaceTemplateParser follows the same rules and is tested against this module.

Scopy XML model
    <root>
      <Register> Name, Address, Description, Exists, Width, Notes, BitFields </Register>
      <BitField> Name, Access, [DefaultValue], Description, Visibility, Width, Notes,
                 [Options], BitOffset, RegOffset, SliceWidth </BitField>
      <Option> Description, Value </Option>
    </root>

.space -> Scopy (lossy: UIDs, UI hints, functional groups are dropped)
    - register address = RegisterMap Address + Register Address
    - array registers (ArrayEnabled) are expanded: NAME[n] -> NAME0..NAMEk, address + k * stride
    - a BitFieldRef with SliceWidth < BitField Width is one slice of a split field: it becomes its
      own Scopy bitfield named name[hi:lo], Width = SliceWidth, default shifted and masked
    - Description falls back to SWDescription; placeholder texts ("Your module description, here.")
      are dropped
    - Notes = Documentation, plus "map: <name>" when the file has several RegisterMaps,
      plus "paged: <mask>" for bitfields with a PageMask
    - EnumElements -> Options (text = Name, plus ": Description" when it differs)

Scopy -> .space (exact: XML -> .space -> XML gives the same bytes)
    - one RegisterMap at base 'h0, one BitField + one BitFieldRef per Scopy bitfield
    - UIDs are SHA1 hashes of address, name and offset, so output is stable run to run
    - what .space has no slot for goes in <User> elements as JSON: on Properties the file
      layout (header comment, line endings, usual indentation), on Register and BitField only
      what differs from the usual (raw number text, missing DefaultValue, odd whitespace)
"""

import hashlib
import json
import re
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field
from typing import Dict, List, Optional

# ---------------------------------------------------------------------------
# Literals
# ---------------------------------------------------------------------------

_LITERAL_RE = re.compile(r"^\s*(\d*)\s*'\s*([sS]?)([hHdDbBoO]?)\s*([0-9a-fA-FxXzZ_?]+)\s*$")
_BASES = {'h': 16, 'd': 10, 'b': 2, 'o': 8}


def parse_verilog_literal(text: str) -> int:
    """Parse a Verilog style literal as used in .space files.

    Accepts 'h1F, 'd16, 'b0, 'o7, 8'h00, 1'b1, 'N (decimal), underscores, and plain decimal
    or 0x hex numbers. Raises ValueError on anything else.
    """
    if text is None:
        raise ValueError('empty literal')
    t = text.strip()
    m = _LITERAL_RE.match(t)
    if m:
        size, _signed, base, digits = m.groups()
        digits = digits.replace('_', '')
        radix = _BASES[base.lower()] if base else 10
        value = int(digits, radix)
        if size:
            value &= (1 << int(size)) - 1
        return value
    t = t.replace('_', '')
    if re.fullmatch(r'0[xX][0-9a-fA-F]+', t):
        return int(t, 16)
    if re.fullmatch(r'\d+', t):
        return int(t, 10)
    raise ValueError(f'not a literal: {text!r}')


def hex_literal(value: int) -> str:
    return f"'h{value:X}"


def dec_literal(value: int) -> str:
    return f"'d{value}"


def parse_int(text: str) -> int:
    """Parse a number as written in Scopy XML (decimal or 0x hex)."""
    t = (text or '').strip()
    if re.fullmatch(r'0[xX][0-9a-fA-F]+', t):
        return int(t, 16)
    return int(t, 10)


# ---------------------------------------------------------------------------
# Scopy model
# ---------------------------------------------------------------------------

REGISTER_TAGS = ['Name', 'Address', 'Description', 'Exists', 'Width', 'Notes', 'BitFields']
BITFIELD_TAGS = ['Name', 'Access', 'DefaultValue', 'Description', 'Visibility', 'Width', 'Notes',
                 'Options', 'BitOffset', 'RegOffset', 'SliceWidth']
BITFIELD_OPTIONAL = {'DefaultValue', 'Options'}
OPTION_TAGS = ['Description', 'Value']


@dataclass
class Option:
    description: str = ''
    value: str = '0'
    ws: Dict[str, str] = field(default_factory=dict)


@dataclass
class BitField:
    name: str = ''
    access: str = 'R/W'
    default: Optional[str] = '0'  # None: no <DefaultValue> element
    description: str = ''
    visibility: str = 'Public'
    width: str = '1'
    notes: str = ''
    options: List[Option] = field(default_factory=list)
    bit_offset: str = '0'
    reg_offset: str = '0'
    slice_width: str = '1'
    ws: Dict[str, str] = field(default_factory=dict)


@dataclass
class Register:
    name: str = ''
    address: str = '0x00'
    description: str = ''
    exists: str = 'True'
    width: str = '8'
    notes: str = ''
    bitfields: List[BitField] = field(default_factory=list)
    ws: Dict[str, str] = field(default_factory=dict)


# Whitespace slots. "pre.X" is the text before <X>, "end" the text before the closing tag.
REG_SLOTS = ['pre'] + [f'pre.{t}' for t in REGISTER_TAGS] + ['bfs.empty', 'bfs.end', 'end']
BF_SLOTS = ['pre'] + [f'pre.{t}' for t in BITFIELD_TAGS] + ['opts.end', 'end']
OPT_SLOTS = ['pre'] + [f'pre.{t}' for t in OPTION_TAGS] + ['end']

DEFAULT_LAYOUT = {
    'newline': '\r\n',
    'prolog': '',
    'tail': '\n',
    'root.end': '\n',
    'reg': {'pre': '\n\t', **{f'pre.{t}': '\n\t\t' for t in REGISTER_TAGS},
            'bfs.empty': '\n\t\t', 'bfs.end': '\n\t\t', 'end': '\n\t'},
    'bf': {'pre': '\n\t\t', **{f'pre.{t}': '\n\t\t\t' for t in BITFIELD_TAGS},
           'opts.end': '\n\t\t\t', 'end': '\n\t\t'},
    'opt': {'pre': '\n\t\t\t\t', **{f'pre.{t}': '\n\t\t\t\t\t' for t in OPTION_TAGS},
            'end': '\n\t\t\t\t'},
}


@dataclass
class ScopyDoc:
    root: str = 'regmap'
    registers: List[Register] = field(default_factory=list)
    layout: dict = field(default_factory=lambda: json.loads(json.dumps(DEFAULT_LAYOUT)))


def _children_ws(el):
    """Yield (child, text before it) and return the text before the closing tag."""
    kids = list(el)
    pres = [(el.text or '')] + [(k.tail or '') for k in kids[:-1]]
    end = (kids[-1].tail or '') if kids else None
    return list(zip(kids, pres)), end


def _check_order(kids, expected, optional, where):
    tags = [k.tag for k in kids]
    want = [t for t in expected if t in tags or t not in optional]
    if tags != want:
        raise ValueError(f'{where}: unexpected tags {tags}, expected {want}')


def read_scopy_xml(path: str) -> ScopyDoc:
    raw = open(path, 'rb').read()
    text = raw.decode('utf-8')
    crlf = text.count('\r\n')
    lf = text.count('\n') - crlf
    if crlf and lf:
        raise ValueError(f'{path}: mixed line endings')
    newline = '\r\n' if crlf else '\n'
    norm = text.replace('\r\n', '\n')

    root = ET.fromstring(norm)
    doc = ScopyDoc(root=root.tag)
    if root.attrib:
        raise ValueError(f'{path}: root attributes are not supported')
    start = norm.find('<' + root.tag)
    end_tag = '</' + root.tag + '>'
    end = norm.rfind(end_tag)
    doc.layout = {'newline': newline, 'prolog': norm[:start], 'tail': norm[end + len(end_tag):]}

    regs, root_end = _children_ws(root)
    if not regs:
        root_end = root.text or ''
    doc.layout['root.end'] = root_end
    for el, pre in regs:
        if el.tag != 'Register':
            raise ValueError(f'{path}: unexpected <{el.tag}> under the root')
        doc.registers.append(_read_register(el, pre, path))
    _factor_layout(doc)
    return doc


def _text(el):
    if len(el):
        raise ValueError(f'<{el.tag}> has children where text was expected')
    return el.text or ''


def _read_register(el, pre, path):
    kids, end = _children_ws(el)
    _check_order([k for k, _ in kids], REGISTER_TAGS, set(), f'{path}: register')
    r = Register()
    r.ws['pre'] = pre
    r.ws['end'] = end
    values = {}
    for k, p in kids:
        r.ws[f'pre.{k.tag}'] = p
        if k.tag == 'BitFields':
            bfs, bfs_end = _children_ws(k)
            if bfs:
                r.ws['bfs.end'] = bfs_end
            else:
                r.ws['bfs.empty'] = k.text or ''
            for b, bp in bfs:
                if b.tag != 'BitField':
                    raise ValueError(f'{path}: unexpected <{b.tag}> in BitFields')
                r.bitfields.append(_read_bitfield(b, bp, path))
        else:
            values[k.tag] = _text(k)
    r.name = values['Name']
    r.address = values['Address']
    r.description = values['Description']
    r.exists = values['Exists']
    r.width = values['Width']
    r.notes = values['Notes']
    return r


def _read_bitfield(el, pre, path):
    kids, end = _children_ws(el)
    _check_order([k for k, _ in kids], BITFIELD_TAGS, BITFIELD_OPTIONAL, f'{path}: bitfield')
    b = BitField(default=None)
    b.ws['pre'] = pre
    b.ws['end'] = end
    values = {}
    for k, p in kids:
        b.ws[f'pre.{k.tag}'] = p
        if k.tag == 'Options':
            opts, opts_end = _children_ws(k)
            if not opts:
                raise ValueError(f'{path}: empty <Options> is not supported')
            b.ws['opts.end'] = opts_end
            for o, op in opts:
                b.options.append(_read_option(o, op, path))
        else:
            values[k.tag] = _text(k)
    b.name = values['Name']
    b.access = values['Access']
    b.default = values.get('DefaultValue')
    b.description = values['Description']
    b.visibility = values['Visibility']
    b.width = values['Width']
    b.notes = values['Notes']
    b.bit_offset = values['BitOffset']
    b.reg_offset = values['RegOffset']
    b.slice_width = values['SliceWidth']
    return b


def _read_option(el, pre, path):
    kids, end = _children_ws(el)
    _check_order([k for k, _ in kids], OPTION_TAGS, set(), f'{path}: option')
    o = Option()
    o.ws['pre'] = pre
    o.ws['end'] = end
    for k, p in kids:
        o.ws[f'pre.{k.tag}'] = p
    o.description = _text(kids[0][0])
    o.value = _text(kids[1][0])
    return o


def _most_common(items, slots):
    out = {}
    for s in slots:
        counts = {}
        for ws in items:
            if s in ws:
                counts[ws[s]] = counts.get(ws[s], 0) + 1
        if counts:
            out[s] = max(counts.items(), key=lambda kv: kv[1])[0]
    return out


def _factor_layout(doc: ScopyDoc):
    """Move the usual whitespace of each slot to doc.layout; keep only exceptions per element."""
    regs = doc.registers
    bfs = [b for r in regs for b in r.bitfields]
    opts = [o for b in bfs for o in b.options]
    for key, items, slots in (('reg', regs, REG_SLOTS), ('bf', bfs, BF_SLOTS), ('opt', opts, OPT_SLOTS)):
        usual = dict(DEFAULT_LAYOUT[key])
        usual.update(_most_common([i.ws for i in items], slots))
        doc.layout[key] = usual
        for i in items:
            i.ws = {s: v for s, v in i.ws.items() if v != usual.get(s)}


def _esc(s: str) -> str:
    return s.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')


def write_scopy_xml(doc: ScopyDoc) -> bytes:
    lay = doc.layout
    out = [lay.get('prolog', ''), f'<{doc.root}>']

    def ws(item, key, slot):
        return item.ws.get(slot, lay[key][slot])

    def leaf(tag, value):
        out.append(f'<{tag}>{_esc(value)}</{tag}>')

    for r in doc.registers:
        out.append(ws(r, 'reg', 'pre'))
        out.append('<Register>')
        for tag, value in (('Name', r.name), ('Address', r.address), ('Description', r.description),
                           ('Exists', r.exists), ('Width', r.width), ('Notes', r.notes)):
            out.append(ws(r, 'reg', f'pre.{tag}'))
            leaf(tag, value)
        out.append(ws(r, 'reg', 'pre.BitFields'))
        out.append('<BitFields>')
        if not r.bitfields:
            out.append(ws(r, 'reg', 'bfs.empty'))
        for b in r.bitfields:
            out.append(ws(b, 'bf', 'pre'))
            out.append('<BitField>')
            for tag in BITFIELD_TAGS:
                if tag == 'DefaultValue' and b.default is None:
                    continue
                if tag == 'Options' and not b.options:
                    continue
                out.append(ws(b, 'bf', f'pre.{tag}'))
                if tag == 'Options':
                    out.append('<Options>')
                    for o in b.options:
                        out.append(ws(o, 'opt', 'pre'))
                        out.append('<Option>')
                        out.append(ws(o, 'opt', 'pre.Description'))
                        leaf('Description', o.description)
                        out.append(ws(o, 'opt', 'pre.Value'))
                        leaf('Value', o.value)
                        out.append(ws(o, 'opt', 'end'))
                        out.append('</Option>')
                    out.append(ws(b, 'bf', 'opts.end'))
                    out.append('</Options>')
                    continue
                value = {'Name': b.name, 'Access': b.access, 'DefaultValue': b.default,
                         'Description': b.description, 'Visibility': b.visibility, 'Width': b.width,
                         'Notes': b.notes, 'BitOffset': b.bit_offset, 'RegOffset': b.reg_offset,
                         'SliceWidth': b.slice_width}[tag]
                leaf(tag, value)
            out.append(ws(b, 'bf', 'end'))
            out.append('</BitField>')
        if r.bitfields:
            out.append(ws(r, 'reg', 'bfs.end'))
        out.append('</BitFields>')
        out.append(ws(r, 'reg', 'end'))
        out.append('</Register>')
    out.append(lay.get('root.end', '\n'))
    out.append(f'</{doc.root}>')
    out.append(lay.get('tail', '\n'))
    text = ''.join(out)
    return text.replace('\n', lay.get('newline', '\r\n')).encode('utf-8')


# ---------------------------------------------------------------------------
# .space reading (any .space file, including the ones xml2space writes)
# ---------------------------------------------------------------------------

PLACEHOLDERS = {
    'Your module description, here.',
    'Your module documentation, here.',
    'Your module engineering notes, here.',
}


def _t(el, tag, default=''):
    if el is None:
        return default
    c = el.find(tag)
    if c is None or c.text is None:
        return default
    return c.text


def _clean(text):
    text = (text or '').replace('\r\n', '\n').replace('\r', '\n')
    return '' if text.strip() in PLACEHOLDERS else text


def _user(el):
    u = el.find('User') if el is not None else None
    if u is None or not (u.text or '').strip():
        return {}
    try:
        data = json.loads(u.text)
    except ValueError:
        return {}
    return data if isinstance(data, dict) else {}


def _mask(width):
    return (1 << width) - 1 if width > 0 else 0


@dataclass
class SpaceStats:
    maps: int = 0
    registers: int = 0
    array_registers: int = 0
    bitfields: int = 0
    split_slices: int = 0
    paged: int = 0
    options: int = 0
    missing_refs: int = 0


def _xml_name(text, fallback='regmap'):
    name = re.sub(r'[^A-Za-z0-9_.-]', '_', (text or '').strip())
    if not name or not re.match(r'[A-Za-z_]', name):
        name = fallback if not name else '_' + name
    return name


def read_space(path: str, stats: Optional[SpaceStats] = None):
    """Read a .space file into a ScopyDoc. Raises ValueError if it isn't a SPACE file."""
    stats = stats if stats is not None else SpaceStats()
    raw = open(path, 'rb').read().decode('utf-8-sig')
    norm = raw.replace('\r\n', '\n')
    module = ET.fromstring(norm)
    if module.tag != 'Module' or module.get('DBSchema') != 'SPACE':
        raise ValueError(f'{path}: not a SPACE file')

    props = module.find('Properties')
    file_user = _user(props)
    doc = ScopyDoc()
    if 'layout' in file_user:
        lay = file_user['layout']
        for key in ('reg', 'bf', 'opt'):
            merged = dict(DEFAULT_LAYOUT[key])
            merged.update(lay.get(key, {}))
            lay[key] = merged
        lay['prolog'] = _prolog(norm)
        doc.layout = lay
    root_name = _t(props, 'HardwareName') or _t(props, 'Name')
    doc.root = file_user.get('root') or _xml_name(root_name, _xml_name(path.rsplit('/', 1)[-1].rsplit('.', 1)[0]))

    mm = module.find('MemoryMap')
    defs = {}
    for bf in mm.iter('BitField'):
        uid = _t(bf, 'UID')
        if uid:
            defs[uid] = bf

    maps = mm.findall('RegisterMaps/RegisterMap')
    stats.maps = len(maps)
    many_maps = len(maps) > 1
    regs = []
    max_addr = 0
    for rm in maps:
        base = parse_verilog_literal(_t(rm, 'Address', "'h0") or "'h0")
        map_name = _t(rm, 'Name')
        for reg in rm.findall('Registers/Register'):
            for r in _expand_register(reg, base, map_name, many_maps, defs, stats):
                regs.append(r)
                max_addr = max(max_addr, r[0])

    digits = file_user.get('address_digits') or max(2, len(f'{max_addr:X}'))
    for _addr, r, raw_addr in regs:
        if raw_addr is None:
            r.address = f'0x{_addr:0{digits}X}'
        doc.registers.append(r)
    if many_maps:
        doc.registers.sort(key=lambda r: parse_int(r.address))
    stats.registers = len(doc.registers)
    return doc


def _prolog(norm_text):
    """Text between the XML declaration and <Module>: the original XML header comment."""
    start = 0
    if norm_text.startswith('<?xml'):
        start = norm_text.find('?>') + 2
        if norm_text[start:start + 1] == '\n':
            start += 1
    return norm_text[start:norm_text.find('<Module')]


def _expand_register(reg, base, map_name, many_maps, defs, stats):
    user = _user(reg)
    name = _t(reg, 'Name')
    addr = base + parse_verilog_literal(_t(reg, 'Address', "'h0"))
    width = parse_verilog_literal(_t(reg, 'Width', "'d8"))
    desc = _clean(_t(reg, 'Description')) or _clean(_t(reg, 'SWDescription'))
    notes = _clean(_t(reg, 'Documentation'))
    if many_maps:
        notes = (notes + '\n' if notes else '') + f'map: {map_name}'

    bitfields = []
    for ref in reg.findall('BitFieldRefs/BitFieldRef'):
        bf = defs.get(_t(ref, 'BF-UID'))
        if bf is None:
            stats.missing_refs += 1
            continue
        bitfields.append(_map_bitfield(bf, ref, stats))

    if _t(reg, 'ArrayEnabled') == 'True':
        stats.array_registers += 1
        letter = _t(reg, 'ArrayLetter', 'n') or 'n'
        first = int(_t(reg, 'ArrayFrom', '0'))
        last = int(_t(reg, 'ArrayTo', '0'))
        by = int(_t(reg, 'ArrayBy', '1')) or 1
        stride = int(_t(reg, 'ArrayStride', '1'))
        out = []
        for k, i in enumerate(range(first, last + 1, by)):
            iname = name.replace(f'[{letter}]', str(i)) if f'[{letter}]' in name else f'{name}{i}'
            out.append(_make_register(iname, addr + k * stride, width, desc, notes,
                                      [_copy_bf(b) for b in bitfields], user))
        stats.bitfields += len(bitfields) * len(out)
        return out
    stats.bitfields += len(bitfields)
    return [_make_register(name, addr, width, desc, notes, bitfields, user)]


def _copy_bf(b):
    c = BitField(**{k: v for k, v in b.__dict__.items() if k not in ('options', 'ws')})
    c.options = [Option(o.description, o.value, dict(o.ws)) for o in b.options]
    c.ws = dict(b.ws)
    return c


def _make_register(name, addr, width, desc, notes, bitfields, user):
    r = Register(name=name, description=desc, width=str(width), notes=notes, bitfields=bitfields)
    raw_addr = user.get('Address')
    if raw_addr is not None:
        r.address = raw_addr
    r.exists = user.get('Exists', 'True')
    if 'Width' in user:
        r.width = user['Width']
    r.ws = user.get('ws', {})
    return addr, r, raw_addr


def _map_bitfield(bf, ref, stats):
    user = _user(bf)
    name = _t(bf, 'Name')
    width = parse_verilog_literal(_t(bf, 'Width', "'d1"))
    bit_offset = parse_verilog_literal(_t(ref, 'BitOffset', "'d0"))
    reg_offset = parse_verilog_literal(_t(ref, 'RegOffset', "'d0"))
    slice_width = parse_verilog_literal(_t(ref, 'SliceWidth', dec_literal(width)))
    default_text = _t(bf, 'DefaultValue', "'h0") or "'h0"
    try:
        default = parse_verilog_literal(default_text)
    except ValueError:
        default = 0

    b = BitField()
    b.access = user.get('Access', _t(bf, 'Access', 'R/W'))
    b.visibility = user.get('Visibility', _t(bf, 'Visibility', 'Public'))
    b.description = _clean(_t(bf, 'Description')) or _clean(_t(bf, 'SWDescription'))
    b.notes = _clean(_t(bf, 'Documentation'))
    page = (_t(bf, 'PageMask') or '').strip()
    if page:
        stats.paged += 1
        b.notes = (b.notes + '\n' if b.notes else '') + f'paged: {page}'
    b.bit_offset = str(bit_offset)
    b.reg_offset = str(reg_offset)

    if slice_width < width:
        stats.split_slices += 1
        hi = bit_offset + slice_width - 1
        b.name = f'{name}[{hi}:{bit_offset}]'
        b.width = str(slice_width)
        b.slice_width = str(slice_width)
        b.default = str((default >> bit_offset) & _mask(slice_width))
    else:
        b.name = name
        b.width = str(width)
        b.slice_width = str(slice_width)
        b.default = str(default)

    # Scopy-only details written by xml2space
    if 'DefaultValue' in user:
        b.default = user['DefaultValue']
    for key, attr in (('Width', 'width'), ('SliceWidth', 'slice_width'), ('BitOffset', 'bit_offset'),
                      ('RegOffset', 'reg_offset')):
        if key in user:
            setattr(b, attr, user[key])
    b.ws = user.get('ws', {})

    opt_user = user.get('options', {})
    opt_ws = user.get('options_ws', {})
    for j, ee in enumerate(bf.findall('EnumElements/EnumElement')):
        ename = _t(ee, 'Name')
        edesc = _t(ee, 'Description')
        text = ename if not edesc or edesc == ename else f'{ename}: {edesc}'
        try:
            value = str(parse_verilog_literal(_t(ee, 'Value', "'d0")))
        except ValueError:
            value = _t(ee, 'Value')
        o = Option(description=text, value=value)
        if str(j) in opt_user:
            o.value = opt_user[str(j)]
        o.ws = opt_ws.get(str(j), {})
        b.options.append(o)
        stats.options += 1
    return b


# ---------------------------------------------------------------------------
# .space writing (from Scopy XML)
# ---------------------------------------------------------------------------

ACCESS_TO_SPACE = {'R/W': 'R/W', 'R': 'R', 'W': 'W', 'RW': 'R/W', 'RO': 'R', 'WO': 'W', 'RW1C': 'R/W'}


def _uid(*parts):
    return hashlib.sha256('|'.join(str(p) for p in parts).encode('utf-8')).hexdigest()


class _Uids:
    def __init__(self):
        self.seen = set()

    def make(self, *parts):
        uid = _uid(*parts)
        n = 1
        while uid in self.seen:
            uid = _uid(*parts, n)
            n += 1
        self.seen.add(uid)
        return uid


def _sub(parent, tag, text=None):
    el = ET.SubElement(parent, tag)
    if text is not None:
        el.text = text
    return el


def _canonical_int(text):
    """Return the int if text is the plain form we would write back, else None."""
    try:
        v = parse_int(text)
    except ValueError:
        return None
    return v if str(v) == text else None


def _user_json(data):
    return json.dumps(data, sort_keys=True, ensure_ascii=False, separators=(',', ':'))


def scopy_to_space(doc: ScopyDoc) -> bytes:
    uids = _Uids()
    module = ET.Element('Module', {'FullPathNames': 'False', 'DBSchema': 'SPACE', 'DBVersion': '4.2'})
    props = _sub(module, 'Properties')
    _sub(props, 'HardwareName', doc.root)
    _sub(props, 'SoftwareName', doc.root)
    _sub(props, 'Description', '')
    _sub(props, 'Documentation', '')
    _sub(props, 'BitFieldScope', 'Global')

    digits = {}
    for r in doc.registers:
        m = re.fullmatch(r'0x([0-9A-F]+)', r.address)
        if m:
            digits[len(m.group(1))] = digits.get(len(m.group(1)), 0) + 1
    addr_digits = max(digits.items(), key=lambda kv: kv[1])[0] if digits else 2
    lay = {k: v for k, v in doc.layout.items() if k != 'prolog'}
    _sub(props, 'User', _user_json({'root': doc.root, 'layout': lay, 'address_digits': addr_digits}))
    _sub(module, 'PageMasks')

    mm = _sub(module, 'MemoryMap')
    bfs_el = _sub(mm, 'BitFields')
    _sub(bfs_el, 'UID', uids.make('bitfields', doc.root))
    maps_el = _sub(mm, 'RegisterMaps')
    _sub(maps_el, 'UID', uids.make('registermaps', doc.root))
    rm = _sub(maps_el, 'RegisterMap')
    _sub(rm, 'Name', doc.root)
    _sub(rm, 'UID', uids.make('registermap', doc.root))
    _sub(rm, 'Address', "'h0")
    regs_el = _sub(rm, 'Registers')

    for r in doc.registers:
        addr = parse_int(r.address)
        ruser = {}
        if r.address != f'0x{addr:0{addr_digits}X}':
            ruser['Address'] = r.address
        if r.exists != 'True':
            ruser['Exists'] = r.exists
        width = _canonical_int(r.width)
        if width is None:
            ruser['Width'] = r.width
            width = parse_int(r.width)
        if r.ws:
            ruser['ws'] = r.ws

        reg = _sub(regs_el, 'Register')
        _sub(reg, 'Name', r.name)
        _sub(reg, 'UID', uids.make('register', addr, r.name))
        _sub(reg, 'Address', hex_literal(addr))
        _sub(reg, 'Description', r.description)
        _sub(reg, 'Documentation', r.notes)
        _sub(reg, 'Visibility', 'Public')
        _sub(reg, 'Width', dec_literal(width))
        reset = 0
        refs = _sub(reg, 'BitFieldRefs')
        for b in r.bitfields:
            bf_uid, bf_el, reset_part = _write_bitfield(bfs_el, b, addr, uids)
            reset |= reset_part
            ref = _sub(refs, 'BitFieldRef')
            _sub(ref, 'BF-UID', bf_uid)
            ref.append(ET.Comment(f' Name: {b.name} '))
            bit_offset = _canonical_int(b.bit_offset)
            reg_offset = _canonical_int(b.reg_offset)
            _sub(ref, 'BitOffset', dec_literal(bit_offset if bit_offset is not None else 0))
            _sub(ref, 'RegOffset', dec_literal(reg_offset if reg_offset is not None else 0))
            _sub(ref, 'SliceWidth', dec_literal(_ref_slice_width(b)))
            _sub(ref, 'UID', uids.make('ref', addr, b.name, b.reg_offset))
        _sub(reg, 'ResetValue', hex_literal(reset & _mask(width)))
        if ruser:
            _sub(reg, 'User', _user_json(ruser))

    ET.indent(module, space='  ')
    body = ET.tostring(module, encoding='unicode')
    prolog = doc.layout.get('prolog', '')
    return ("<?xml version='1.0' encoding='UTF-8'?>\n" + prolog + body + '\n').encode('utf-8')


def _ref_slice_width(b: BitField) -> int:
    """SliceWidth for the BitFieldRef.

    A Scopy bitfield is always one whole slice, so the ref never makes the .space field look
    split (SliceWidth < Width). Scopy files where SliceWidth is smaller than Width (bad data)
    keep the raw value in <User> instead.
    """
    width = _canonical_int(b.width)
    width = width if width is not None else 1
    slice_width = _canonical_int(b.slice_width)
    return slice_width if slice_width is not None and slice_width >= width else width


def _write_bitfield(parent, b: BitField, addr, uids):
    user = {}
    bf = _sub(parent, 'BitField')
    _sub(bf, 'Name', b.name)
    uid = uids.make('bitfield', addr, b.name, b.reg_offset)
    _sub(bf, 'UID', uid)
    access = ACCESS_TO_SPACE.get(b.access)
    if access != b.access:
        user['Access'] = b.access
    _sub(bf, 'Access', access or 'R/W')

    if b.default is None:
        user['DefaultValue'] = None
        default = 0
    else:
        default = _canonical_int(b.default)
        if default is None:
            user['DefaultValue'] = b.default
            try:
                default = parse_int(b.default)
            except ValueError:
                default = 0
    _sub(bf, 'DefaultValue', hex_literal(default))
    _sub(bf, 'Description', b.description)
    _sub(bf, 'Documentation', b.notes)
    _sub(bf, 'Visibility', b.visibility)
    _sub(bf, 'PageMask')

    width = _canonical_int(b.width)
    if width is None:
        user['Width'] = b.width
    for key, text in (('BitOffset', b.bit_offset), ('RegOffset', b.reg_offset)):
        if _canonical_int(text) is None:
            user[key] = text
    if _canonical_int(b.slice_width) != _ref_slice_width(b):
        user['SliceWidth'] = b.slice_width
    _sub(bf, 'Width', dec_literal(width if width is not None else 1))

    if b.options:
        ees = _sub(bf, 'EnumElements')
        opt_user, opt_ws = {}, {}
        for j, o in enumerate(b.options):
            value = _canonical_int(o.value)
            if value is None:
                opt_user[str(j)] = o.value
            ee = _sub(ees, 'EnumElement')
            _sub(ee, 'Name', o.description)
            _sub(ee, 'UID', uids.make('enum', uid, j))
            _sub(ee, 'Description', o.description)
            _sub(ee, 'Value', dec_literal(value) if value is not None else o.value)
            _sub(ee, 'Visibility', 'Public')
            if o.ws:
                opt_ws[str(j)] = o.ws
        if opt_user:
            user['options'] = opt_user
        if opt_ws:
            user['options_ws'] = opt_ws
    if b.ws:
        user['ws'] = b.ws
    if user:
        _sub(bf, 'User', _user_json(user))

    reg_offset = _canonical_int(b.reg_offset) or 0
    fw = width if width is not None else 1
    return uid, bf, (default & _mask(fw)) << reg_offset
