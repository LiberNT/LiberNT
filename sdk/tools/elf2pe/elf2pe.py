"""
PROJECT:     LiberNT SDK tools
LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
PURPOSE:     Assemble a linked ELF image into a PE32+ image
COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
"""

import argparse
from collections import namedtuple
import struct
import sys

SECTION_ALIGNMENT = 0x1000
FILE_ALIGNMENT = 0x200

ELF_MACHINES = {
    62: ('x86_64', 0x8664),
    183: ('aarch64', 0xAA64),
    243: ('riscv64', 0x5064),
    258: ('loongarch64', 0x6264),
}

REL_BASED_ABSOLUTE = 0
REL_BASED_HIGHLOW = 3
REL_BASED_DIR64 = 10

ABSOLUTE_RELOCATIONS = {
    'x86_64': {1: (REL_BASED_DIR64, 8), 10: (REL_BASED_HIGHLOW, 4), 11: (REL_BASED_HIGHLOW, 4),
               8: (REL_BASED_DIR64, 8)},
    'aarch64': {257: (REL_BASED_DIR64, 8), 258: (REL_BASED_HIGHLOW, 4), 1027: (REL_BASED_DIR64, 8)},
    'riscv64': {1: (REL_BASED_HIGHLOW, 4), 2: (REL_BASED_DIR64, 8), 3: (REL_BASED_DIR64, 8)},
    'loongarch64': {1: (REL_BASED_HIGHLOW, 4), 2: (REL_BASED_DIR64, 8), 3: (REL_BASED_DIR64, 8)},
}

RELATIVE_RELOCATIONS = {
    'x86_64': {8},
    'aarch64': {1027},
    'riscv64': {3},
    'loongarch64': {3},
}

SHT_PROGBITS = 1
SHT_SYMTAB = 2
SHT_STRTAB = 3
SHT_RELA = 4
SHT_NOBITS = 8
SHT_REL = 9
SHF_WRITE = 0x1
SHF_ALLOC = 0x2
SHF_EXECINSTR = 0x4
SHN_UNDEF = 0
SHN_ABS = 0xFFF1

ET_EXEC = 2
ET_DYN = 3

IMAGE_FILE_EXECUTABLE_IMAGE = 0x0002
IMAGE_FILE_LARGE_ADDRESS_AWARE = 0x0020
IMAGE_FILE_DLL = 0x2000

SCN_CNT_CODE = 0x00000020
SCN_CNT_INITIALIZED_DATA = 0x00000040
SCN_MEM_DISCARDABLE = 0x02000000
SCN_MEM_EXECUTE = 0x20000000
SCN_MEM_READ = 0x40000000
SCN_MEM_WRITE = 0x80000000

PE32_PLUS_MAGIC = 0x20B
OPTIONAL_HEADER_SIZE = 240
DATA_DIRECTORY_COUNT = 16
DIRECTORY_EXPORT = 0
DIRECTORY_IMPORT = 1
DIRECTORY_RESOURCE = 2
DIRECTORY_BASE_RELOCATION = 5
DIRECTORY_IAT = 12
DIRECTORY_DELAY_IMPORT = 13
SUBSYSTEM_EFI_APPLICATION = 10

# One import address table slot per imported function or data object, and the
# sections sdk/tools/def2elf leaves in the image for them: the slots themselves
# and the record that says which DLL each slot belongs to.
SLOT_SIZE = 8
IMPORT_SECTION_PREFIX = '.iat$'
IMPORT_METADATA_SECTION = '.libimports'
IMPORT_SYMBOL_PREFIX = '__imp_'

STB_LOCAL = 0
STT_OBJECT = 1
STT_FUNC = 2
IMAGE_BASE_SYMBOLS = {'__ImageBase', '__image_base__'}
R_LARCH_GOT_PC_HI20 = 75
R_LARCH_GOT_PC_LO12 = 76
EXPORT_DIRECTORY_SIZE = 40
# `.def` EXPORTS keywords that describe the export rather than name a symbol.
EXPORT_FLAGS = ('NONAME', 'DATA', 'CONSTANT', 'PRIVATE', 'SINGLE')
# Directives that may precede EXPORTS but say nothing about the export table.
IGNORED_DIRECTIVES = ('description', 'version', 'stacksize', 'heapsize',
                      'sections', 'segments', 'stub')


def align_up(value, alignment):
    return (value + alignment - 1) & ~(alignment - 1)


class Symbol:
    def __init__(self, name, value, section, kind, size, binding):
        self.name = name
        self.value = value
        self.section = section
        self.binding = binding
        self.kind = kind
        self.size = size


class ExportEntry:
    """One `EXPORTS` entry of a `.def` style description."""

    def __init__(self, name, target, ordinal, named):
        self.name = name
        self.target = target
        self.ordinal = ordinal
        self.named = named


class ExportSpec:
    """A parsed description: the module name, ordinal base and entries."""

    def __init__(self, library, base, entries):
        self.library = library
        self.base = base
        self.entries = entries


