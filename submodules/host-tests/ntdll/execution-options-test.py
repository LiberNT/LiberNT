# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Start a process with and without the keys of its execution options
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wchar.h>
#define _In_
#define _Out_
#define NTAPI
#define TRUE 1
#define FALSE 0
#define DPRINT1(...) ((void)0)
#define UNIMPLEMENTED ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_HANDLE ((NTSTATUS)0xC0000008)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define GENERIC_READ 0x80000000
enum { REG_DWORD = 4, KEY_ENUMERATE_SUB_KEYS = 8, OBJ_CASE_INSENSITIVE = 0x40, FLG_APPLICATION_VERIFIER = 0x100, FLG_HEAP_PAGE_ALLOCS = 0x02000000, FLG_HEAP_VALIDATE_PARAMETERS = 0x40 };
typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef uint8_t BOOLEAN;
typedef uint16_t WCHAR, *PWCHAR;
typedef uintptr_t ULONG_PTR;
typedef void *HANDLE, **PHANDLE, *PVOID;
typedef struct { uint16_t Length, MaximumLength; PWCHAR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { PUNICODE_STRING Name; HANDLE Root; } OBJECT_ATTRIBUTES, *POBJECT_ATTRIBUTES;
typedef struct { ULONG NtGlobalFlag, MinimumStackCommit; BOOLEAN ImageUsesLargePages; } PEB, *PPEB;
#define InitializeObjectAttributes(o, n, f, r, s) ((o)->Name = (n), (o)->Root = (r))
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static HANDLE Wow64ExecOptionsKey, ImageExecOptionsKey;
static UNICODE_STRING Wow64OptionsString, ImageExecOptionsString;
static ULONG RtlpDisableHeapLookaside, RtlpShutdownProcessFlags;
static PVOID InterlockedCompareExchangePointer(PVOID *p, PVOID v, PVOID c) { PVOID Old = *p; if (Old == c) *p = v; return Old; }
#define NtClose(h) ((void)0)

/* The kernel sets the handle to NULL before it looks for the key */
static NTSTATUS RootStatus, ImageStatus;
static int Opened;
#define ROOT ((HANDLE)0x10)
#define IMAGE ((HANDLE)0x14)
static NTSTATUS ZwOpenKey(PHANDLE h, ULONG a, POBJECT_ATTRIBUTES o)
{
    static const WCHAR Name[] = u"test.exe";
    NTSTATUS Status = o->Root ? ImageStatus : RootStatus;
    *h = NULL;
    if (o->Root && (o->Root != ROOT || o->Name->Length != 16 || memcmp(o->Name->Buffer, Name, 16))) Fail("opens another key");
    if (NT_SUCCESS(Status)) { *h = o->Root ? IMAGE : ROOT; if (o->Root) Opened++; }
    return Status;
}
static ULONG ImageFlag;
static NTSTATUS Query(HANDLE h, const wchar_t *n, void *b) { if (h != IMAGE) Fail("reads options from a handle that it does not have"); if (!wcscmp(n, L"GlobalFlag") && ImageFlag) { *(ULONG *)b = ImageFlag; return STATUS_SUCCESS; } return STATUS_OBJECT_NAME_NOT_FOUND; }
#define LdrQueryImageFileKeyOption(h, n, t, b, s, r) Query(h, n, b)
static int Verified, SystemWide;
static NTSTATUS LdrpInitializeApplicationVerifierPackage(HANDLE h, PPEB p, BOOLEAN w, BOOLEAN a) { if (h != (Opened ? IMAGE : NULL)) Fail("starts the verifier with a handle that it does not have"); Verified++; SystemWide = w; return STATUS_SUCCESS; }
'''

MAIN = r'''
static int Start(ULONG Flags, ULONG Expected, int Verifies)
{
    static WCHAR Path[] = u"\\??\\C:\\test.exe";
    UNICODE_STRING Name = {sizeof(Path) - 2, sizeof(Path), Path};
    PEB Peb = {Flags};
    HANDLE Key = ROOT;
    NTSTATUS Status = LdrpInitializeExecutionOptions(&Name, &Peb, &Key);
    if (Status) Fail("fails");
    if (Key != (Opened ? IMAGE : NULL)) Fail("gives back a handle that it does not have");
    if (Peb.NtGlobalFlag != Expected) Fail("sets other global flags");
    if (Verified != Verifies || SystemWide != (Verifies && !Opened)) Fail("starts the verifier for something else");
    return 0;
}
static int WithKey(void) { ImageFlag = FLG_HEAP_VALIDATE_PARAMETERS; return Start(0, FLG_HEAP_VALIDATE_PARAMETERS, 0); }
static int WithVerifier(void) { ImageFlag = FLG_HEAP_PAGE_ALLOCS; return Start(0, FLG_HEAP_PAGE_ALLOCS, 1); }
static int WithoutKey(void) { ImageStatus = STATUS_OBJECT_NAME_NOT_FOUND; return Start(FLG_HEAP_VALIDATE_PARAMETERS, FLG_HEAP_VALIDATE_PARAMETERS, 0); }
static int WithoutKeyVerifier(void) { ImageStatus = STATUS_OBJECT_NAME_NOT_FOUND; return Start(FLG_HEAP_PAGE_ALLOCS, FLG_HEAP_PAGE_ALLOCS, 1); }
static int WithoutRoot(void) { RootStatus = STATUS_OBJECT_NAME_NOT_FOUND; return Start(FLG_HEAP_VALIDATE_PARAMETERS, FLG_HEAP_VALIDATE_PARAMETERS, 0); }
static int RootRefused(void) { RootStatus = STATUS_ACCESS_DENIED; return Start(FLG_HEAP_PAGE_ALLOCS, FLG_HEAP_PAGE_ALLOCS, 1); }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child) { printf("a case could not run\n"); exit(2); }
    return Result;
}
static void Case(const char *Name, int (*Test)(void))
{
    pid_t Child;
    int Result;
    fflush(stdout);
    Child = fork();
    if (!Child) { alarm(10); Result = Test(); fflush(stdout); _exit(Result); }
    Result = WaitForCase(Child);
    if (WIFSIGNALED(Result)) printf("  ends with signal %d\n", WTERMSIG(Result));
    Cases++; if (Result) Failures++;
    printf("%s %s\n", Result ? "FAIL" : "ok  ", Name);
}
int main(void)
{
    Case("options for the image", WithKey);
    Case("options that start the verifier", WithVerifier);
    Case("no options for the image", WithoutKey);
    Case("no options for the image, verifier for all", WithoutKeyVerifier);
    Case("no key for options at all", WithoutRoot);
    Case("no access to the key for options, verifier for all", RootRefused);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'dll/ntdll/ldr/ldrinit.c').read_text(errors='replace').replace('\r\n', '\n')
code = [PREFIX] + [re.search(r'(?m)^NTSTATUS\nNTAPI\n' + name + r'\(.*?^\}\n', source, re.S).group(0) for name in ('LdrOpenImageFileOptionsKey', 'LdrpInitializeExecutionOptions')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-ftrivial-auto-var-init=pattern', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
