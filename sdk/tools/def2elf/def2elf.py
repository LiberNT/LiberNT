"""
PROJECT:     LiberNT SDK tools
LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
PURPOSE:     Build an ELF64 import library out of a spec2def import description
COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>

The ELF link stage consumes one archive member per import. A function member
contains a PC-relative tail call and its writable __imp_ slot. Data members
contain only the slot. Each member carries a non-allocated .libimports record
so elf2pe can recover the source DLL and the import name or ordinal after the
linker has selected the referenced members.
"""

import argparse
import os
import struct
import subprocess
import sys
import tempfile

EM_LOONGARCH = 258
ET_REL = 1

# e_flags as clang emits them for --target=loongarch64-unknown-elf: the LP64
# data model with the double float ABI. ld.lld refuses to mix objects that
# disagree about it.
EF_LOONGARCH_ABI_LP64 = 0x40
EF_LOONGARCH_ABI_DOUBLE_FLOAT = 0x3
ELF_FLAGS = EF_LOONGARCH_ABI_LP64 | EF_LOONGARCH_ABI_DOUBLE_FLOAT

SHT_PROGBITS = 1
SHT_SYMTAB = 2
SHT_STRTAB = 3
SHT_RELA = 4
SHF_WRITE = 0x1
SHF_ALLOC = 0x2
SHF_EXECINSTR = 0x4
SHN_UNDEF = 0

STB_GLOBAL = 1
STB_WEAK = 2
STT_NOTYPE = 0
STT_OBJECT = 1
STT_FUNC = 2
STV_HIDDEN = 2

R_LARCH_PCALA_HI20 = 71
R_LARCH_PCALA_LO12 = 72

SLOT_SIZE = 8
IMPORT_SECTION_PREFIX = '.iat$'
IMPORT_METADATA_SECTION = '.libimports'
IMPORT_SYMBOL_PREFIX = '__imp_'

# Section indices inside the object build_object writes.
TEXT_SECTION = 1
RELA_TEXT_SECTION = 2
SYMTAB_SECTION = 3
STRTAB_SECTION = 4
SHSTRTAB_SECTION = 5
IAT_SECTION = 6
METADATA_SECTION = 7

# $t0 is r12. The immediates are filled in by R_LARCH_PCALA_HI20/LO12.
THUNK_WORDS = (
    0x1A00000C,  # pcalau12i $t0, 0
    0x28C0018C,  # ld.d      $t0, $t0, 0
    0x4C000180,  # jr        $t0
)
THUNK_SIZE = 4 * len(THUNK_WORDS)

SECTION_NAMES = ('.text', '.rela.text', '.symtab', '.strtab', '.shstrtab')

# Directives that an import description may carry but that say nothing about
# the symbols an importer resolves.
IGNORED_DIRECTIVES = ('description', 'version', 'stacksize', 'heapsize',
                      'sections', 'segments')

EXPORT_FLAGS = ('NONAME', 'DATA', 'CONSTANT', 'PRIVATE', 'SINGLE')


class DefError(Exception):
    pass


class Export:
    """The symbol side of one parsed `EXPORTS` entry."""

    def __init__(self, name, is_data, ordinal):
        self.ordinal = ordinal
        self.name = name
        self.is_data = is_data
        self.aliases = []


def tokenize(line):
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
        raise DefError('unterminated quote')
    if current:
        tokens.append(''.join(current))
    return tokens


def split_alias(token):
    """Split `name=target` / `name==target` into its two halves."""
    for separator in ('==', '='):
        if separator in token:
            name, target = token.split(separator, 1)
            return name, target
    return token, None


def parse_export(tokens, number):
    name = split_alias(tokens[0])[0]
    if not name:
        raise DefError(f'export {number} has no name')

    ordinal = None
    flags = set()
    for token in tokens[1:]:
        upper = token.upper()
        if upper in EXPORT_FLAGS:
            flags.add(upper)
        elif upper.startswith('@') and upper[1:].isdigit() and ordinal is None:
            ordinal = int(upper[1:])
        else:
            raise DefError(f"export '{name}' has an unknown keyword '{token}'")

    if 'NONAME' in flags and (ordinal is None or not 0 <= ordinal <= 0xffff):
        raise DefError(f"export '{name}' requires a 16-bit ordinal")
    return Export(name, 'DATA' in flags or 'CONSTANT' in flags, ordinal if 'NONAME' in flags else None)


