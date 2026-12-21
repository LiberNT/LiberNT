"""
PROJECT:     LiberNT SDK tools
LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
PURPOSE:     Check def2elf against a real assembler, link and PE writer
COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
"""

import difflib
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'cmake'))
from loongarch64_link import link_image

TOOL_NAME = 'def2elf.py'
TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), TOOL_NAME)
ELF2PE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'elf2pe',
                      'elf2pe.py')

EM_LOONGARCH = 258
EF_LOONGARCH_ABI_LP64 = 0x40
EF_LOONGARCH_ABI_DOUBLE_FLOAT = 0x3

SHF_WRITE = 0x1
SHF_ALLOC = 0x2
SHF_EXECINSTR = 0x4
SHT_SYMTAB = 2
SHT_RELA = 4
SHN_UNDEF = 0
STT_OBJECT = 1
STT_FUNC = 2
STV_HIDDEN = 2
R_LARCH_PCALA_HI20 = 71
R_LARCH_PCALA_LO12 = 72

REL_BASED_DIR64 = 10
SLOT_SIZE = 8
THUNK_SIZE = 12
T0 = 12
IMAGE_BASE = 0x140000000

DESCRIPTION = """\
; File generated automatically, do not edit!

NAME foo.dll

EXPORTS
 LegacyMessage==MessageBoxA
 MessageBoxA
 CreateFileW=api.CreateFileW
 Ordinal @7
 NoName NONAME @8
 Data1 DATA
 Constant1 CONSTANT
"""

NAMES = ['MessageBoxA', 'CreateFileW', 'Ordinal', 'NoName']
DATA_NAMES = ['Data1', 'Constant1']

REFERENCE = """\
    .text
    .globl MessageBoxA
    .type MessageBoxA,@function
MessageBoxA:
    pcalau12i $t0, %pc_hi20(__imp_MessageBoxA)
    ld.d $t0, $t0, %pc_lo12(__imp_MessageBoxA)
    jr $t0
    .size MessageBoxA, .-MessageBoxA
"""

CALLER = """\
extern void MessageBoxA(void);
extern void CreateFileW(void);
extern void NoName(void);

/* The image defines a symbol the DLL also exports, like ntoskrnl defines
   ExAcquireFastMutex while hal.spec exports it. Pulling one import must not
   drag this one in and collide with it. */
void Ordinal(void)
{
    for (;;)
        ;
}

void caller(void)
{
    MessageBoxA();
    CreateFileW();
    NoName();
}
"""

# A library that exports one data object and one function. The export
# description is the `.def` style input elf2pe turns into a directory.
EXPORTER = """\
char Data1[8] = { 'p', 'a', 'y', 'l', 'o', 'a', 'd', 0 };

int ExportedFn(void)
{
    return Data1[0];
}
"""

EXPORTER_DESCRIPTION = """\
NAME rexport.dll

EXPORTS
 Data1 @1 DATA
 ExportedFn @2
"""

DATA_DESCRIPTION = """\
NAME rexport.dll

EXPORTS
 Data1 DATA
"""

# `__imp_Data1` is the address of the import address table slot, which the
# loader fills with the address of rexport.dll's `Data1`.
DATA_CALLER = """\
extern void *__imp_Data1;

void *imported_slot = &__imp_Data1;

int imported_read(void)
{
    return *(const char *)__imp_Data1;
}
"""


def check(condition, message):
    if not condition:
        raise SystemExit(f'FAIL: {message}')


def sign_extend(value, bits):
    if value & (1 << (bits - 1)):
        return value - (1 << bits)
    return value


