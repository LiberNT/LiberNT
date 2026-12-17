# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the PoFx relation lifetime exact-source regression harness
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Usage: make_relation_harness.py <pofx.c> <prelude.c> <main.c> <output.c>
# PopFxReferenceHandle and the two relation operations are copied
# character-for-character from the production file; only the harness shims
# and scenario driver surround the fragments.

import sys
import re
from pathlib import Path

source_path, prelude_path, main_path, output_path = sys.argv[1:5]
text = Path(source_path).read_text(encoding='utf-8')

out = [Path(prelude_path).read_text(encoding='utf-8'), '']
patterns = [
    ('PopFxReferenceHandle', r'static\nPROS_PO_FX_HANDLE\nPopFxReferenceHandle\(.*?\n\}\n'),
    ('PoFxAddComponentRelation', r'NTSTATUS\nNTAPI\nPoFxAddComponentRelation\(.*?\n\}\n'),
    ('PoFxRemoveComponentRelation', r'NTSTATUS\nNTAPI\nPoFxRemoveComponentRelation\(.*?\n\}\n'),
]
for name, pattern in patterns:
    match = re.search(pattern, text, re.S)
    if not match:
        sys.exit('missing ' + name + ' in the production source')
    frag = match.group(0)
    if frag.startswith('static\n'):
        frag = frag[len('static\n'):]
    out.append(frag)
    out.append('')
out.append(Path(main_path).read_text(encoding='utf-8'))
Path(output_path).write_text('\n'.join(out), encoding='utf-8')
