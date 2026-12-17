# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the kernel-stack expansion validation exact-source harness
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Usage: make_expand_stack_harness.py <kernmain.c> <prelude.c> <postlude.c> <output.c>
# KeExpandKernelStackAndCalloutEx is copied character-for-character from the
# production file; only the harness shims and scenario driver surround it.

import sys
from pathlib import Path

source_path, prelude_path, postlude_path, output_path = sys.argv[1:5]
source = Path(source_path).read_text(encoding='utf-8')


def brace_end(text, open_pos):
    depth = 0
    quote = None
    escaped = False
    in_line = False
    in_block = False
    i = open_pos
    while i < len(text):
        char = text[i]
        following = text[i + 1] if i + 1 < len(text) else ''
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
    raise ValueError('unterminated function')


name_pos = source.index('\nKeExpandKernelStackAndCalloutEx(\n') + 1
start = source.rindex('NTSTATUS', 0, name_pos)
open_pos = source.index('{', name_pos)
end = brace_end(source, open_pos)
function = source[start:end]

output = Path(prelude_path).read_text(encoding='utf-8')
output += '\n/* KeExpandKernelStackAndCalloutEx extracted verbatim from ntos/ke/kernmain.c */\n'
output += function
output += '\n/* deterministic harness */\n'
output += Path(postlude_path).read_text(encoding='utf-8')
Path(output_path).write_text(output, encoding='utf-8')
