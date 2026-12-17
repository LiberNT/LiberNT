# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Extract NtfsFsdDeviceControl verbatim from the real ntfsinit.c for the host test
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Usage: extract_devctl.py <ntfsinit.c> <output.inc>
# The function body is copied character-for-character, so the test compiles the
# production implementation rather than a paraphrase of it.

import sys

def extract_function(text, name):
    marker = '\n' + name + '(_In_ PDEVICE_OBJECT'
    idx = text.index(marker) + 1
    start = text.rindex('_Function_class_', 0, idx)
    brace = text.index('{', idx)
    depth = 0
    i = brace
    while i < len(text):
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
        i += 1
    raise SystemExit('unbalanced braces in ' + name)

src = open(sys.argv[1]).read()
body = extract_function(src, 'NtfsFsdDeviceControl')
open(sys.argv[2], 'w').write('/* extracted verbatim from drivers/filesystems/ntfs_new/ntfsinit.c - do not edit */\n' + body + '\n')
