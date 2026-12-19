# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the ETW periodic-capture lifetime exact-source regression harness
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Usage: make_capture_harness.py <etwenable.c> <prelude.c> <main.c> <output.c>
# The three capture-lifetime functions are copied character-for-character from
# the production file; only the harness shims and scenario driver surround them.

import sys
import re
from pathlib import Path

source_path, prelude_path, main_path, output_path = sys.argv[1:5]
text = Path(source_path).read_text(encoding='utf-8')

out = [Path(prelude_path).read_text(encoding='utf-8'), '']
for name in ['EtwpPeriodicCaptureWorker', 'EtwpPeriodicCaptureDpc', 'EtwpStopPeriodicCapture']:
    match = re.search(r'((?:static\n)?VOID\n(?:NTAPI\n)?' + name + r'\(.*?\n\})\n', text, re.S)
    if not match:
        sys.exit('missing ' + name + ' in the production source')
    frag = match.group(1)
    if frag.startswith('static\n'):
        frag = frag[len('static\n'):]
    out.append(frag)
out.append('')
out.append(Path(main_path).read_text(encoding='utf-8'))
Path(output_path).write_text('\n'.join(out), encoding='utf-8')