def parse_def(text):
    """Return (library name, [Export]) in description order."""
    library = None
    entries = []
    aliases = {}
    in_exports = False

    for number, line in enumerate(text.splitlines(), 1):
        line = line.split(';', 1)[0].strip()
        if not line:
            continue
        tokens = tokenize(line)
        keyword = tokens[0].lower()

        if not in_exports:
            if keyword in ('library', 'name'):
                library = tokens[1] if len(tokens) > 1 else None
            elif keyword == 'exports':
                in_exports = True
            elif keyword in IGNORED_DIRECTIVES:
                continue
            elif keyword == 'imports':
                raise DefError('line %d: an IMPORTS description describes a '
                               'forwarding library, not a DLL' % number)
            else:
                raise DefError(f"line {number}: unknown directive '{tokens[0]}'")
            continue

        if keyword == 'exports':
            continue
        try:
            entry = parse_export(tokens, len(entries))
            if '==' in tokens[0]:
                aliases[entry.name] = split_alias(tokens[0])[1]
            else:
                entries.append(entry)
        except DefError as error:
            raise DefError(f'line {number}: {error}') from None

    by_name = {entry.name: entry for entry in entries}
    for alias, target in aliases.items():
        if target not in by_name or alias in by_name:
            raise DefError(f'invalid import alias {alias} == {target}')
        by_name[target].aliases.append(alias)
    return library, entries


def build_object(library, export):
    """Return the ET_REL object for one import: its slot and, for a function,
    the thunk that reaches it.

    Section index order is fixed because the symbol table names sections by
    index: .text(1) .rela.text(2) .symtab(3) .strtab(4) .shstrtab(5)
    .iat$<library>(6) .libimports(7). The string table section stays 5 so the
    ELF header keeps pointing at it. A data import leaves .text empty: nothing
    calls the DLL through a thunk for it, the consumer loads the slot itself.
    """
    text = bytearray()
    symtab = bytearray(struct.pack('<IBBHQQ', 0, 0, 0, SHN_UNDEF, 0, 0))
    strtab = bytearray(b'\0')
    rela = bytearray()
    metadata = bytearray(library.encode() + b'\0')
    interned = {}

    def intern(name):
        if name not in interned:
            interned[name] = len(strtab)
            strtab.extend(name.encode() + b'\0')
        return interned[name]

    symbol_count = 1  # the null entry
    if not export.is_data:
        text.extend(struct.pack('<III', *THUNK_WORDS))
        symtab.extend(struct.pack('<IBBHQQ', intern(export.name),
                                  (STB_GLOBAL << 4) | STT_FUNC, 0, TEXT_SECTION, 0,
                                  THUNK_SIZE))
        symbol_count += 1
        # The thunk loads the address of the slot, which is the symbol after
        # its own.
        slot_index = symbol_count
        rela.extend(struct.pack('<QQq', 0,
                                (slot_index << 32) | R_LARCH_PCALA_HI20, 0))
        rela.extend(struct.pack('<QQq', 4,
                                (slot_index << 32) | R_LARCH_PCALA_LO12, 0))

    # The slot is defined here, in the image, so that the pc-relative thunk
    # resolves at link time and a data consumer has an address to load from;
    # the PE writer turns the section into an import address table and the
    # loader fills the slots in. It has to be hidden: a preemptible definition
    # would make the linker reject R_LARCH_PCALA_LO12 in a shared link.
    symtab.extend(struct.pack('<IBBHQQ', intern(IMPORT_SYMBOL_PREFIX + export.name),
                              (STB_GLOBAL << 4) | STT_OBJECT, STV_HIDDEN,
                              IAT_SECTION, 0, SLOT_SIZE))
    for alias in export.aliases:
        if not export.is_data:
            symtab.extend(struct.pack('<IBBHQQ', intern(alias), (STB_WEAK << 4) | STT_FUNC,
                                      0, TEXT_SECTION, 0, THUNK_SIZE))
        symtab.extend(struct.pack('<IBBHQQ', intern(IMPORT_SYMBOL_PREFIX + alias),
                                  (STB_WEAK << 4) | STT_OBJECT, STV_HIDDEN,
                                  IAT_SECTION, 0, SLOT_SIZE))
    iat = bytes(SLOT_SIZE)
    if export.ordinal is not None:
        metadata.extend(f'#{export.ordinal}:'.encode())
    metadata.extend(export.name.encode() + b'\0')
    # An empty name ends the record, so that several objects (one per
    # description) can be concatenated by the linker and still be told apart.
    metadata.extend(b'\0')

    names = ('.text', '.rela.text', '.symtab', '.strtab', '.shstrtab',
             IMPORT_SECTION_PREFIX + library, IMPORT_METADATA_SECTION)
    shstrtab = bytearray(b'\0')
    offsets_in_names = []
    for name in names:
        offsets_in_names.append(len(shstrtab))
        shstrtab.extend(name.encode() + b'\0')

    sections = [
        # name, type, flags, link, info, alignment, entry size, payload
        ('.text', SHT_PROGBITS, SHF_ALLOC | SHF_EXECINSTR, 0, 0, 4, 0,
         bytes(text)),
        ('.rela.text', SHT_RELA, 0, SYMTAB_SECTION, TEXT_SECTION, 8, 24,
         bytes(rela)),
        ('.symtab', SHT_SYMTAB, 0, STRTAB_SECTION, 1, 8, 24, bytes(symtab)),
        ('.strtab', SHT_STRTAB, 0, 0, 0, 1, 0, bytes(strtab)),
        ('.shstrtab', SHT_STRTAB, 0, 0, 0, 1, 0, bytes(shstrtab)),
        (names[5], SHT_PROGBITS, SHF_ALLOC | SHF_WRITE, 0, 0, SLOT_SIZE, 0,
         bytes(iat)),
        (names[6], SHT_PROGBITS, 0, 0, 0, 1, 0, bytes(metadata)),
    ]

    offsets = []
    offset = 64
    for entry in sections:
        alignment = entry[5]
        offset = (offset + alignment - 1) & ~(alignment - 1)
        offsets.append(offset)
        offset += len(entry[7])
    section_offset = (offset + 7) & ~7

    section_headers = bytearray(struct.pack('<IIQQQQIIQQ', *[0] * 10))
    for index, entry in enumerate(sections):
        name, kind, flags, link, info, alignment, entry_size, payload = entry
        section_headers += struct.pack('<IIQQQQIIQQ', offsets_in_names[index],
                                      kind, flags, 0, offsets[index],
                                      len(payload), link, info, alignment,
                                      entry_size)

    image = bytearray(64)
    image[0:7] = b'\x7fELF\x02\x01\x01'
    struct.pack_into('<HHIQQQIHHHHHH', image, 16, ET_REL, EM_LOONGARCH, 1, 0, 0,
                     section_offset, ELF_FLAGS, 64, 0, 0, 64,
                     len(sections) + 1, SHSTRTAB_SECTION)

    for entry, start in zip(sections, offsets):
        if len(image) < start:
            image.extend(bytes(start - len(image)))
        image[start:start + len(entry[7])] = entry[7]
    if len(image) < section_offset:
        image.extend(bytes(section_offset - len(image)))
    image.extend(section_headers)
    return bytes(image)


