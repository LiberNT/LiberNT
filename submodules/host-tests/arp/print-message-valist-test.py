#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     PrintMessageV compiles with a non-pointer struct va_list and formats variadic arguments
# COPYRIGHT:   Copyright 2026 John Fabienke <jfabienke@arqitekta.com>

import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()

arp_source = (pathlib.Path(args.root) / 'base/applications/network/arp/arp.c').read_text()


def fail(what):
    print('FAIL ' + what)
    print('arp print message valist: FAIL')
    sys.exit(1)


m = re.search(r'(?ms)^VOID\nPrintMessageV\(.*?^\}\n', arp_source)
if m is None:
    fail('PrintMessageV found')
print_message_v = m.group(0)

fixture = r'''
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID;
typedef unsigned int DWORD;
typedef char *LPTSTR;
typedef void *HMODULE;

#define FORMAT_MESSAGE_ALLOCATE_BUFFER 0x00000100
#define FORMAT_MESSAGE_FROM_HMODULE    0x00000800
#define LANG_USER_DEFAULT              0x0400
#define _T(s) s

typedef struct {
    va_list inner;
    int started;
} struct_va_list;

#undef va_list
#undef va_start
#undef va_end
#define va_list struct_va_list
#define va_start(ap, last) do { __builtin_va_start((ap).inner, last); (ap).started = 1; } while (0)
#define va_end(ap) do { __builtin_va_end((ap).inner); (ap).started = 0; } while (0)

static int g_FailFormat;
static int g_PrintCalls;
static int g_FreeCalls;
static int g_VaStartedAtFormat;
static char g_LastOutput[128];
static void *g_LastAllocated;

static HMODULE GetModuleHandleW(const void *name)
{
    (void)name;
    return (HMODULE)(uintptr_t)0x1;
}

static DWORD FormatMessage(
    DWORD dwFlags,
    const void *lpSource,
    DWORD dwMessageId,
    DWORD dwLanguageId,
    LPTSTR lpBuffer,
    DWORD nSize,
    struct_va_list *Arguments)
{
    (void)dwFlags;
    (void)lpSource;
    (void)dwLanguageId;
    (void)nSize;
    g_VaStartedAtFormat = Arguments->started;
    if (g_FailFormat)
        return 0;
    const char *host = __builtin_va_arg(Arguments->inner, const char *);
    int val = __builtin_va_arg(Arguments->inner, int);
    char *buf = malloc(128);
    int len = snprintf(buf, 128, "msg=%u host=%s val=%d", dwMessageId, host, val);
    g_LastAllocated = buf;
    *(char **)lpBuffer = buf;
    return (DWORD)len;
}

static int _tprintf(const char *fmt, const char *s)
{
    g_PrintCalls++;
    snprintf(g_LastOutput, sizeof(g_LastOutput), fmt, s);
    return 0;
}

static void LocalFree(void *p)
{
    if (p == g_LastAllocated)
        g_FreeCalls++;
    free(p);
}
'''

driver = r'''
static int Checks, Failures;
#define CHECK(e, what) do { ++Checks; if (!(e)) { printf("FAIL %s\n", what); Failures++; } } while (0)

int main(void)
{
    g_FailFormat = 0;
    g_PrintCalls = 0;
    g_FreeCalls = 0;
    g_VaStartedAtFormat = 0;
    g_LastOutput[0] = '\0';
    g_LastAllocated = NULL;

    PrintMessageV(42, "10.0.2.2", 52);
    CHECK(g_VaStartedAtFormat == 1, "va_start initialized struct va_list before FormatMessage");
    CHECK(g_PrintCalls == 1, "PrintMessageV printed formatted message");
    CHECK(strcmp(g_LastOutput, "msg=42 host=10.0.2.2 val=52") == 0,
          "PrintMessageV forwarded variadic arguments accurately");
    CHECK(g_FreeCalls == 1, "PrintMessageV freed allocated message buffer");

    g_FailFormat = 1;
    g_PrintCalls = 0;
    g_FreeCalls = 0;
    g_VaStartedAtFormat = 0;
    PrintMessageV(99, "ignored", 0);
    CHECK(g_VaStartedAtFormat == 1, "va_start ran on failed FormatMessage path");
    CHECK(g_PrintCalls == 0, "failed FormatMessage does not print");
    CHECK(g_FreeCalls == 0, "failed FormatMessage does not free");

    printf("arp print message valist: %d checks, %d failed\n", Checks, Failures);
    return Failures != 0;
}
'''

def has_sanitizers(cc, tmpdir):
    probe_c = tmpdir / 'san_probe.c'
    probe_exe = tmpdir / 'san_probe'
    probe_c.write_text('int main(void) { return 0; }\n')
    res = subprocess.run(
        [cc, '-std=gnu11', '-fsanitize=address,undefined', '-o', str(probe_exe), str(probe_c)],
        capture_output=True, text=True,
    )
    return res.returncode == 0


with tempfile.TemporaryDirectory() as tmp:
    tmpdir = pathlib.Path(tmp)
    c = tmpdir / 'test.c'
    exe = tmpdir / 'test'
    c.write_text('#include <stdint.h>\n' + fixture + '\n' + print_message_v + '\n' + driver)

    build = subprocess.run(
        [args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-o', str(exe), str(c)],
        capture_output=True, text=True,
    )
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        fail('PrintMessageV compiled with non-pointer struct va_list')
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(run.stdout + run.stderr)
    if run.returncode != 0:
        print('arp print message valist: FAIL')
        sys.exit(1)

    if has_sanitizers(args.cc, tmpdir):
        san_exe = tmpdir / 'test_san'
        san_build = subprocess.run(
            [args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror',
             '-fsanitize=address,undefined', '-o', str(san_exe), str(c)],
            capture_output=True, text=True,
        )
        if san_build.returncode != 0:
            print(san_build.stdout + san_build.stderr)
            fail('PrintMessageV compiled with sanitizers')
        san_run = subprocess.run([str(san_exe)], capture_output=True, text=True)
        sys.stdout.write(san_run.stdout + san_run.stderr)
        if san_run.returncode != 0:
            print('arp print message valist (sanitizers): FAIL')
            sys.exit(1)

print('arp print message valist: PASS')
