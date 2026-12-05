# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Runs the LL/SC paths of the ARM64 outline atomics and checks their barriers
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--source', required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--objdump', required=True)
args = parser.parse_args()

OPS = ['CAS', 'SWP', 'LDADD', 'LDCLR', 'LDEOR', 'LDSET']
SIZES = [1, 2, 4, 8, 16]
MODELS = {1: '_relax', 2: '_acq', 3: '_rel', 4: '_acq_rel', 5: '_sync'}
CTYPES = {1: 'uint8_t', 2: 'uint16_t', 4: 'uint32_t', 8: 'uint64_t'}

failures = 0
checks = 0


def check(condition, message):
    global failures, checks
    checks += 1
    if not condition:
        failures += 1
        print('FAIL ' + message)


with tempfile.TemporaryDirectory(prefix='lse-atomics-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'ksarm64.h').write_text('')
    objects = []
    declarations = []
    calls = []
    for op in OPS:
        for size in SIZES:
            if size == 16 and op != 'CAS':
                continue
            for model, suffix in MODELS.items():
                name = '__aarch64_%s%d%s' % (op.lower(), size, suffix)
                obj = path / ('%s%d_%d.o' % (op, size, model))
                subprocess.run([args.cc, '-c', '-x', 'assembler-with-cpp', '-I', str(path),
                                '-DLSE_OP_%s' % op, '-DLSE_SIZE=%d' % size, '-DLSE_MODEL=%d' % model,
                                args.source, '-o', str(obj)], check=True)
                objects.append(str(obj))
                text = subprocess.run([args.objdump, '-d', str(obj)], capture_output=True, text=True,
                                      check=True).stdout
                barriers = len(re.findall(r'\bdmb\s+ish\b', text))
                returns = len(re.findall(r'\bret\b', text))
                if model in (4, 5):
                    check(barriers == returns, '%s: %d dmb ish for %d returns' % (name, barriers, returns))
                else:
                    check(barriers == 0, '%s: %d dmb ish in a %s helper' % (name, barriers, suffix))
                symbol = 'f_%s%d_%d' % (op, size, model)
                if size == 16:
                    declarations.append('extern unsigned __int128 %s(unsigned __int128, unsigned __int128, '
                                        'volatile unsigned __int128 *) __asm__("%s");' % (symbol, name))
                    calls.append('    {\n'
                                 '        volatile unsigned __int128 m = ((unsigned __int128)0x1111 << 64) | 0x2222;\n'
                                 '        unsigned __int128 e = m, d = ((unsigned __int128)0x3333 << 64) | 0x4444;\n'
                                 '        CHECK(%s(e, d, &m) == e && m == d, "%s hit");\n'
                                 '        CHECK(%s(e, e, &m) == d && m == d, "%s miss");\n'
                                 '    }' % (symbol, name, symbol, name))
                    continue
                ctype = CTYPES[size]
                if op == 'CAS':
                    declarations.append('extern %s %s(%s, %s, volatile %s *) __asm__("%s");'
                                        % (ctype, symbol, ctype, ctype, ctype, name))
                    calls.append('    {\n'
                                 '        volatile %s m = (%s)0x5a5a5a5a5a5a5a5aULL;\n'
                                 '        %s e = m, d = (%s)0xa5a5a5a5a5a5a5a5ULL;\n'
                                 '        CHECK(%s(e, d, &m) == e && m == d, "%s hit");\n'
                                 '        CHECK(%s(e, e, &m) == d && m == d, "%s miss");\n'
                                 '    }' % (ctype, ctype, ctype, ctype, symbol, name, symbol, name))
                    continue
                expression = {'SWP': 'v', 'LDADD': '(%s)(o + v)' % ctype, 'LDCLR': '(%s)(o & ~v)' % ctype,
                              'LDEOR': '(%s)(o ^ v)' % ctype, 'LDSET': '(%s)(o | v)' % ctype}[op]
                declarations.append('extern %s %s(%s, volatile %s *) __asm__("%s");'
                                    % (ctype, symbol, ctype, ctype, name))
                calls.append('    {\n'
                             '        volatile %s m = (%s)0x0f0f0f0f0f0f0f0fULL;\n'
                             '        %s o = m, v = (%s)0x3c3c3c3c3c3c3c3cULL;\n'
                             '        CHECK(%s(v, &m) == o && m == %s, "%s");\n'
                             '    }' % (ctype, ctype, ctype, ctype, symbol, expression, name))

    driver = path / 'driver.c'
    driver.write_text('#include <stdint.h>\n#include <stdio.h>\n'
                      'static unsigned Checks, Failures;\n'
                      '#define CHECK(e, n) do { Checks++; if (!(e)) { Failures++; printf("FAIL %s\\n", n); } } while (0)\n'
                      + '\n'.join(declarations) + '\nint main(void)\n{\n' + '\n'.join(calls)
                      + '\n    printf("%u %u\\n", Checks, Failures);\n    return Failures != 0;\n}\n')
    binary = path / 'driver'
    subprocess.run([args.cc, '-O1', str(driver)] + objects + ['-o', str(binary)], check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60)
    lines = result.stdout.strip().splitlines()
    for line in lines[:-1]:
        print(line)
    run_checks, run_failures = (int(x) for x in lines[-1].split())
    checks += run_checks
    failures += run_failures

print('lse-atomics: %d checks, %d failures' % (checks, failures))
sys.exit(1 if failures else 0)