class ElfImage:
    def __init__(self, data):
        if data[:4] != b'\x7fELF' or data[4] != 2 or data[5] != 1:
            raise ValueError('not a little-endian ELF64 image')
        self.data = bytearray(data)
        (self.type, self.machine, _, self.entry, _, self.section_offset,
         _, _, _, _, self.section_entry_size,
         self.section_count, self.string_section) = struct.unpack_from(
            '<HHIQQQIHHHHHH', data, 16)
        if self.type not in (ET_EXEC, ET_DYN):
            raise ValueError('only a linked ELF image can be assembled')
        if self.machine not in ELF_MACHINES:
            raise ValueError(f'unsupported ELF machine {self.machine}')
        self.sections = [list(struct.unpack_from('<IIQQQQIIQQ', data,
                                                self.section_offset + index * self.section_entry_size))
                         for index in range(self.section_count)]
        self.symbols = self.read_symbols()

    def section_name(self, section):
        start = self.sections[self.string_section][4] + section[0]
        return self.data[start:self.data.index(b'\0', start)].decode()

    def named_sections(self):
        for section in self.sections:
            yield self.section_name(section), section

    def section_data(self, section):
        return self.data[section[4]:section[4] + section[5]]

    def read_symbols(self):
        symbols = []
        for _, section in self.named_sections():
            if section[1] != SHT_SYMTAB:
                continue
            strings = self.sections[section[6]][4]
            for index in range(section[5] // section[9]):
                entry = section[4] + index * section[9]
                name, info, _, index_section, value, size = struct.unpack_from(
                    '<IBBHQQ', self.data, entry)
                start = strings + name
                symbols.append(Symbol(self.data[start:self.data.index(b'\0', start)].decode(),
                                      value, index_section, info & 0xF, size, info >> 4))
        return symbols

    def file_offset(self, address):
        for _, section in self.named_sections():
            if section[2] & SHF_ALLOC and section[3] <= address < section[3] + section[5]:
                return section[4] + address - section[3]
        raise ValueError(f'address 0x{address:x} is not backed by a section')


class Region:
    def __init__(self, start, end):
        self.start = start
        self.end = end
        self.members = []
        self.raw = b''
        self.raw_end = start
        self.executable = False
        self.writable = False

    def contains(self, address):
        return self.start <= address < self.end


def collect_regions(elf):
    sections = []
    for name, section in elf.named_sections():
        if not section[2] & SHF_ALLOC or section[1] in (SHT_SYMTAB, SHT_STRTAB, SHT_RELA, SHT_REL):
            continue
        sections.append((section[3], section[3] + section[5], name, section))
    sections.sort(key=lambda item: item[0])

    regions = []
    for start, end, name, section in sections:
        if regions and (start & ~(SECTION_ALIGNMENT - 1)) <= \
                ((regions[-1].end - 1) & ~(SECTION_ALIGNMENT - 1)):
            region = regions[-1]
            region.end = max(region.end, end)
        else:
            region = Region(start, end)
            regions.append(region)
        region.members.append((start, end, name, section))
        if section[2] & SHF_EXECINSTR:
            region.executable = True
        if section[2] & SHF_WRITE:
            region.writable = True

    for region in regions:
        region.start &= ~(SECTION_ALIGNMENT - 1)
        buffer = bytearray(region.end - region.start)
        for start, end, _, section in region.members:
            if section[1] == SHT_NOBITS:
                continue
            blob = elf.section_data(section)
            buffer[start - region.start:start - region.start + len(blob)] = blob
            region.raw_end = max(region.raw_end, end)
        region.raw = bytes(buffer[:region.raw_end - region.start])
        region.name = region.members[0][2]
    return regions


def collect_relocations(elf):
    relocations = []
    for _, section in elf.named_sections():
        if section[1] not in (SHT_RELA, SHT_REL):
            continue
        if not elf.sections[section[7]][2] & SHF_ALLOC:
            continue
        rela = section[1] == SHT_RELA
        entry_size = section[9] or (24 if rela else 16)
        for index in range(section[5] // entry_size):
            offset = section[4] + index * entry_size
            if rela:
                address, info, addend = struct.unpack_from('<QQq', elf.data, offset)
            else:
                address, info = struct.unpack_from('<QQ', elf.data, offset)
                addend = None
            relocations.append((address, info & 0xFFFFFFFF, info >> 32, addend))
    return relocations


Import = namedtuple('Import', 'name ordinal')


def collect_imports(elf):
    """Group the image's imported symbols by DLL, in description order.

    sdk/tools/def2elf records one DLL per object in a non-allocatable
    .libimports section: the library name, one symbol name per import address
    table slot, then an empty name. The linker concatenates the records of
    every object it kept, so several archives name their own DLL here.
    """
    blob = b''.join(elf.section_data(section) for name, section in elf.named_sections()
                    if name == IMPORT_METADATA_SECTION)
    if not blob:
        return []

    fields = blob.split(b'\0')
    if fields[-1] == b'':
        fields.pop()
    libraries = []
    library_index = {}
    index = 0
    while index < len(fields):
        library = fields[index].decode()
        index += 1
        if library in library_index:
            names = libraries[library_index[library]][1]
        else:
            library_index[library] = len(libraries)
            names = []
            libraries.append((library, names))
        while index < len(fields) and fields[index]:
            name = fields[index].decode()
            ordinal = None
            prefix, sep, symbol = name.partition(':')
            if sep and prefix.startswith('#') and prefix[1:].isdigit():
                ordinal, name = int(prefix[1:]), symbol
                if not name or ordinal > 0xffff:
                    raise ValueError(f'{library}: invalid ordinal import')
            names.append(Import(name, ordinal))
            index += 1
        index += 1
    return [entry for entry in libraries if entry[1]]


def import_slots(elf, imports, shift):
    """Return [(DLL, [(slot rva, name), ...])], one run of slots per DLL.

    A PE import address table is one contiguous array of pointer sized slots
    that the loader fills in, so the slots of a DLL have to be an array in the
    image. def2elf gives each DLL a section of its own for exactly that and
    the linker keeps a section contiguous, which the check below proves.
    """
    symbols = {}
    for symbol in elf.symbols:
        if symbol.section not in (SHN_UNDEF, SHN_ABS):
            symbols[symbol.name] = symbol

    sections = dict(elf.named_sections())
    layout = []
    for library, names in imports:
        entries = []
        for item in names:
            name = item.name
            symbol = symbols.get(IMPORT_SYMBOL_PREFIX + name)
            if symbol is None:
                raise ValueError(f'{library}: the image has no import address table '
                                 f'slot for {name}')
            # A function import reaches its slot through a thunk and a data
            # import through the address of the slot itself; either way the
            # loader writes the resolved address into one pointer sized slot.
            if symbol.kind != STT_OBJECT or symbol.size != SLOT_SIZE:
                raise ValueError(f"{library}: {IMPORT_SYMBOL_PREFIX}{name} is not a "
                                 f'pointer sized import address table slot')
            entries.append((symbol.value + shift, item))
        entries.sort()
        first = entries[0][0]
        for index, (address, name) in enumerate(entries):
            if address != first + SLOT_SIZE * index:
                raise ValueError(f'{library}: the import address table slots are not '
                                 f'one array; {name} is at 0x{address:x} where '
                                 f'0x{first + SLOT_SIZE * index:x} was expected')
        section = sections.get(IMPORT_SECTION_PREFIX + library)
        if (not section or section[1] != SHT_PROGBITS or not section[2] & SHF_WRITE or
                section[3] + shift != first or section[5] != SLOT_SIZE * (len(entries) + 1) or
                any(elf.section_data(section)[-SLOT_SIZE:])):
            raise ValueError(f'{library}: missing import address table terminator')
        layout.append((library, entries))
    return layout


def build_import_directory(imports, address, handles=None):
    """Lay out the import directory for `imports` at RVA `address`.

    Returns (section bytes, directory size). The descriptors come first, one
    per DLL plus a null one, then one import lookup table per descriptor, then
    the hint/name entries and the library names. The import address table is
    not part of it: FirstThunk points at the slots the linker placed, which is
    where the loader writes the resolved addresses.
    """
    descriptor_size = (32 if handles is not None else 20) * (len(imports) + 1)
    lookup_offset = align_up(descriptor_size, 8)

    lookup_offsets = []
    cursor = lookup_offset
    for _, entries in imports:
        lookup_offsets.append(cursor)
        cursor += SLOT_SIZE * (len(entries) + 1)
    names_offset = align_up(cursor, 8)

    # Hint/name entries are two byte aligned inside the name area, which the
    # second pass below relies on.
    positions = []
    library_positions = []
    names_size = 0
    for library, entries in imports:
        if names_size % 2:
            names_size += 1
        library_positions.append(names_size)
        names_size += len(library.encode()) + 1
        offsets = []
        for _, item in entries:
            if item.ordinal is not None:
                offsets.append(None)
                continue
            name = item.name
            if names_size % 2:
                names_size += 1
            offsets.append(names_size)
            names_size += 2 + len(name.encode()) + 1
        positions.append(offsets)

    blob = bytearray(names_offset + names_size)
    for index, ((library, entries), lookup, library_position) in enumerate(
            zip(imports, lookup_offsets, library_positions)):
        dll = address + names_offset + library_position
        if handles is None:
            struct.pack_into('<IIIII', blob, 20 * index, address + lookup, 0, 0, dll, entries[0][0])
        else:
            struct.pack_into('<8I', blob, 32 * index, 1, dll, handles[index], entries[0][0],
                             address + lookup, 0, 0, 0)
        for entry_index, (_, item) in enumerate(entries):
            value = ((1 << 63) | item.ordinal if item.ordinal is not None else
                     address + names_offset + positions[index][entry_index])
            struct.pack_into('<Q', blob, lookup + SLOT_SIZE * entry_index, value)

    for (library, entries), library_position, offsets in zip(imports, library_positions,
                                                             positions):
        start = names_offset + library_position
        blob[start:start + len(library.encode())] = library.encode()
        for (_, item), offset in zip(entries, offsets):
            if offset is None:
                continue
            encoded = item.name.encode()
            blob[names_offset + offset:names_offset + offset + len(encoded) + 2] = \
                struct.pack('<H', 0) + encoded
    return bytes(blob), descriptor_size


def tokenize_export_line(line):
    """Split a description line into tokens, honouring "quoted names"."""
    tokens = []
    current = []
    quoted = False
    for character in line:
        if character == '"':
            quoted = not quoted
        elif character.isspace() and not quoted:
            if current:
                tokens.append(''.join(current))
                current = []
        else:
            current.append(character)
    if quoted:
        raise ValueError('unterminated quote')
    if current:
        tokens.append(''.join(current))
    return tokens


def split_export_alias(token):
    """Split `Name=Internal` / `Name==Internal` into its two halves."""
    for separator in ('==', '='):
        if separator in token:
            name, target = token.split(separator, 1)
            return name, target
    return token, None


def parse_export_entry(tokens, path, number):
    name, target = split_export_alias(tokens[0])
    if not name:
        raise ValueError(f'{path}:{number}: the export has no name')
    ordinal = None
    flags = set()
    for token in tokens[1:]:
        upper = token.upper()
        if upper.startswith('@'):
            digits = ''
            rest = upper[1:]
            while rest and rest[0].isdigit():
                digits += rest[0]
                rest = rest[1:]
            if not digits:
                raise ValueError(f"{path}:{number}: '{token}' is not an ordinal")
            if ordinal is not None:
                raise ValueError(f"{path}:{number}: '{name}' has two ordinals")
            ordinal = int(digits)
            # `@4NONAME` and `@4 NONAME` both occur in .def files.
            if rest:
                if rest not in EXPORT_FLAGS:
                    raise ValueError(f"{path}:{number}: unknown keyword '{rest}'")
                flags.add(rest)
        elif upper in EXPORT_FLAGS:
            flags.add(upper)
        else:
            raise ValueError(f"{path}:{number}: unknown keyword '{token}'")
    # NONAME leaves the export reachable by ordinal only; PRIVATE only keeps
    # the name out of the import library, which this tool does not build.
    return ExportEntry(name, target or name, ordinal, 'NONAME' not in flags)


def parse_export_description(text, path='<exports>'):
    """Parse a `.def` style description into an ExportSpec.

    Only the parts that describe the export directory are kept: the module
    name, the ordinal base and the EXPORTS entries with their ordinals, names
    and NONAME flag.
    """
    library = None
    base = 1
    entries = []
    in_exports = False

    for number, line in enumerate(text.splitlines(), 1):
        line = line.split(';', 1)[0].strip()
        if not line:
            continue
        tokens = tokenize_export_line(line)
        keyword = tokens[0].lower()

        if not in_exports:
            if keyword in ('library', 'name'):
                if len(tokens) < 2:
                    raise ValueError(f'{path}:{number}: {tokens[0]} needs a name')
                library = split_export_alias(tokens[1])[0]
                for token in tokens[2:]:
                    if token.upper().startswith('BASE='):
                        base = int(token[5:], 0)
                    else:
                        raise ValueError(f"{path}:{number}: unknown keyword '{token}'")
            elif keyword == 'exports':
                in_exports = True
            elif keyword in IGNORED_DIRECTIVES:
                continue
            else:
                raise ValueError(f"{path}:{number}: unknown directive '{tokens[0]}'")
            continue

        if keyword == 'exports':
            continue
        entries.append(parse_export_entry(tokens, path, number))

    if entries and not library:
        raise ValueError(f'{path}: the description has no NAME or LIBRARY directive, '
                         f'so the export directory has no module name')
    names = [entry.name for entry in entries]
    if len(set(names)) != len(names):
        raise ValueError(f'{path}: an export name appears twice')
    return ExportSpec(library, base, entries)


def assign_ordinals(exports):
    """Return [(entry, ordinal)] with every entry assigned an ordinal.

    Explicit `@N` ordinals are kept; the rest fill the lowest free ordinals
    from the base upwards in description order, the way the MS linker does.
    """
    used = {}
    for entry in exports.entries:
        if entry.ordinal is None:
            continue
        if entry.ordinal < exports.base:
            raise ValueError(f"the export '{entry.name}' is at ordinal "
                             f'{entry.ordinal}, below the base {exports.base}')
        if entry.ordinal in used:
            raise ValueError(f"the exports '{used[entry.ordinal]}' and '{entry.name}' "
                             f'share ordinal {entry.ordinal}')
        used[entry.ordinal] = entry.name

    assigned = []
    candidate = exports.base
    for entry in exports.entries:
        if entry.ordinal is None:
            while candidate in used:
                candidate += 1
            entry.ordinal = candidate
            used[candidate] = entry.name
        assigned.append((entry, entry.ordinal))
    return assigned


def read_export_allowlist(paths):
    """Read the export names an image is allowed to omit.

    One name per line; '#' starts a comment. The file exists so the omission is
    a reviewed piece of the tree instead of whatever the link happened to find
    missing, and so every other missing export still fails the build.
    """
    names = set()
    for path in paths:
        with open(path, 'r', encoding='utf-8') as source:
            for line in source:
                line = line.split('#', 1)[0].strip()
                if line:
                    names.add(line)
    return names


def resolve_export_entries(elf, exports, shift, allow_missing=frozenset()):
    """Map every `EXPORTS` entry to the address it will have in the image.

    Returns `(kept, addresses, skipped, unused)`. `kept` is an ExportSpec of
    the entries that have a place in the export table, in description order;
    `addresses` parallels `kept.entries` and is None for a forwarder, whose
    address table entry is the forwarder string instead. `skipped` are the
    entries whose target the image does not define and whose export name the
    caller allow-listed; `unused` are allow-list names the image does define,
    the caller reports so the list cannot rot.

    An entry the image does not define and the allow-list does not name fails
    the resolution with every such name, because a table that quietly dropped
    it would advertise fewer exports than the catalog promises.
    """
    symbols = {}
    for symbol in elf.symbols:
        if symbol.binding != STB_LOCAL and symbol.section != SHN_UNDEF and symbol.name:
            symbols.setdefault(symbol.name, symbol)

    kept = []
    addresses = []
    skipped = []
    missing = []
    used = set()
    for entry in exports.entries:
        symbol = symbols.get(entry.target)
        if symbol is not None:
            kept.append(entry)
            addresses.append(symbol.value if symbol.section == SHN_ABS
                             else symbol.value + shift)
        elif '.' in entry.target:
            kept.append(entry)
            addresses.append(None)
        elif entry.name in allow_missing:
            skipped.append(entry)
            used.add(entry.name)
        else:
            missing.append(entry.name)
    if missing:
        raise ValueError(f'{exports.library}: {len(missing)} of {len(exports.entries)} '
                         f'export(s) name a symbol the image does not define and the '
                         f'export allow-list does not name:\n  ' +
                         '\n  '.join(sorted(missing)))
    unused = sorted(set(allow_missing) - used)
    return ExportSpec(exports.library, exports.base, kept), addresses, skipped, unused


def build_export_directory(exports, addresses, address):
    """Lay out the export directory for `exports` at RVA `address`.

    Returns the section bytes. The IMAGE_EXPORT_DIRECTORY comes first, then
    the export address table, the name pointer table, the ordinal table and
    the strings. The name pointer table is sorted by name because
    GetProcAddress binary searches it, and the ordinal table is permuted with
    it. `addresses` is resolve_export_entries' per-entry image address: a
    symbol's address shifted with the rest of the image for a function or data
    export, None for a forwarder whose table entry points at the
    `OtherDll.Symbol` string inside this section instead, which is how the
    loader tells a forwarder from an address.
    """
    ordinals = assign_ordinals(exports)
    forwarders = [entry for (entry, _), value in zip(ordinals, addresses)
                  if value is None]

    count = max(ordinal for _, ordinal in ordinals) - exports.base + 1
    named = sorted(((entry, ordinal) for entry, ordinal in ordinals if entry.named),
                   key=lambda item: item[0].name.encode())
    eat_offset = EXPORT_DIRECTORY_SIZE
    names_offset = eat_offset + 4 * count
    ordinal_offset = names_offset + 4 * len(named)
    strings_offset = ordinal_offset + 2 * len(named)

    strings = bytearray(exports.library.encode() + b'\0')
    library_offset = strings_offset
    forwarder_offsets = {}
    for entry in forwarders:
        forwarder_offsets[entry.name] = strings_offset + len(strings)
        strings.extend(entry.target.encode() + b'\0')
    name_offsets = []
    for entry, _ in named:
        name_offsets.append(strings_offset + len(strings))
        strings.extend(entry.name.encode() + b'\0')

    blob = bytearray(strings_offset + len(strings))
    struct.pack_into('<IIHHIIIIIII', blob, 0, 0, 0, 0, 0,
                     address + library_offset, exports.base, count, len(named),
                     address + eat_offset, address + names_offset,
                     address + ordinal_offset)
    for (entry, ordinal), value in zip(ordinals, addresses):
        if value is None:
            value = address + forwarder_offsets[entry.name]
        if value > 0xFFFFFFFF:
            raise ValueError(f"the export '{entry.name}' is at 0x{value:x}, which "
                             f'a 32 bit RVA cannot hold')
        struct.pack_into('<I', blob, eat_offset + 4 * (ordinal - exports.base), value)
    for index, ((entry, ordinal), where) in enumerate(zip(named, name_offsets)):
        struct.pack_into('<I', blob, names_offset + 4 * index, address + where)
        struct.pack_into('<H', blob, ordinal_offset + 2 * index,
                         ordinal - exports.base)
    blob[strings_offset:] = strings
    return bytes(blob)


def relocated_value(elf, regions, address, symbol_index, addend, shift, width, relative=False,
                    image_base=0):
    if relative:
        return addend if addend is not None else 0
    if addend is not None:
        if symbol_index >= len(elf.symbols):
            raise ValueError(f'relocation at 0x{address:x} references no symbol')
        symbol = elf.symbols[symbol_index]
        if symbol.section == SHN_UNDEF:
            # An imported function reaches the image through the import address
            # table slot its thunk loads (see collect_imports), so anything
            # still undefined here has no address to point at.
            raise ValueError(f"undefined symbol '{symbol.name}' in the relocation "
                             f'at 0x{address:x}')
        target = symbol.value + addend
        if symbol.section == SHN_ABS:
            if elf.machine == 258 and symbol.name in IMAGE_BASE_SYMBOLS and symbol.value == 0:
                return image_base + addend
            return target
    else:
        target = struct.unpack_from('<Q' if width == 8 else '<I', elf.data,
                                    elf.file_offset(address))[0]
    if not any(region.contains(target) for region in regions):
        return target
    # An in-image pointer names the address it will have once the image is
    # loaded at its preferred base, which is what a PE loader rebases from.
    target += image_base + shift
    if width == 4 and target > 0xFFFFFFFF:
        raise ValueError(f'relocation at 0x{address:x} cannot hold image base '
                         f'0x{image_base:x} in 32 bits')
    return target


def patch_relocations(elf, regions, relocations, machine, shift, image_base=0):
    table = ABSOLUTE_RELOCATIONS[machine]
    patched = 0
    skipped = 0
    for address, kind, symbol_index, addend in relocations:
        if kind not in table:
            skipped += 1
            continue
        _, width = table[kind]
        value = relocated_value(elf, regions, address, symbol_index, addend, shift, width,
                                kind in RELATIVE_RELOCATIONS[machine], image_base)
        struct.pack_into('<Q' if width == 8 else '<I', elf.data, elf.file_offset(address),
                         value & ((1 << (width * 8)) - 1))
        patched += 1
    return patched, skipped


def build_base_relocations(relocations, machine, shift, extra_slots=()):
    table = ABSOLUTE_RELOCATIONS[machine]
    pages = {}
    for address, kind, _, _ in relocations:
        if kind not in table:
            continue
        target = address + shift
        pages.setdefault(target & ~0xFFF, []).append((target & 0xFFF, table[kind][0]))
    for address in extra_slots:
        pages.setdefault(address & ~0xFFF, []).append((address & 0xFFF, REL_BASED_DIR64))

    blob = bytearray()
    for page in sorted(pages):
        block = bytearray(struct.pack('<II', page, 0))
        for offset, kind in sorted(pages[page]):
            block += struct.pack('<H', (kind << 12) | offset)
        while len(block) % 4:
            block += struct.pack('<H', REL_BASED_ABSOLUTE << 12)
        struct.pack_into('<I', block, 4, len(block))
        blob += block
    return bytes(blob)


class OutputSection:
    def __init__(self, name, address, virtual_size, raw, flags, file_offset):
        self.name = name
        self.address = address
        self.virtual_size = virtual_size
        self.raw = raw
        self.flags = flags
        self.file_offset = file_offset


def image_base_slots(elf, relocations):
    if elf.machine != 258:
        return set()
    slots = set()
    pairs = {address: kind for address, kind, index, _ in relocations
             if kind in (R_LARCH_GOT_PC_HI20, R_LARCH_GOT_PC_LO12) and
             elf.symbols[index].name in IMAGE_BASE_SYMBOLS}
    for address, kind in pairs.items():
        if kind != R_LARCH_GOT_PC_HI20:
            continue
        hi, lo = struct.unpack_from('<II', elf.data, elf.file_offset(address))
        if lo >> 22 == 0x0b:
            continue
        if (pairs.get(address + 4) != R_LARCH_GOT_PC_LO12 or hi >> 25 != 0x0d or
                lo >> 22 != 0xa3 or hi & 31 != (lo >> 5) & 31):
            raise ValueError(f'unrecognised image base GOT reference at {address:#x}')
        page = ((hi >> 5 & 0xfffff) ^ 0x80000) - 0x80000
        offset = ((lo >> 10 & 0xfff) ^ 0x800) - 0x800
        slots.add((address & ~0xfff) + (page << 12) + offset)
    return slots


def patch_got(elf, regions, shift, image_base, relocations):
    """Rebase the GOT slots the linker synthesised.

    LoongArch lowers external data through %got_pcrel_hi, so the linker creates
    .got slots holding absolute link-time addresses; --emit-relocs emits no
    relocation for them, and the loader would otherwise read them unrebased.
    """
    slots = []
    base_slots = image_base_slots(elf, relocations)
    for name, section in elf.named_sections():
        if name != '.got' or not section[2] & SHF_ALLOC:
            continue
        for offset in range(0, section[5] - 7, 8):
            file_offset = section[4] + offset
            value = struct.unpack_from('<Q', elf.data, file_offset)[0]
            if section[3] + offset in base_slots:
                if value or shift:
                    raise ValueError('image base GOT reference requires a zero-based ELF layout')
                base_slots.remove(section[3] + offset)
            elif not any(region.contains(value) for region in regions):
                continue
            struct.pack_into('<Q', elf.data, file_offset, value + image_base + shift)
            slots.append(section[3] + offset + shift)
    if base_slots:
        raise ValueError('image base reference outside GOT')
    return slots


def build_resource_directory(obj, address):
    machine, count, _, symbols, symbol_count, optional = struct.unpack_from('<HHIIIH', obj)
    if machine != ELF_MACHINES[258][1] or count != 2 or optional:
        raise ValueError('expected a LoongArch64 resource object from llvm-cvtres')
    directory = struct.unpack_from('<8s8xIII4xH', obj, 20)
    payload = struct.unpack_from('<8s8xIII4xH', obj, 60)
    if directory[0] != b'.rsrc$01' or payload[0] != b'.rsrc$02' or payload[4]:
        raise ValueError('unexpected COFF resource sections')
    _, size, start, relocs, count = directory
    _, length, offset, _, _ = payload
    if (start + size > len(obj) or offset + length > len(obj) or
            relocs + count * 10 > len(obj) or symbols + symbol_count * 18 > len(obj)):
        raise ValueError('truncated COFF resource object')
    data = bytearray(obj[start:start + size])
    data.extend(bytes(align_up(size, 8) - size))
    for i in range(count):
        site, index, kind = struct.unpack_from('<IIH', obj, relocs + 10 * i)
        if kind != 2 or index >= symbol_count or site + 16 > size:
            raise ValueError('invalid IMAGE_REL_LOONGARCH_ADDR32NB resource relocation')
        value, section = struct.unpack_from('<IH', obj, symbols + 18 * index + 8)
        addend, data_size = struct.unpack_from('<II', data, site)
        if section != 2 or value + addend + data_size > length:
            raise ValueError('resource outside .rsrc$02')
        struct.pack_into('<I', data, site, address + len(data) + value + addend)
    data.extend(obj[offset:offset + length])
    return bytes(data)


def build_image(elf, subsystem, image_base, dll, exports=None, export_allowlist=None,
                versions=(0, 0, 0, 0, 0, 0), resources=None, delayed=()):
    machine_name, machine = ELF_MACHINES[elf.machine]
    regions = collect_regions(elf)
    if not regions and not (dll and not elf.entry and exports and exports.entries and
                            all('.' in entry.target for entry in exports.entries)):
        raise ValueError('the image has no allocatable section')

    imports = collect_imports(elf)
    if not imports:
        # A section holding slots without the record that names their DLL means
        # the record was stripped away; an image whose import directory is
        # missing would load and then jump through empty slots.
        for name, _ in elf.named_sections():
            if name.startswith(IMPORT_SECTION_PREFIX):
                raise ValueError(f'{name} holds import address table slots but the '
                                 f'image has no {IMPORT_METADATA_SECTION} record to name '
                                 f'their DLL')
    has_exports = exports is not None and bool(exports.entries)
    # One header per region plus .reloc, and one more for .idata and .edata
    # when the image has them; the section table has to fit in the headers.
    header_size = align_up(0x40 + 4 + 20 + OPTIONAL_HEADER_SIZE +
                           40 * (len(regions) + 1 + (1 if imports else 0) +
                                 (1 if has_exports else 0) + bool(resources)), FILE_ALIGNMENT)
    first = min((region.start for region in regions), default=header_size)
    shift = align_up(header_size - first, SECTION_ALIGNMENT) if first < header_size else 0

    relocations = collect_relocations(elf)
    patched, skipped = patch_relocations(elf, regions, relocations, machine_name, shift,
                                         image_base)
    got_slots = patch_got(elf, regions, shift, image_base, relocations)
    layout = import_slots(elf, imports, shift)
    import_layout = [(dll, slots) for dll, slots in layout if dll.lower() not in delayed]
    delay_layout = sorted((dll, slots) for dll, slots in layout if dll.lower() in delayed)
    delay_directory = (0, 0)
    if delay_layout:
        symbols = {sym.name: sym.value + shift for sym in elf.symbols if sym.name.startswith('__la_delay_')}
        root = symbols['__la_delay_directory']
        handles = [symbols['__la_delay_handles'] + SLOT_SIZE * i for i in range(len(delay_layout))]
        blob, length = build_import_directory(delay_layout, root, handles)
        offset = elf.file_offset(root - shift)
        elf.data[offset:offset + len(blob)] = blob
        delay_directory = (root, length)
        for _, slots in delay_layout:
            for slot, item in slots:
                target = image_base + symbols['__la_delay_stub_' + item.name]
                struct.pack_into('<Q', elf.data, elf.file_offset(slot - shift), target)
                got_slots.append(slot)
    if import_layout:
        address = align_up(regions[-1].end + shift, SECTION_ALIGNMENT)
        idata, directory_size = build_import_directory(import_layout, address)
        for index, (_, entries) in enumerate(import_layout):
            lookup = struct.unpack_from('<I', idata, 20 * index)[0] - address
            offset = elf.file_offset(entries[0][0] - shift)
            size = SLOT_SIZE * (len(entries) + 1)
            elf.data[offset:offset + size] = idata[lookup:lookup + size]
    regions = collect_regions(elf)
    for region in regions:
        region.start += shift
        region.end += shift

    file_offset = header_size
    sections = []
    for region in regions:
        flags = SCN_MEM_READ | SCN_CNT_INITIALIZED_DATA
        if region.executable:
            flags |= SCN_MEM_EXECUTE | SCN_CNT_CODE
        if region.writable:
            flags |= SCN_MEM_WRITE
        sections.append(OutputSection(region.name, region.start, region.end - region.start,
                                      region.raw, flags, file_offset))
        file_offset += align_up(len(region.raw), FILE_ALIGNMENT)

    import_directory = (0, 0)
    if import_layout:
        sections.append(OutputSection('.idata', address, len(idata), idata,
                                      SCN_MEM_READ | SCN_CNT_INITIALIZED_DATA,
                                      file_offset))
        file_offset += align_up(len(idata), FILE_ALIGNMENT)
        import_directory = (address, directory_size)

    export_directory = (0, 0)
    if has_exports:
        kept, addresses, omitted, unused = resolve_export_entries(
            elf, exports, shift, export_allowlist or frozenset())
        if omitted:
            print(f'{exports.library}: the export allow-list omits '
                  f'{len(omitted)} export(s) this image does not define: ' +
                  ', '.join(sorted(entry.name for entry in omitted)), file=sys.stderr)
        if unused:
            print(f'{exports.library}: the export allow-list names ' +
                  ', '.join(unused) + ', which the image now defines; remove them '
                  'from the allow-list', file=sys.stderr)
        if kept.entries:
            end = sections[-1].address + sections[-1].virtual_size if sections else header_size
            address = align_up(end, SECTION_ALIGNMENT)
            edata = build_export_directory(kept, addresses, address)
            sections.append(OutputSection('.edata', address, len(edata), edata,
                                          SCN_MEM_READ | SCN_CNT_INITIALIZED_DATA,
                                          file_offset))
            file_offset += align_up(len(edata), FILE_ALIGNMENT)
            export_directory = (address, len(edata))

    resource_directory = (0, 0)
    if resources:
        address = align_up(sections[-1].address + sections[-1].virtual_size, SECTION_ALIGNMENT)
        rsrc = build_resource_directory(resources, address)
        sections.append(OutputSection('.rsrc', address, len(rsrc), rsrc,
                                      SCN_MEM_READ | SCN_CNT_INITIALIZED_DATA, file_offset))
        resource_directory = (address, len(rsrc))
        file_offset += align_up(len(rsrc), FILE_ALIGNMENT)

    base_relocations = build_base_relocations(relocations, machine_name, shift, got_slots)
    if base_relocations:
        address = align_up(sections[-1].address + sections[-1].virtual_size, SECTION_ALIGNMENT)
        sections.append(OutputSection('.reloc', address, len(base_relocations), base_relocations,
                                      SCN_MEM_READ | SCN_MEM_DISCARDABLE |
                                      SCN_CNT_INITIALIZED_DATA, file_offset))

    image_size = align_up(sections[-1].address + sections[-1].virtual_size, SECTION_ALIGNMENT)
    size_of_code = sum(align_up(len(section.raw), FILE_ALIGNMENT) for section in sections
                       if section.flags & SCN_CNT_CODE)
    size_of_data = sum(align_up(len(section.raw), FILE_ALIGNMENT) for section in sections
                       if section.flags & SCN_CNT_INITIALIZED_DATA and not section.flags & SCN_CNT_CODE)

    header = bytearray(header_size)
    header[0:2] = b'MZ'
    struct.pack_into('<I', header, 0x3C, 0x40)
    struct.pack_into('<I', header, 0x40, 0x00004550)
    characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_LARGE_ADDRESS_AWARE
    if dll:
        characteristics |= IMAGE_FILE_DLL
    struct.pack_into('<HHIIIHH', header, 0x44, machine, len(sections), 0, 0, 0,
                     OPTIONAL_HEADER_SIZE, characteristics)

    optional = 0x44 + 20
    entry = elf.entry + shift
    base_of_code = sections[0].address if sections[0].flags & SCN_CNT_CODE else 0
    struct.pack_into('<HBBIIIII', header, optional, PE32_PLUS_MAGIC, 0, 0, size_of_code,
                     size_of_data, 0, entry, base_of_code)
    struct.pack_into('<Q', header, optional + 24, image_base)
    struct.pack_into('<II', header, optional + 32, SECTION_ALIGNMENT, FILE_ALIGNMENT)
    struct.pack_into('<6H', header, optional + 40, *versions)
    struct.pack_into('<I', header, optional + 56, image_size)
    struct.pack_into('<I', header, optional + 60, header_size)
    struct.pack_into('<H', header, optional + 68, subsystem)
    struct.pack_into('<4Q', header, optional + 72, 1 << 20, 4096, 1 << 20, 4096)
    struct.pack_into('<I', header, optional + 108, DATA_DIRECTORY_COUNT)
    if base_relocations:
        struct.pack_into('<II', header, optional + 112 + 8 * DIRECTORY_BASE_RELOCATION,
                         sections[-1].address, len(base_relocations))
    if import_directory[1]:
        struct.pack_into('<II', header, optional + 112 + 8 * DIRECTORY_IMPORT,
                         *import_directory)
        start = min(entries[0][0] for _, entries in import_layout)
        size = sum((len(entries) + 1) * SLOT_SIZE for _, entries in import_layout)
        if start + size == max(entries[-1][0] + 2 * SLOT_SIZE for _, entries in import_layout):
            struct.pack_into('<II', header, optional + 112 + 8 * DIRECTORY_IAT, start, size)
    if delay_directory[1]:
        struct.pack_into('<II', header, optional + 112 + 8 * DIRECTORY_DELAY_IMPORT, *delay_directory)
    if resource_directory[1]:
        struct.pack_into('<II', header, optional + 112 + 8 * DIRECTORY_RESOURCE,
                         *resource_directory)
    if export_directory[1]:
        struct.pack_into('<II', header, optional + 112 + 8 * DIRECTORY_EXPORT,
                         *export_directory)

    table = optional + OPTIONAL_HEADER_SIZE
    for index, section in enumerate(sections):
        struct.pack_into('<8sIIIIIIHHI', header, table + 40 * index, section.name.encode()[:8],
                         section.virtual_size, section.address,
                         align_up(len(section.raw), FILE_ALIGNMENT), section.file_offset,
                         0, 0, 0, 0, section.flags & 0xFFFFFFFF)

    image = bytearray(header)
    for section in sections:
        end = section.file_offset + align_up(len(section.raw), FILE_ALIGNMENT)
        if len(image) < end:
            image += bytes(end - len(image))
        image[section.file_offset:section.file_offset + len(section.raw)] = section.raw

    return bytes(image), sections, shift, patched, skipped


def main(argv):
    parser = argparse.ArgumentParser(description='Assemble a linked ELF64 image into a PE32+ image.')
    parser.add_argument('input')
    parser.add_argument('output')
    parser.add_argument('--subsystem', type=int, default=SUBSYSTEM_EFI_APPLICATION)
    parser.add_argument('--image-base', type=lambda value: int(value, 0), default=0)
    parser.add_argument('--dll', action='store_true')
    parser.add_argument('--exports', metavar='DEF',
                        help='.def style description to build the export directory from')
    parser.add_argument('--exports-allowlist', metavar='FILE', action='append', default=[],
                        help='file naming exports the image may omit, one per line')
    options = parser.parse_args(argv)

    try:
        elf = ElfImage(open(options.input, 'rb').read())
        exports = None
        if options.exports:
            with open(options.exports, 'r', encoding='utf-8') as source:
                exports = parse_export_description(source.read(), options.exports)
        image, sections, shift, patched, skipped = build_image(
            elf, options.subsystem, options.image_base, options.dll, exports,
            read_export_allowlist(options.exports_allowlist))
    except (OSError, ValueError, struct.error) as error:
        print(f'elf2pe: {error}', file=sys.stderr)
        return 1

    with open(options.output, 'wb') as output:
        output.write(image)

    print(f'{options.output}: {len(sections)} sections, entry 0x{elf.entry + shift:x}, '
          f'shift 0x{shift:x}, {patched} fixups, {skipped} other relocations')
    for section in sections:
        print(f'  {section.name:<8} rva 0x{section.address:08x} '
              f'size 0x{section.virtual_size:06x} raw 0x{len(section.raw):06x}')
    if exports is not None and exports.entries:
        named = sum(1 for entry in exports.entries if entry.named)
        print(f'  exports {exports.library}: {len(exports.entries)} entries, '
              f'{named} named, base {exports.base}')
    for library, names in collect_imports(elf):
        print(f'  imports {library}: {len(names)} slots')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
