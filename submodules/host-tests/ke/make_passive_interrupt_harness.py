# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the passive-interrupt exact-source regression harness
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Usage: make_passive_interrupt_harness.py <passint.c> <prelude.c> <postlude.c> <output.c>
# The implementation body is copied character-for-character from the production
# file starting at TAG_PASSIVE_INTERRUPT; only the harness shims surround it.

import sys
from pathlib import Path

source_path, prelude_path, postlude_path, output_path = sys.argv[1:5]
source = Path(source_path).read_text(encoding='utf-8')
start = source.index('#define TAG_PASSIVE_INTERRUPT')
body = source[start:]
prelude = Path(prelude_path).read_text(encoding='utf-8')
postlude = Path(postlude_path).read_text(encoding='utf-8')
Path(output_path).write_text(
    prelude +
    '\n/* passive-interrupt implementation extracted verbatim from ntos/ke/passint.c */\n' +
    body +
    '\n/* deterministic harness */\n' +
    postlude,
    encoding='utf-8')
