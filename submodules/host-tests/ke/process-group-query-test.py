# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the kernel32 group query against the native minimum length check
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (args.root / 'dll/win32/kernel32/client/GetProcessGroupAffinity.c').read_text()
fixture = r"""
#include <assert.h>
#include <stddef.h>
typedef int BOOL, NTSTATUS, HANDLE;
typedef unsigned int ULONG;
typedef unsigned short USHORT;
#define WINAPI
#define DECLSPEC_HOTPATCH
#define NT_SUCCESS(s) ((s) >= 0)
enum { FALSE, TRUE, ProcessGroupInformation, ERROR_NOACCESS, ERROR_INSUFFICIENT_BUFFER };
enum { STATUS_INFO_LENGTH_MISMATCH = -1, STATUS_BUFFER_TOO_SMALL = -2, STATUS_INVALID_HANDLE = -3 };
static int error;
static void SetLastError(int e) { error = e; }
static void BaseSetLastNTError(int s) { error = s == STATUS_BUFFER_TOO_SMALL ? ERROR_INSUFFICIENT_BUFFER : s; }
static NTSTATUS NtQueryInformationProcess(HANDLE p, int q, USHORT *a, ULONG bytes, ULONG *used)
{
    assert(q == ProcessGroupInformation);
    if (bytes < sizeof(*a)) return STATUS_INFO_LENGTH_MISMATCH;
    if (!p) return STATUS_INVALID_HANDLE;
    *used = sizeof(*a);
    a[0] = 0;
    return 0;
}
"""
cases = r"""
int main(void)
{
    USHORT count = 0, groups[] = {42, 43};
    assert(!GetProcessGroupAffinity(1, &count, NULL));
    assert(error == ERROR_INSUFFICIENT_BUFFER && count == 1);
    assert(GetProcessGroupAffinity(1, &count, groups));
    assert(count == 1 && groups[0] == 0 && groups[1] == 43);
    groups[0] = 42;
    count = 0;
    assert(!GetProcessGroupAffinity(1, &count, groups));
    assert(error == ERROR_INSUFFICIENT_BUFFER && count == 1 && groups[0] == 42);
    count = 0;
    assert(!GetProcessGroupAffinity(0, &count, NULL));
    assert(error == STATUS_INVALID_HANDLE && !count);
    assert(!GetProcessGroupAffinity(1, NULL, groups) && error == ERROR_NOACCESS);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as directory:
    binary = Path(directory) / 'test'
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Werror', '-x', 'c', '-', '-o', binary],
                   input=fixture + source[source.index('BOOL WINAPI'):] + cases, text=True, check=True)
    subprocess.run([binary], check=True)
