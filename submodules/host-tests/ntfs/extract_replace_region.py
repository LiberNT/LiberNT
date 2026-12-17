# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Extract the attribute-replacement decision region verbatim from create.c
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Usage: extract_replace_region.py <create.c> <output.inc>
# The region spans the read-only overwrite check through the end of the
# hidden/system replacement check (when present), delimited by two stable
# comments. Both anchors exist in the unfixed and the fixed source, so the
# extraction succeeds in both and the test behaviorally distinguishes them:
# on the unfixed source the hidden/system rows of the decision matrix fail.

import sys

src = open(sys.argv[1]).read()

start_marker = '    /* A read-only file may still be opened'
end_marker = 'WOF FILE-provider files become ordinary files'

start = src.find(start_marker)
if start < 0:
    sys.stderr.write('FATAL: read-only check anchor not found - create.c layout changed, rebase the test\n')
    sys.exit(2)

wof = src.find(end_marker, start)
if wof < 0:
    sys.stderr.write('FATAL: WOF comment anchor not found - create.c layout changed, rebase the test\n')
    sys.exit(2)

# backtrack to the opening of the comment block containing the WOF text
end = src.rfind('    /*', start, wof)
if end <= start:
    sys.stderr.write('FATAL: WOF comment block start not found\n')
    sys.exit(2)

region = src[start:end].rstrip() + '\n'
open(sys.argv[2], 'w').write('/* extracted verbatim from drivers/filesystems/ntfs_new/create.c - do not edit */\n' + region)
print('extracted', region.count('\n'), 'lines')
