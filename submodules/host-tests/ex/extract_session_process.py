# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Extract ExpQuerySessionProcessInformation verbatim from the real exsysproc.c
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Usage: extract_session_process.py <exsysproc.c> <output.inc>
# The function body is copied character-for-character, so the test compiles the
# production implementation rather than a paraphrase of it.

import re
import sys

source_path, output_path = sys.argv[1:3]
source = open(source_path, encoding='utf-8').read()
match = re.search(r'NTSTATUS\s+NTAPI\s+ExpQuerySessionProcessInformation\s*\(', source)
if not match:
    raise SystemExit('ExpQuerySessionProcessInformation not found')
start = match.start()
brace = source.index('{', match.end())
depth = 0
end = None
for pos in range(brace, len(source)):
    if source[pos] == '{':
        depth += 1
    elif source[pos] == '}':
        depth -= 1
        if depth == 0:
            end = pos + 1
            break
if end is None:
    raise SystemExit('unterminated ExpQuerySessionProcessInformation')
with open(output_path, 'w', encoding='utf-8') as output:
    output.write('/* extracted verbatim from ntos/ex/exsysproc.c - do not edit */\n')
    output.write(source[start:end] + '\n')
