#!/usr/bin/env python3
"""
PROJECT:     LiberNT Build
LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
PURPOSE:     Link a LoongArch64 image as ELF and assemble the PE32+ file
COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
"""

import os
import re
import tempfile
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'elf2pe'))

from elf2pe import (SECTION_ALIGNMENT, STT_FUNC, ElfImage, build_image, build_import_directory, collect_imports,
                    parse_export_description,
                    read_export_allowlist)


def classify(arguments):
    objects = []
    resources = []
    libraries = []
    library_dirs = []
    entry = None
    image_base = None
    subsystem = None
    exports = None
    export_allowlists = []
    undefined = []
    versions = {}
    delayed = set()

    for argument in arguments:
        if argument.endswith('.def'):
            # spec2def puts the module's .def in its source list, so CMake
            # passes it on the link line. It describes the export directory
            # elf2pe builds, and must not reach the ELF linker.
            exports = argument
        elif argument.endswith('.res'):
            resources.append(argument)
        elif argument.endswith('.o') or argument.endswith('.obj'):
            objects.append(argument)
        elif argument.endswith(('.a', '.lib', '.ld')):
            libraries.append(argument)
        elif argument.startswith('-l') and len(argument) > 2:
            libraries.append(argument)
        elif argument.startswith('-L') and len(argument) > 2:
            library_dirs.append(argument)
        elif argument.startswith('-Wl,'):
            # CMake emits "-Wl,--image-base,0x9000000000000000" and
            # "-Wl,-entry,KiSystemStartup"; the value is a separate word.
            words = argument[4:].split(',')
            index = 0
            while index < len(words):
                word = words[index]
                name = None
                value = None
                for known in ('--image-base', '--entry', '-entry', '-e', '--subsystem',
                              '--major-image-version', '--minor-image-version',
                              '--major-os-version', '--minor-os-version',
                              '--export-allowlist', '--delayload', '-u', '--undefined'):
                    if word == known and index + 1 < len(words):
                        name, value = known, words[index + 1]
                        index += 1
                        break
                    if word.startswith(known + '='):
                        name, value = known, word.split('=', 1)[1]
                        break
                if name == '--image-base':
                    image_base = int(value, 0)
                elif name in ('--entry', '-entry', '-e'):
                    entry = value
                elif name == '--subsystem':
                    subsystem = value
                elif name and name.endswith('-version'):
                    versions[name] = int(value)
                elif name == '--delayload':
                    delayed.add(value.lower())
                elif name == '--export-allowlist':
                    export_allowlists.append(value)
                elif name in ('-u', '--undefined'):
                    undefined.append(value)
                index += 1

    return (objects, libraries, library_dirs, entry, image_base, subsystem, exports,
            export_allowlists, undefined, versions, resources, delayed)


SUBSYSTEMS = {
    'native': 1,
    'windows': 2,
    'console': 3,
    'posix': 7,
    'efi_application': 10,
    'efi_boot_service_driver': 11,
    'efi_runtime_driver': 12,
    'efi_rom': 13,
}


def subsystem_number(text):
    if not text:
        return 10
    name = text.split(':')[0].strip().lower()
    return SUBSYSTEMS.get(name, 10)


def delay_object(directory, imports):
    path = os.path.join(directory, 'delay.o')
    layout = [(dll, [(0, name) for name in names]) for dll, names in imports]
    blob, _ = build_import_directory(layout, 0, [0] * len(layout))
    lines = ['.section .rodata', '.balign 8', '__la_delay_directory:', f'.space {len(blob)}',
             '.data', '.balign 8', '__la_delay_handles:', f'.space {8 * len(layout)}', '.text']
    for index, (_, names) in enumerate(imports):
        for name, _ in names:
            if not re.fullmatch(r'[A-Za-z_.$][A-Za-z0-9_.$]*', name):
                raise ValueError(f'invalid delay import: {name!r}')
            lines.extend([f'__la_delay_stub_{name}:',
                          f'la.local $t0, __la_delay_directory+{32 * index}',
                          f'la.local $t1, __imp_{name}', 'b .Lresolve'])
    lines.extend(['.Lresolve:', 'addi.d $sp, $sp, -144', 'st.d $ra, $sp, 128'])
    for i in range(8):
        lines.extend([f'st.d $a{i}, $sp, {8 * i}', f'fst.d $fa{i}, $sp, {64 + 8 * i}'])
    lines.extend(['move $a0, $t0', 'move $a1, $t1', 'bl __delayLoadHelper2', 'move $t0, $a0'])
    for i in range(8):
        lines.extend([f'ld.d $a{i}, $sp, {8 * i}', f'fld.d $fa{i}, $sp, {64 + 8 * i}'])
    lines.extend(['ld.d $ra, $sp, 128', 'addi.d $sp, $sp, 144', 'jr $t0'])
    subprocess.run([os.environ.get('LOONGARCH64_MC', 'llvm-mc'), '-triple=loongarch64',
                    '-filetype=obj', '-o', path], input='\n'.join(lines) + '\n', text=True, check=True)
    return path


