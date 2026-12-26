# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the ARM64 AP-start ownership exact-source regression harness
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Usage: make_ap_start_ownership_harness.py <stubs.c> <start.c> <prelude.c> <postlude.c> <output.c>
# HalStartNextProcessor, the kernel handshake-timeout branch and the cleanup
# epilogue are copied character-for-character from the production files.

import sys
from pathlib import Path

stubs_path, start_path, prelude_path, postlude_path, output_path = sys.argv[1:6]
stubs = Path(stubs_path).read_text(encoding='utf-8')
start = Path(start_path).read_text(encoding='utf-8')


def brace_end(source, open_pos):
    depth = 0
    quote = None
    escaped = False
    in_line = False
    in_block = False
    i = open_pos
    while i < len(source):
        char = source[i]
        following = source[i + 1] if i + 1 < len(source) else ''
        if in_line:
            if char == '\n':
                in_line = False
        elif in_block:
            if char == '*' and following == '/':
                in_block = False
                i += 1
        elif quote:
            if escaped:
                escaped = False
            elif char == '\\':
                escaped = True
            elif char == quote:
                quote = None
        elif char == '/' and following == '/':
            in_line = True
            i += 1
        elif char == '/' and following == '*':
            in_block = True
            i += 1
        elif char in ('"', "'"):
            quote = char
        elif char == '{':
            depth += 1
        elif char == '}':
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    raise ValueError('unterminated braces')


def extract_function(source, name):
    pos = source.index('\n' + name + '(')
    line_start = source.rfind('\n', 0, pos) + 1
    begin = line_start
    while True:
        prev_end = begin - 1
        prev_start = source.rfind('\n', 0, prev_end) + 1
        prev = source[prev_start:prev_end].strip()
        if prev in ('NTAPI', 'BOOLEAN'):
            begin = prev_start
        else:
            break
    open_pos = source.index('{', pos)
    end = brace_end(source, open_pos)
    return source[begin:end]


def extract_if(source, needle):
    pos = source.index(needle)
    begin = source.rfind('if', 0, pos)
    if begin < 0:
        raise ValueError('if start not found')
    close_cond = source.index(')', pos)
    open_pos = source.index('{', close_cond)
    end = brace_end(source, open_pos)
    return source[begin:end]


hal_function = extract_function(start, 'HalStartNextProcessor')
timeout_if = extract_if(stubs, 'KeLoaderBlock->Prcb != 0')
cleanup_start = stubs.index('    if (APInfo)\n        ExFreePoolWithTag(APInfo, TAG_KERNEL);')
cleanup_end = stubs.index('        MmDeleteKernelStack(PanicStack, FALSE);', cleanup_start) + len('        MmDeleteKernelStack(PanicStack, FALSE);')
cleanup = stubs[cleanup_start:cleanup_end]

output = Path(prelude_path).read_text(encoding='utf-8')
output += '\n/* HalStartNextProcessor extracted verbatim from ntos/hal/arm64/start.c */\n'
output += hal_function
output += '\nstatic VOID RunKernelTimeoutAndCleanup(VOID)\n{\n'
output += '    PVOID KernelStack = (PVOID)0x2000;\n'
output += '    PVOID DPCStack = (PVOID)0x3000;\n'
output += '    PVOID InterruptStack = (PVOID)0x4000;\n'
output += '    PVOID PanicStack = (PVOID)0x5000;\n'
output += '    PVOID APInfo = (PVOID)0x1000;\n'
output += '    do {\n'
output += '/* handshake-timeout branch extracted verbatim from ntos/ke/arm64/stubs.c */\n'
output += timeout_if
output += '\n    } while (0);\n'
output += '/* cleanup epilogue extracted verbatim from ntos/ke/arm64/stubs.c */\n'
output += cleanup
output += '\n}\n'
output += '\nstatic VOID RunKernelCleanupOnly(VOID)\n{\n'
output += '    PVOID KernelStack = (PVOID)0x2000;\n'
output += '    PVOID DPCStack = (PVOID)0x3000;\n'
output += '    PVOID InterruptStack = (PVOID)0x4000;\n'
output += '    PVOID PanicStack = (PVOID)0x5000;\n'
output += '    PVOID APInfo = (PVOID)0x1000;\n'
output += cleanup
output += '\n}\n'
output += Path(postlude_path).read_text(encoding='utf-8')
Path(output_path).write_text(output, encoding='utf-8')