class Image:
    """Just enough ELF64 to inspect what def2elf writes."""

    def __init__(self, data):
        check(data[:4] == b'\x7fELF' and data[4] == 2, 'not an ELF64 file')
        (self.type, self.machine, _, self.entry, _, self.section_offset, self.flags,
         _, _, _, self.section_size,
         self.section_count, self.string_section) = struct.unpack_from(
            '<HHIQQQIHHHHHH', data, 16)
        self.data = data
        self.sections = [struct.unpack_from('<IIQQQQIIQQ', data,
                                            self.section_offset + index * self.section_size)
                         for index in range(self.section_count)]

    def names(self):
        return [self.name_of(section) for section in self.sections]

    def name_of(self, section):
        start = self.sections[self.string_section][4] + section[0]
        return self.data[start:self.data.index(b'\0', start)].decode()

    def section(self, name):
        for section in self.sections:
            if self.name_of(section) == name:
                return section
        raise SystemExit(f'FAIL: no {name} section')

    def contents(self, name):
        section = self.section(name)
        return self.data[section[4]:section[4] + section[5]]

    def symbols(self):
        section = self.section('.symtab')
        strings = self.sections[section[6]][4]
        result = []
        for index in range(section[5] // section[9]):
            entry = section[4] + index * section[9]
            name = struct.unpack_from('<I', self.data, entry)[0]
            info, other, target, value, size = struct.unpack_from(
                '<BBHQQ', self.data, entry + 4)
            start = strings + name
            result.append({'name': self.data[start:self.data.index(b'\0', start)].decode(),
                           'type': info & 0xF, 'binding': info >> 4, 'other': other,
                           'section': target, 'value': value, 'size': size})
        return result

    def relocations(self):
        section = self.section('.rela.text')
        result = []
        for index in range(section[5] // section[9]):
            offset, info, addend = struct.unpack_from(
                '<QQq', self.data, section[4] + index * section[9])
            result.append((offset, info & 0xFFFFFFFF, info >> 32, addend))
        return result


def find_tool(names):
    for name in names:
        found = shutil.which(name)
        if found:
            return found
    return None


def run(command, **keywords):
    result = subprocess.run(command, capture_output=True, text=True, **keywords)
    check(result.returncode == 0,
          f'{" ".join(command)} failed:\n{result.stdout}{result.stderr}')
    return result


def build_archive(directory):
    archive = os.path.join(directory, 'libfoo.a')
    output = run([sys.executable, TOOL, '-d', os.path.join(directory, 'foo_implib.def'),
                  '-o', archive, '--ar', find_tool(('llvm-ar', 'llvm-ar-18'))])
    check(f'{len(NAMES)} thunks and {len(DATA_NAMES)} data slots' in output.stdout,
          f'unexpected summary: {output.stdout.strip()}')
    return archive


def check_object(directory, archive):
    """One archive member per import: a thunk and its slot, or a data slot."""
    member = os.path.join(directory, 'member')
    os.mkdir(member)
    run([find_tool(('llvm-ar', 'llvm-ar-18')), 'x', archive], cwd=member)
    members = sorted(os.listdir(member))
    check(members == [f'{index:04d}_{name}.o'
                      for index, name in enumerate(NAMES + DATA_NAMES)],
          f'unexpected archive members {members}')

    iat_name = '.iat$foo.dll'
    first_thunk = b''
    for index, name in enumerate(NAMES + DATA_NAMES):
        data = index >= len(NAMES)
        aliases = [name, 'LegacyMessage'] if name == 'MessageBoxA' else [name]
        image = Image(open(os.path.join(member, members[index]), 'rb').read())
        check(image.type == 1, 'the object is not relocatable')
        check(image.machine == EM_LOONGARCH, 'wrong machine')
        check(image.flags == EF_LOONGARCH_ABI_LP64 | EF_LOONGARCH_ABI_DOUBLE_FLOAT,
              'wrong LoongArch ABI flags')

        names = image.names()
        check(names[1] == '.text' and names[4] == '.strtab' and names[5] == '.shstrtab',
              'the section order moved')
        check(iat_name in names and '.libimports' in names,
              'the import sections are missing')

        text = image.contents('.text')
        if data:
            check(not text, f'{name}: a data import must not carry a thunk')
        else:
            check(len(text) == THUNK_SIZE,
                  f'{name}: {len(text)} bytes of text, expected one thunk')
            if index == 0:
                first_thunk = text

        iat = image.section(iat_name)
        check(iat[2] == SHF_ALLOC | SHF_WRITE, f'{name}: the slot section is not writable data')
        check(iat[3] == 0, f'{name}: the slot section must not be given an address')
        check(len(image.contents(iat_name)) == SLOT_SIZE, f'{name}: expected exactly one slot')
        check(image.section('.libimports')[2] == 0,
              f'{name}: the record section must not be allocated')

        symbols = image.symbols()
        thunks = [symbol for symbol in symbols if symbol['type'] == STT_FUNC]
        slots = [symbol for symbol in symbols if symbol['type'] == STT_OBJECT]
        if data:
            # Only __imp_<name> exists: defining <name> too would make a caller
            # that names the variable read the slot's address as the variable.
            check(not thunks, f'{name}: a data import must not define a thunk')
            check(name not in [symbol['name'] for symbol in symbols],
                  f'{name}: a data import must not define the variable name')
        else:
            check([symbol['name'] for symbol in thunks] == aliases,
                  f'{name}: wrong thunk symbol')
            check(thunks[0]['section'] == 1 and thunks[0]['value'] == 0 and
                  thunks[0]['size'] == THUNK_SIZE, f'{name}: the thunk is not in .text')
        check([symbol['name'] for symbol in slots] == ['__imp_' + alias for alias in aliases],
              f'{name}: wrong slot symbol')
        check(slots[0]['section'] == names.index(iat_name) and slots[0]['value'] == 0,
              f'{name}: the slot is not in the slot section')
        check(slots[0]['size'] == SLOT_SIZE, f'{name}: the slot is not pointer sized')
        check(slots[0]['other'] == STV_HIDDEN, f'{name}: the slot must be hidden')
        check(not [symbol for symbol in symbols if symbol['section'] == SHN_UNDEF
                   and symbol['name']], f'{name}: the object has undefined symbols')

        relocations = image.relocations()
        if data:
            check(relocations == [], f'{name}: a data slot needs no relocation')
        else:
            check(relocations == [(0, R_LARCH_PCALA_HI20, 2, 0),
                                  (4, R_LARCH_PCALA_LO12, 2, 0)],
                  f'{name}: unexpected relocations {relocations}')

        record = image.contents('.libimports')
        identifier = '#8:NoName' if name == 'NoName' else name
        check(record == b'foo.dll\0' + identifier.encode() + b'\0\0',
              f'{name}: unexpected import record {record!r}')

    return first_thunk, iat_name


def check_reference_assembler(directory, text, clang):
    """The instruction words are the ones clang emits for the thunk."""
    source = os.path.join(directory, 'reference.s')
    opened = os.path.join(directory, 'reference.o')
    open(source, 'w').write(REFERENCE)
    run([clang, '--target=loongarch64-unknown-elf', '-c', source, '-o', opened])
    reference = Image(open(opened, 'rb').read())
    check(reference.flags == EF_LOONGARCH_ABI_LP64 | EF_LOONGARCH_ABI_DOUBLE_FLOAT,
          'the reference object uses a different LoongArch ABI')
    check(reference.contents('.text') == text[:THUNK_SIZE],
          'the thunk differs from what clang assembles')


def check_binutils(directory, text, prefix):
    source = os.path.join(directory, 'reference.s')
    with open(source, 'w') as stream:
        stream.write(REFERENCE)
    objects = []
    for tool, flags in [(prefix + 'as', ['-mno-relax']),
                        (os.environ.get('LOONGARCH64_MC', 'llvm-mc'), ['-triple=loongarch64', '-filetype=obj'])]:
        path = os.path.join(directory, f'asm{len(objects)}.o')
        run([tool, *flags, source, '-o', path])
        with open(path, 'rb') as stream:
            image = Image(stream.read())
        check(image.contents('.text') == text, f'{tool}: import thunk bytes differ')
        symbols = image.symbols()
        records = [(offset, kind, symbols[index]['name'], addend)
                   for offset, kind, index, addend in image.relocations()]
        check(records == [(0, R_LARCH_PCALA_HI20, '__imp_MessageBoxA', 0),
                          (4, R_LARCH_PCALA_LO12, '__imp_MessageBoxA', 0)],
              f'{tool}: unexpected relocation pairs {records}')
        objects.append(path)

    def listing(tool, path):
        return sorted(line.lstrip() for line in run([tool, '-g', '-S', path]).stdout.splitlines())

    reference = listing(prefix + 'nm', objects[0])
    check(len(reference) == 2, 'expected a public thunk and an external IAT slot')
    for path in objects:
        for tool in (prefix + 'nm', 'llvm-nm'):
            actual = listing(tool, path)
            check(actual == reference, '\n'.join(difflib.unified_diff(
                reference, actual, fromfile='GNU as + nm', tofile=tool + ' ' + path, lineterm='')))
    print('  GNU as / llvm-mc: thunk bytes, relocation pairs and both nm listings match')


class PeImage:
    """Just enough PE32+ to inspect what elf2pe writes."""

    def __init__(self, path):
        self.data = open(path, 'rb').read()
        pe = struct.unpack_from('<I', self.data, 0x3C)[0]
        check(self.data[pe:pe + 4] == b'PE\0\0', 'not a PE file')
        count = struct.unpack_from('<H', self.data, pe + 6)[0]
        optional_size = struct.unpack_from('<H', self.data, pe + 20)[0]
        optional = pe + 24
        table = optional + optional_size
        self.image_base = struct.unpack_from('<Q', self.data, optional + 24)[0]
        self.directories = [struct.unpack_from('<II', self.data,
                                               optional + 112 + 8 * index)
                            for index in range(16)]
        self.sections = []
        for index in range(count):
            name, size, rva, _, raw = struct.unpack_from(
                '<8sIIII', self.data, table + 40 * index)
            self.sections.append((name.rstrip(b'\0').decode(), rva, size, raw))

    def offset(self, rva):
        for _, start, size, raw in self.sections:
            if start <= rva < start + size:
                return raw + rva - start
        raise SystemExit(f'FAIL: rva 0x{rva:x} is outside the image')

    def string(self, rva):
        start = self.offset(rva)
        return self.data[start:self.data.index(b'\0', start)].decode()

    def pointer(self, rva):
        return struct.unpack_from('<Q', self.data, self.offset(rva))[0]

    def imports(self):
        """Return (DLL name, [(slot rva, name)]) from the first descriptor."""
        directory_rva, _ = self.directories[1]
        lookup, _, _, name, thunk = struct.unpack_from(
            '<IIIII', self.data, self.offset(directory_rva))
        entries = []
        while True:
            value = self.pointer(lookup)
            if value == 0:
                break
            check(value == self.pointer(thunk), 'lookup and IAT disagree')
            entries.append((thunk, f'#{value ^ (1 << 63)}' if value >> 63 else self.string(value + 2)))
            lookup += SLOT_SIZE
            thunk += SLOT_SIZE
        return self.string(name), entries

    def exports(self):
        """Return the module name, base, address table and name table."""
        directory_rva, _ = self.directories[0]
        check(directory_rva != 0, 'no export directory')
        (_, _, _, _, name, base, count, names,
         addresses, names_table, ordinals) = struct.unpack_from(
            '<IIHHIIIIIII', self.data, self.offset(directory_rva))
        functions = [struct.unpack_from('<I', self.data,
                                        self.offset(addresses) + 4 * index)[0]
                     for index in range(count)]
        pairs = []
        for index in range(names):
            value = struct.unpack_from('<I', self.data,
                                       self.offset(names_table) + 4 * index)[0]
            ordinal = struct.unpack_from('<H', self.data,
                                         self.offset(ordinals) + 2 * index)[0]
            pairs.append((self.string(value), ordinal))
        return {'name': self.string(name), 'base': base,
                'functions': functions, 'names': pairs}

    def relocations(self):
        """Return [(rva, kind)] for every base relocation that is not absolute."""
        directory_rva, size = self.directories[5]
        start = self.offset(directory_rva)
        entries = []
        cursor = 0
        while cursor < size:
            page, block = struct.unpack_from('<II', self.data, start + cursor)
            for index in range((block - 8) // 2):
                value = struct.unpack_from(
                    '<H', self.data, start + cursor + 8 + 2 * index)[0]
                if value >> 12:
                    entries.append((page | (value & 0xFFF), value >> 12))
            cursor += block
        return entries


def read_pe_imports(path):
    """Return (image base, DLL, [(slot rva, name)]) of a PE32+ file."""
    image = PeImage(path)
    library, entries = image.imports()
    return image.image_base, library, entries


def assemble(elf_path, pe_path, *arguments):
    """Run elf2pe and return the shift it applied to the image."""
    output = run([sys.executable, ELF2PE, elf_path, pe_path] + list(arguments))
    match = re.search(r'shift 0x([0-9a-f]+)', output.stdout)
    check(match is not None, 'elf2pe did not report the image shift')
    return int(match.group(1), 16)


def check_link(directory, archive, clang, linker):
    """An importer links against the archive and elf2pe builds the directory.

    The caller also defines `Ordinal`, which the DLL exports too. That link
    only succeeds because the import of `MessageBoxA` does not drag `Ordinal`'s
    thunk out of the archive, which is why each import is its own member.
    """
    source = os.path.join(directory, 'caller.c')
    opened = os.path.join(directory, 'caller.o')
    elf_path = os.path.join(directory, 'caller.elf')
    pe_path = os.path.join(directory, 'caller.exe')
    open(source, 'w').write(CALLER)
    run([clang, '--target=loongarch64-unknown-elf', '-ffreestanding', '-fno-pic',
         '-O1', '-c', source, '-o', opened])
    # --gc-sections must keep the record section that nothing references.
    link_image([linker, '-m', 'elf64loongarch', '-o', elf_path, '--entry', 'caller',
                '--gc-sections', opened, archive], elf_path)

    elf = Image(open(elf_path, 'rb').read())
    symbols = {symbol['name']: symbol for symbol in elf.symbols()}
    thunk = symbols['MessageBoxA']
    slot = symbols['__imp_MessageBoxA']
    check(thunk['value'] != 0 and slot['value'] != 0, 'the import was not resolved')
    check('__imp_Ordinal' not in symbols,
          'the unused imports were pulled out of the archive')
    check(symbols['Ordinal']['size'] != THUNK_SIZE,
          'the caller definition of Ordinal was replaced by a thunk')
    check(elf.section('.libimports')[5] > 0,
          '--gc-sections dropped the import record')

    text_address = elf.section('.text')[3]
    text = elf.contents('.text')
    offset = thunk['value'] - text_address
    first, second, third = struct.unpack('<III', text[offset:offset + THUNK_SIZE])
    check(first >> 25 == 0x0D and first & 0x1F == T0,
          'the thunk does not start with pcalau12i $t0')
    check(second >> 22 == 0x0A3 and second & 0x1F == T0 and (second >> 5) & 0x1F == T0,
          'the thunk does not load through $t0 with ld.d')
    check(third == 0x4C000000 | (T0 << 5), 'the thunk does not end with jr $t0')

    # pcalau12i adds a signed page delta to the page of its own address and
    # ld.d adds the signed low half, which has to land on the IAT slot.
    page = (thunk['value'] & ~0xFFF) + (sign_extend((first >> 5) & 0xFFFFF, 20) << 12)
    slot_address = page + sign_extend((second >> 10) & 0xFFF, 12)
    check(slot_address == slot['value'],
          f'the thunk loads 0x{slot_address:x}, not the slot at 0x{slot["value"]:x}')

    # The call site has to reach the thunk.
    caller = symbols['caller']
    start = caller['value'] - text_address
    body = text[start:start + caller['size']]
    targets = []
    for index in range(0, len(body) - 3, 4):
        word = struct.unpack_from('<I', body, index)[0]
        if word >> 26 == 0x15:  # bl
            # B26 splits its offset: the low 16 bits sit at bit 10, the top 10 at bit 0.
            units = ((word >> 10) & 0xFFFF) | ((word & 0x3FF) << 16)
            targets.append(caller['value'] + index + (sign_extend(units, 26) << 2))
    check(thunk['value'] in targets, 'the call did not resolve to the thunk')

    run([sys.executable, ELF2PE, elf_path, pe_path, '--subsystem', '10',
         '--image-base', hex(IMAGE_BASE)])
    image_base, library, entries = read_pe_imports(pe_path)
    check(image_base == IMAGE_BASE, 'elf2pe ignored the image base')
    check(library == 'foo.dll', f'the import descriptor names {library}')
    check([name for _, name in entries] == ['MessageBoxA', 'CreateFileW', '#8'],
          f'the directory describes {[name for _, name in entries]}')
    check(entries[0][0] == slot['value'], 'the slot array does not start at the slot')
    check(entries[1][0] == slot['value'] + SLOT_SIZE, 'the slots are not one array')

    print(f'  linked: caller 0x{caller["value"]:x} -> thunk 0x{thunk["value"]:x} -> '
          f'slot 0x{slot["value"]:x}; {library} imports '
          f'{", ".join(name for _, name in entries)}')


def check_data_images(directory, clang, linker):
    """A data import of a library that exports the object, end to end.

    The exporter is linked and assembled with an export directory; the
    importer links against def2elf's archive for the same description. What
    has to come out: an export directory that names `Data1` at the object's
    address, an import entry that points at the importer's slot, a DIR64
    fixup over the reference to that slot, and an unrelocated IAT.
    """
    exporter_source = os.path.join(directory, 'exporter.c')
    exporter_object = os.path.join(directory, 'exporter.o')
    exporter_elf = os.path.join(directory, 'exporter.elf')
    exporter_pe = os.path.join(directory, 'rexport.dll')
    exporter_def = os.path.join(directory, 'rexport.def')
    open(exporter_source, 'w').write(EXPORTER)
    open(exporter_def, 'w').write(EXPORTER_DESCRIPTION)
    run([clang, '--target=loongarch64-unknown-elf', '-ffreestanding', '-fno-pic',
         '-O1', '-c', exporter_source, '-o', exporter_object])
    run([linker, '-m', 'elf64loongarch', '--emit-relocs', '-o', exporter_elf,
         '--entry', 'ExportedFn', exporter_object])

    exporter = Image(open(exporter_elf, 'rb').read())
    symbols = {symbol['name']: symbol for symbol in exporter.symbols()}
    shift = assemble(exporter_elf, exporter_pe, '--subsystem', '10', '--dll',
                     '--exports', exporter_def)
    image = PeImage(exporter_pe)
    table = image.exports()
    check(table['name'] == 'rexport.dll', f"the export directory names {table['name']}")
    check(table['names'] == [('Data1', 0), ('ExportedFn', 1)],
          f"the export directory describes {table['names']}")
    object_address = symbols['Data1']['value'] + shift
    check(table['functions'][0] == object_address,
          f"Data1 is exported at 0x{table['functions'][0]:x}, "
          f'not 0x{object_address:x}')

    implib_def = os.path.join(directory, 'rexport_implib.def')
    archive_path = os.path.join(directory, 'librexport.a')
    open(implib_def, 'w').write(DATA_DESCRIPTION)
    output = run([sys.executable, TOOL, '-d', implib_def, '-o', archive_path,
                  '--ar', find_tool(('llvm-ar', 'llvm-ar-18'))])
    check('0 thunks and 1 data slots' in output.stdout,
          f'unexpected summary: {output.stdout.strip()}')

    importer_source = os.path.join(directory, 'importer.c')
    importer_object = os.path.join(directory, 'importer.o')
    importer_elf = os.path.join(directory, 'importer.elf')
    importer_pe = os.path.join(directory, 'importer.exe')
    open(importer_source, 'w').write(DATA_CALLER)
    run([clang, '--target=loongarch64-unknown-elf', '-ffreestanding', '-fno-pic',
         '-O1', '-c', importer_source, '-o', importer_object])
    # --emit-relocs is what the build driver passes: elf2pe needs the
    # relocations to build the base relocation directory.
    link_image([linker, '-m', 'elf64loongarch', '--emit-relocs', '-o', importer_elf,
                '--entry', 'imported_read', importer_object, archive_path], importer_elf)

    importer = Image(open(importer_elf, 'rb').read())
    symbols = {symbol['name']: symbol for symbol in importer.symbols()}
    check('__imp_Data1' in symbols, 'def2elf did not define __imp_Data1')
    check(symbols['__imp_Data1']['section'] != SHN_UNDEF,
          'the data slot did not resolve')
    check('MessageBoxA' not in symbols,
          'importing data pulled an unrelated thunk out of the archive')

    shift = assemble(importer_elf, importer_pe, '--subsystem', '10',
                     '--image-base', hex(IMAGE_BASE))
    image = PeImage(importer_pe)
    check(image.image_base == IMAGE_BASE, 'elf2pe ignored the image base')

    library, entries = image.imports()
    check(library == 'rexport.dll', f'the import descriptor names {library}')
    check([name for _, name in entries] == ['Data1'],
          f'the import directory describes {[name for _, name in entries]}')
    slot = symbols['__imp_Data1']['value'] + shift
    check(entries[0][0] == slot,
          f'the import entry points at 0x{entries[0][0]:x}, not the slot at 0x{slot:x}')
    check(image.directories[12] == (slot, 2 * SLOT_SIZE), 'incorrect IAT directory')
    check(image.string(image.pointer(slot) + 2) == 'Data1', 'incorrect IAT name RVA')
    check(image.pointer(slot + SLOT_SIZE) == 0, 'unterminated IAT')
    fixed = image.relocations()
    check((slot, REL_BASED_DIR64) not in fixed, f'IAT RVA has a DIR64 fixup: {fixed}')
    reference = symbols['imported_slot']['value'] + shift
    check(image.pointer(reference) == IMAGE_BASE + slot,
          f'imported_slot holds 0x{image.pointer(reference):x}, not '
          f'0x{IMAGE_BASE + slot:x}')
    check((reference, REL_BASED_DIR64) in fixed,
          f'the reference has no DIR64 fixup: {fixed}')

    print(f'  data import: rexport.dll exports Data1 at 0x{object_address:x}; '
          f'importer slot 0x{slot:x}, reference 0x{reference:x}, fixed by '
          f'{len(fixed)} DIR64 entries')


def check_delayload(directory, clang, archive):
    target = os.path.join(directory, 'delay.dll')
    source = os.path.join(directory, 'delay.c')
    obj = os.path.join(directory, 'delay.o')
    open(source, 'w').write(CALLER.replace('MessageBoxA', 'LegacyMessage') + 'void *__delayLoadHelper2(void *d, void *s) { return s; }')
    run([clang, '--target=loongarch64-unknown-elf', '-ffreestanding', '-O1', '-c', source, '-o', obj])
    driver = os.path.join(os.path.dirname(TOOL), '..', '..', 'cmake', 'loongarch64_link.py')
    run([sys.executable, driver, 'dll', target, obj, archive, '-Wl,-entry,caller', '-Wl,--delayload,FOO.dll'])
    image = PeImage(target)
    check(image.directories[1] == (0, 0), 'delay imports were resolved eagerly')
    root, size = image.directories[13]
    check(size == 64, 'expected one delay descriptor and a terminator')
    attr, dll, handle, iat, lookup, bound, unload, stamp = struct.unpack_from('<8I', image.data, image.offset(root))
    check(attr == 1 and image.string(dll) == 'foo.dll' and not image.pointer(handle), 'bad delay descriptor')
    check(not (bound or unload or stamp) and not any(image.data[image.offset(root)+32:image.offset(root)+64]),
          'bad delay terminator')
    names = set()
    for offset in (0, 8, 16):
        value = image.pointer(lookup + offset)
        names.add(f'#{value ^ (1 << 63)}' if value >> 63 else image.string(value + 2))
        check((iat + offset, REL_BASED_DIR64) in image.relocations(), 'missing delay thunk fixup')
        stub = image.pointer(iat + offset) - image.image_base
        check(any(name == '.text' and start <= stub < start + length
                  for name, start, length, _ in image.sections), 'delay thunk outside code')
    check(names == {'MessageBoxA', 'CreateFileW', '#8'} and not image.pointer(lookup + 24)
          and not image.pointer(iat + 24), 'wrong delay import entries')
    print('  delayed imports, executable thunks and DIR64 fixups: OK')


def check_pe_layout(directory, clang):
    target = os.path.join(directory, 'session.dll')
    source = os.path.join(directory, 'session.c')
    obj = os.path.join(directory, 'session.o')
    resource = os.path.join(directory, 'session.res')
    open(source, 'w').write('extern char __ImageBase, __image_base__; void *base = &__image_base__; const int id = 7; '
                            'int counter; void *entry(void) { ++counter; return &__ImageBase; }'
                            'void *tail __attribute__((section(".CRT$XIZ"))) = 0;'
                            'void *init __attribute__((section(".CRT$XIAA"))) = &entry;'
                            'void *head __attribute__((section(".CRT$XIA"))) = 0;'
                            'void *const first __attribute__((section("ATL$__a"))) = 0;'
                            'void *const last __attribute__((section("ATL$__z"))) = 0;'
                            'void *const object __attribute__((section("ATL$__m"))) = &entry;'
                            'void *typeinit_c __attribute__((section(".kmdftypeinit$c"))) = 0;'
                            'void *typeinit_b __attribute__((section(".kmdftypeinit$b"))) = &entry;'
                            'void *typeinit_a __attribute__((section(".kmdftypeinit$a"))) = 0;'
                            'void *classbind_c __attribute__((section(".kmdfclassbind$c"))) = 0;'
                            'void *classbind_b __attribute__((section(".kmdfclassbind$b"))) = &entry;'
                            'void *classbind_a __attribute__((section(".kmdfclassbind$a"))) = 0;'
                            'extern void *__CTOR_LIST__[], *__DTOR_LIST__[];'
                            'void *lists[] = {__CTOR_LIST__, __DTOR_LIST__};'
                            'void *early __attribute__((section(".ctors.65425"))) = &entry;'
                            'void *normal __attribute__((section(".ctors"))) = &entry;')
    run([clang, '--target=loongarch64-unknown-elf', '-ffreestanding', '-O1', '-c', source, '-o', obj])
    with open(resource, 'wb') as stream:
        for kind, name, payload in [(0, 0, b''), (10, 7, b'LA64'), (10, 8, b'PE32')]:
            stream.write(struct.pack('<II4HIHHII', len(payload), 32, 0xffff, kind, 0xffff, name,
                                     0, 0, 0, 0, 0) + payload)
    driver = os.path.join(os.path.dirname(TOOL), '..', '..', 'cmake', 'loongarch64_link.py')
    run([sys.executable, driver, 'dll', target, obj, resource, '-Wl,-entry,entry'])
    image = PeImage(target)
    linked = Image(open(target + '.elf', 'rb').read())
    values = {symbol['name']: symbol['value'] for symbol in linked.symbols()}
    for family in ('typeinit', 'classbind'):
        start, item, end = (values[family + '_' + suffix] for suffix in 'abc')
        check(start + 8 == item == end - 8 and image.pointer(item) == image.image_base + values['entry'] and
              (item, REL_BASED_DIR64) in image.relocations(), 'misordered KMDF ' + family)
    check(values['first'] + 8 == values['object'] == values['last'] - 8 and
          image.pointer(values['object']) == image.image_base + values['entry'] and
          (values['object'], REL_BASED_DIR64) in image.relocations(), 'misordered ATL object map')
    check(values['head'] + 8 == values['init'] == values['tail'] - 8 and
          image.pointer(values['init']) == image.image_base + values['entry'] and
          (values['init'], REL_BASED_DIR64) in image.relocations(), 'misordered CRT initializer range')
    for name, members in [('__CTOR_LIST__', ['normal', 'early']), ('__DTOR_LIST__', [])]:
        start = values[name]
        check(start % 8 == 0 and image.pointer(start) == (1 << 64) - 1 and
              image.pointer(start + 8 * (len(members) + 1)) == 0, 'invalid sentinels for ' + name)
        for i, member in enumerate(members, 1):
            slot = start + 8 * i
            check(values[member] == slot and image.pointer(slot) == image.image_base + values['entry'] and
                  (slot, REL_BASED_DIR64) in image.relocations(), 'invalid constructor entry: ' + member)
    base = values['base']
    check(image.pointer(base) == image.image_base and (base, REL_BASED_DIR64) in image.relocations(),
          'MinGW image base was left at zero')
    next_page = 0x1000
    for name, rva, size, _ in image.sections:
        check(rva == next_page, f'unmapped page before {name} at {next_page:#x}')
        next_page = (rva + size + 4095) & ~4095
    root, size = image.directories[2]
    check((root, size) == next((rva, n) for name, rva, n, _ in image.sections if name == '.rsrc'),
          'incorrect PE resource directory')
    for index, expected in enumerate((b'LA64', b'PE32')):
        offset = 0
        for entry, identifier in [(0, 10), (index, 7 + index), (0, 0)]:
            key, child = struct.unpack_from('<II', image.data, image.offset(root + offset + 16 + 8 * entry))
            check(key == identifier and bool(child >> 31) == bool(identifier), 'incorrect resource tree')
            offset = child & 0x7fffffff
        rva, length = struct.unpack_from('<II', image.data, image.offset(root + offset))
        start = image.offset(rva)
        check(image.data[start:start + length] == expected, 'incorrect resource data RVA')
    print('  contiguous session image and resource data RVAs: OK')


def main():
    ar = find_tool(('llvm-ar', 'llvm-ar-18'))
    if not ar:
        raise SystemExit('FAIL: no llvm-ar found')
    clang = find_tool(('clang', 'clang-18'))
    linker = find_tool(('ld.lld', 'ld.lld-18'))

    if os.environ.get('LA64_PREFIX'):
        for tool in (clang, linker, os.environ.get('LOONGARCH64_CVTRES', 'llvm-cvtres')):
            if not tool or not shutil.which(tool):
                raise SystemExit('FAIL: LoongArch checks require clang, ld.lld and llvm-cvtres')

    with tempfile.TemporaryDirectory() as directory:
        open(os.path.join(directory, 'foo_implib.def'), 'w').write(DESCRIPTION)
        archive = build_archive(directory)
        text, _ = check_object(directory, archive)
        if os.environ.get('LA64_PREFIX'):
            check_binutils(directory, text, os.environ['LA64_PREFIX'])
        if clang:
            check_reference_assembler(directory, text, clang)
            if linker:
                check_link(directory, archive, clang, linker)
                check_data_images(directory, clang, linker)
                check_delayload(directory, clang, archive)
                if shutil.which(os.environ.get('LOONGARCH64_CVTRES', 'llvm-cvtres')):
                    check_pe_layout(directory, clang)
            else:
                print('def2elf selftest: skipped the link check (no ld.lld)')
        else:
            print('def2elf selftest: skipped the assembler and link checks (no clang)')

    print('def2elf selftest: OK')
    return 0


if __name__ == '__main__':
    sys.exit(main())
