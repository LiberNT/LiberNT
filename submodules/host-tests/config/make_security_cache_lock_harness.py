# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the registry security-cache locking exact-source harness
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Usage: make_security_cache_lock_harness.py <cmkeysecurity.c> <prelude.c> <postlude.c> <output.c>
# The descriptor reader and set path are copied character-for-character from
# the production file; only the harness shims and scenario driver surround them.

import re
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


def extract_function(text, name):
    match = re.search(r'(?:static\s+)?NTSTATUS\s+(?:(?:NTAPI|CMAPI)\s+)?' + name + r'\s*\(', text)
    if not match:
        raise ValueError(name + ' not found')
    open_pos = text.index('{', match.end())
    end = brace_end(text, open_pos)
    return text[match.start():end]


get_name = None
get_body = None
for candidate in ('CmpGetKeySecurityDescriptorInternal', 'CmpGetKeySecurityDescriptor'):
    try:
        get_body = extract_function(source, candidate)
        get_name = candidate
        break
    except ValueError:
        pass
if get_body is None:
    raise ValueError('security descriptor reader not found')
get_body = get_body.replace(get_name, 'TestedGetKeySecurityDescriptor', 1)
has_lock_param = 'TRUE' if get_name.endswith('Internal') else 'FALSE'

set_body = extract_function(source, 'CmpSetSecurityDescriptor')
set_body = set_body.replace('CmpSetSecurityDescriptor', 'TestedSetSecurityDescriptor', 1)

wrapper = '''
static NTSTATUS CmpGetKeySecurityDescriptor(PCM_KEY_CONTROL_BLOCK Kcb, PSECURITY_DESCRIPTOR *Descriptor)
{
#if TESTED_HAS_LOCK_PARAM
    return TestedGetKeySecurityDescriptor(Kcb, Descriptor, FALSE);
#else
    return TestedGetKeySecurityDescriptor(Kcb, Descriptor);
#endif
}
'''

output = Path(prelude_path).read_text(encoding='utf-8')
output += '\n#define TESTED_HAS_LOCK_PARAM ' + has_lock_param + '\n'
output += '/* security descriptor reader extracted verbatim from ntos/config/cmkeysecurity.c */\n'
output += get_body
output += wrapper
output += '\n/* security descriptor set path extracted verbatim from ntos/config/cmkeysecurity.c */\n'
output += set_body
output += '\n/* deterministic harness */\n'
output += Path(postlude_path).read_text(encoding='utf-8')
Path(output_path).write_text(output, encoding='utf-8')
