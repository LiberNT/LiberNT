# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the resource-list size exact-source regression harness
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Usage: make_reslist_harness.py <cmreslist.h> <iorsrc.c> <prelude.c> <main.c> <output.c>
# The two descriptor walkers are copied character-for-character from the real
# SDK helper header and PnpDetermineResourceListSize character-for-character
# from the production iorsrc.c; only the shim layer and the scenario driver
# surround the fragments.

import sys
import re
from pathlib import Path

header_path, source_path, prelude_path, main_path, output_path = sys.argv[1:6]

out = [Path(prelude_path).read_text(encoding='utf-8'), '']

header = Path(header_path).read_text(encoding='utf-8')
for name in ['CmiGetNextPartialDescriptor', 'CmiGetNextResourceDescriptor']:
    match = re.search(r'(FORCEINLINE\nPCM_\w+\n' + name + r'\(.*?\n\})\n', header, re.S)
    if not match:
        sys.exit('missing ' + name + ' in the SDK helper header')
    out.append(match.group(1))
    out.append('')

text = Path(source_path).read_text(encoding='utf-8')
match = re.search(r'ULONG\nNTAPI\nPnpDetermineResourceListSize\(.*?\n\}\n', text, re.S)
if not match:
    sys.exit('missing PnpDetermineResourceListSize in the production source')
out.append(match.group(0))
out.append('')
out.append(Path(main_path).read_text(encoding='utf-8'))
Path(output_path).write_text('\n'.join(out), encoding='utf-8')