def link_image(command, path, delayed=()):
    with tempfile.TemporaryDirectory() as directory:
        probe = os.path.join(directory, 'probe.ld')
        with open(probe, 'w', encoding='utf-8') as output:
            print('PROVIDE(__CTOR_LIST__ = 0); PROVIDE(__DTOR_LIST__ = 0);', file=output)
        subprocess.run(command + ['-T', probe], check=True)
        with open(path, 'rb') as source:
            elf = ElfImage(source.read())
        imports = collect_imports(elf)
        section_names = {name for name, _ in elf.named_sections()}
        ordered_sections = [prefix for prefix in ('.CRT', 'ATL', '.kmdftypeinit', '.kmdfclassbind')
                            if any(name.startswith(prefix + '$') for name in section_names)]
        has_lists = any(sym.name in ('__CTOR_LIST__', '__DTOR_LIST__') for sym in elf.symbols)
        if not imports and '.mrdata' not in section_names and not ordered_sections and not has_lists:
            return elf

        anchor = '.data' if '.data' in section_names else '.text'
        if any(dll.lower() in delayed for dll, _ in imports):
            command = command + ['-u', '__delayLoadHelper2']
            subprocess.run(command + ['-T', probe], check=True)
            with open(path, 'rb') as source:
                elf = ElfImage(source.read())
            imports = collect_imports(elf)
            lazy = sorted((dll, names) for dll, names in imports if dll.lower() in delayed)
            functions = {sym.name for sym in elf.symbols if sym.kind == STT_FUNC}
            for dll, names in lazy:
                for name, _ in names:
                    if name not in functions:
                        raise ValueError(f'cannot delay-load data import {dll}!{name}')
            command.append(delay_object(directory, lazy))
        script = os.path.join(directory, 'imports.ld')
        with open(script, 'w', encoding='utf-8') as output:
            print('SECTIONS {', file=output)
            if has_lists:
                print('.mingw : ALIGN(8) {', file=output)
                for section, symbol in [('.ctors', '__CTOR_LIST__'), ('.dtors', '__DTOR_LIST__')]:
                    print(f'{symbol} = .; QUAD(-1) '
                          f'KEEP(*({section})) KEEP(*(SORT_BY_NAME({section}.*))) QUAD(0)', file=output)
                print('}', file=output)
            for prefix in ordered_sections:
                print(f'{prefix} : {{ KEEP(*(SORT_BY_NAME({prefix}$*))) }}', file=output)
            if '.mrdata' in section_names:
                print(f'.mrdata ALIGN({SECTION_ALIGNMENT}) : {{ *(.mrdata) '
                      f'. = ALIGN({SECTION_ALIGNMENT}); }}', file=output)
            for library, _ in imports:
                if not re.fullmatch(r'[A-Za-z0-9_.+-]+', library):
                    raise ValueError(f'invalid import library name: {library!r}')
                section = '.iat$' + library
                print(f'"{section}" : {{ *("{section}") QUAD(0) }}', file=output)
            print(f'}} INSERT AFTER {anchor};', file=output)
        subprocess.run(command + ['-T', script], check=True)
    with open(path, 'rb') as source:
        return ElfImage(source.read())


def compile_resources(paths):
    if not paths:
        return None
    with tempfile.TemporaryDirectory() as directory:
        path = os.path.join(directory, 'resources.obj')
        subprocess.run([os.environ.get('LOONGARCH64_CVTRES', 'llvm-cvtres'),
                        '/machine:loongarch64', '/timestamp:0', '/readonly',
                        '/out:' + path, *paths], check=True)
        with open(path, 'rb') as source:
            return source.read()


def main(argv):
    kind = argv[0]
    target = argv[1]
    (objects, libraries, library_dirs, entry, image_base, subsystem, exports_path,
     allowlist_paths, undefined, versions, resources, delayed) = classify(argv[2:])
    if image_base is None:
        image_base = 0x180000000 if kind == 'dll' else 0x140000000
    subsystem_version = (subsystem or '').partition(':')[2] or '0'
    major, _, minor = subsystem_version.partition('.')
    version_fields = (versions.get('--major-os-version', int(major)),
                      versions.get('--minor-os-version', int(minor or '0')),
                      versions.get('--major-image-version', 0),
                      versions.get('--minor-image-version', 0), int(major), int(minor or '0'))

    linker = os.environ.get('LOONGARCH64_LLD', 'ld.lld')
    elf_image = target + '.elf'
    # --emit-relocs feeds elf2pe's base-relocation directory; a loaded image
    # cannot be rebased without it. The ELF stays at 0 because PE RVAs and the
    # entry point are offsets from ImageBase, which elf2pe folds in itself.
    command = [linker, '-m', 'elf64loongarch', '--no-dependent-libraries', '--emit-relocs',
               '--image-base=0', f'--section-start=.rodata={SECTION_ALIGNMENT:#x}',
               '-z', f'max-page-size={SECTION_ALIGNMENT}', '-z', 'separate-loadable-segments',
               '--defsym=__ImageBase=0', '--defsym=__image_base__=__ImageBase', '-o', elf_image]
    exports = None
    if exports_path:
        with open(exports_path, 'r', encoding='utf-8') as source:
            exports = parse_export_description(source.read(), exports_path)
        undefined.extend(item.target for item in exports.entries if '.' not in item.target)

    for symbol in dict.fromkeys(undefined):
        command += ['-u', symbol]
    if entry is not None:
        command += ['--entry', entry or '0']
    command += library_dirs + objects + libraries
    elf = link_image(command, elf_image, delayed)

    image, sections, shift, patched, skipped = build_image(
        elf,
        subsystem_number(subsystem),
        image_base,
        kind != 'exe',
        exports,
        read_export_allowlist(allowlist_paths),
        versions=version_fields, resources=compile_resources(resources), delayed=delayed)
    with open(target, 'wb') as output:
        output.write(image)

    print(f'{target}: {len(sections)} sections, image base 0x{image_base:x}, '
          f'entry rva 0x{elf.entry + shift:x}, '
          f'{patched} fixups, {skipped} other relocations')
    if exports is not None:
        print(f'  exports {exports.library}: {len(exports.entries)} entries described by '
              f'{exports_path}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