def member_name(index, symbol):
    """A file name for one member: unique, and safe on every host."""
    safe = ''.join(character if character.isalnum() or character in '._-' else '_'
                   for character in symbol)[:32]
    return f'{index:04d}_{safe}.o'


def archive(tool, library, members):
    """Run the archiver over [(member name, object image)] in that order."""
    library = os.path.abspath(library)
    # The archiver updates an archive in place, so a rebuild must start empty
    # or the members of the previous description would survive.
    if os.path.exists(library):
        os.remove(library)
    with tempfile.TemporaryDirectory(prefix='def2elf-') as directory:
        for member, image in members:
            with open(os.path.join(directory, member), 'wb') as output:
                output.write(image)
        # The index this creates is what makes the linker pull a member only
        # for the symbol that is still undefined.
        result = subprocess.run([tool, 'rcs', library] + [member for member, _ in members],
                                cwd=directory, capture_output=True, text=True)
    if result.returncode != 0:
        raise DefError(f'{tool} failed: {result.stderr.strip()}')


def main(argv):
    parser = argparse.ArgumentParser(
        description='Build a LoongArch64 ELF import library from a .def file.')
    parser.add_argument('-d', '--def', dest='description', required=True,
                        help='import description produced by spec2def --implib')
    parser.add_argument('-o', '--output', required=True,
                        help='archive to create')
    parser.add_argument('--ar', default='llvm-ar',
                        help='archive tool to run')
    options = parser.parse_args(argv)

    try:
        with open(options.description, 'r', encoding='utf-8') as source:
            library, entries = parse_def(source.read())
        if entries and not library:
            raise DefError(f'{options.description}: the description has no NAME '
                           f'or LIBRARY directive, so the import address table '
                           f'slots it describes cannot be attributed to a DLL')
        members = [(member_name(index, export.name),
                    build_object(library or '', export))
                   for index, export in enumerate(entries)]
        archive(options.ar, options.output, members)
    except (DefError, OSError) as error:
        print(f'def2elf: {error}', file=sys.stderr)
        return 1

    thunks = sum(1 for export in entries if not export.is_data)
    slots = len(entries) - thunks
    print(f'{options.output}: {thunks} thunks and {slots} data slots '
          f'from {library or "unnamed"}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
