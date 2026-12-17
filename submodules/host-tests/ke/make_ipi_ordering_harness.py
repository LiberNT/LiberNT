# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the ARM64 IPI ordering exact-source regression harness
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Usage: make_ipi_ordering_harness.py <ipi.c> <prelude.c> <main.c> <output.c>
# Each polling loop is copied character-for-character from the production file;
# only the harness shims and scenario driver surround the fragments.

import sys
from pathlib import Path

source_path, prelude_path, main_path, output_path = sys.argv[1:5]
text = Path(source_path).read_text(encoding='utf-8')


def while_end(source, start):
    i = start
    size = len(source)
    while i < size and source[i].isspace():
        i += 1
    if not source.startswith('while', i):
        raise ValueError('not at while')
    i += 5
    while i < size and source[i].isspace():
        i += 1
    if source[i] != '(':
        raise ValueError('while condition missing')
    depth = 0
    quote = None
    escaped = False
    while i < size:
        char = source[i]
        if quote:
            if escaped:
                escaped = False
            elif char == '\\':
                escaped = True
            elif char == quote:
                quote = None
        elif char in ('"', "'"):
            quote = char
        elif char == '(':
            depth += 1
        elif char == ')':
            depth -= 1
            if depth == 0:
                i += 1
                break
        i += 1
    while i < size and source[i].isspace():
        i += 1
    if i < size and source[i] == '{':
        depth = 0
        quote = None
        escaped = False
        while i < size:
            char = source[i]
            if quote:
                if escaped:
                    escaped = False
                elif char == '\\':
                    escaped = True
                elif char == quote:
                    quote = None
            elif char in ('"', "'"):
                quote = char
            elif char == '{':
                depth += 1
            elif char == '}':
                depth -= 1
                if depth == 0:
                    return i + 1
            i += 1
    else:
        while i < size:
            if source[i] == ';':
                return i + 1
            i += 1
    raise ValueError('unterminated while')


def extract_while(member, needles):
    positions = [(text.find(needle), needle) for needle in needles]
    positions = [(pos, needle) for pos, needle in positions if pos >= 0]
    if not positions:
        raise ValueError('needle not found for ' + member)
    pos, needle = min(positions)
    start = text.rfind('while', 0, pos)
    if start < 0:
        raise ValueError('start not found for ' + member)
    end = while_end(text, start)
    fragment = text[start:end]
    if needle not in fragment:
        raise ValueError('needle outside extracted fragment ' + member)
    return fragment


fragments = {
    'release': extract_while('release', (
        'ReadAcquire(&KiArm64IpiPacket.Release) == 0',
        'KiArm64IpiPacket.Release == 0')),
    'arrived': extract_while('arrived', (
        'ReadAcquire(&KiArm64IpiPacket.Arrived) != TargetCount',
        'KiArm64IpiPacket.Arrived != TargetCount')),
    'complete': extract_while('complete', (
        'ReadAcquire(&KiArm64IpiPacket.TargetCount) != 0',
        'KiArm64IpiPacket.TargetCount != 0')),
}

output = Path(prelude_path).read_text(encoding='utf-8')
output += '\nstatic VOID RunReleaseWait(VOID)\n{\n    ULONG SpinCount = 0;\n    LONG TargetCount = 1;\n    KAFFINITY Targets = 2;\n    UNREFERENCED_PARAMETER(TargetCount);\n    UNREFERENCED_PARAMETER(Targets);\n'
output += fragments['release']
output += '\n    WorkerDependentOperation();\n}\n'
output += '\nstatic VOID RunArrivedWait(VOID)\n{\n    ULONG SpinCount = 0;\n    LONG TargetCount = 1;\n    KAFFINITY Targets = 2;\n    UNREFERENCED_PARAMETER(Targets);\n'
output += fragments['arrived']
output += '\n    WorkerDependentOperation();\n}\n'
output += '\nstatic VOID RunCompletionWait(VOID)\n{\n    ULONG SpinCount = 0;\n    LONG TargetCount = 1;\n    KAFFINITY Targets = 2;\n    UNREFERENCED_PARAMETER(TargetCount);\n    UNREFERENCED_PARAMETER(Targets);\n'
output += fragments['complete']
output += '\n    WorkerDependentOperation();\n}\n'
output += Path(main_path).read_text(encoding='utf-8')
Path(output_path).write_text(output, encoding='utf-8')
