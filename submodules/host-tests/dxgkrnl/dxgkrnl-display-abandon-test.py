# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A failed display registration gives back only its own session claim, whatever the abandon request returns
# COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)
claim = (root / 'drivers/directx/dxgkrnl/displayclaim.c').read_text()
claim = claim[claim.index('#include "displayclaim.h"') + len('#include "displayclaim.h"'):]
header = (root / 'drivers/directx/dxgkrnl/displayclaim.h').read_text().replace('#pragma once', '')
device = (root / 'subsystems/win/win32k/gdi/eng/device.c').read_text()
start = device.index('static\nVOID\nEngpAbandonGraphicsDeviceInSession(')
abandon = device[start:device.index('\n}\n', start) + 3]

fixture = r'''
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wchar.h>
#define VOID void
#define _In_
#define _Out_
#define _In_opt_
#define _Out_opt_
#define _Inout_
#define TRUE 1
#define FALSE 0
#define MAXULONG 0xFFFFFFFFu
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); fflush(stdout); _exit(1); } } while (0)
#define ASSERT(x) CHECK(x)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define ERR(...) ((void)0)
typedef unsigned char BOOLEAN;
typedef uint32_t ULONG, *PULONG, DWORD;
typedef uintptr_t ULONG_PTR;
typedef void *PVOID, *HANDLE, *PDEVICE_OBJECT;
typedef const wchar_t *PCWSTR;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { ULONG bEnable; ULONG bSuccess; } VIDEO_DEVICE_SESSION_STATUS;
#define ERROR_SUCCESS 0u
#define ERROR_INVALID_FUNCTION 1u
#define ERROR_NOT_ENOUGH_MEMORY 8u
#define ERROR_INVALID_PARAMETER 87u
#define ERROR_INSUFFICIENT_BUFFER 122u
#define ERROR_DEV_NOT_EXIST 55u
#define ERROR_INVALID_HANDLE 6u
#define IOCTL_VIDEO_USE_DEVICE_IN_SESSION 0x230028u
#define IOCTL_VIDEO_LIBERNT_ABANDON_SESSION_CLAIM 0x2324c0u
static const char *Scenario = "setup";
static void InitializeListHead(PLIST_ENTRY H) { H->Flink = H->Blink = H; }
static void InsertTailList(PLIST_ENTRY H, PLIST_ENTRY E) { E->Flink = H; E->Blink = H->Blink; H->Blink->Flink = E; H->Blink = E; }
static void RemoveEntryList(PLIST_ENTRY E) { E->Blink->Flink = E->Flink; E->Flink->Blink = E->Blink; }

@HEADER@
@CLAIM@

typedef struct { int Live; } OWNER;
static int Held, SessionUp[16], Signalled, Disables, Abandons;
static long Refs;
static ULONG_PTR OpLock(PVOID C) { (void)C; CHECK(!Held); Held = 1; return 1; }
static VOID OpUnlock(PVOID C, ULONG_PTR T) { (void)C; (void)T; CHECK(Held); Held = 0; }
static BOOLEAN OpOwnerLive(PVOID C, PVOID O) { (void)C; return ((OWNER *)O)->Live; }
static BOOLEAN OpSessionLive(PVOID C, ULONG S) { (void)C; return S < 16 && SessionUp[S]; }
static VOID OpRef(PVOID C, PVOID A) { (void)C; (void)A; Refs++; }
static VOID OpDeref(PVOID C, PVOID A) { (void)C; (void)A; CHECK(--Refs >= 0); }
static const DXGKP_CLAIM_OPS Ops = { OpLock, OpUnlock, OpOwnerLive, OpSessionLive, OpRef, OpDeref };

static DXGKP_CLAIM_TABLE Table;
static DXGKP_DISPLAY_CLAIM X;
static OWNER Owner = { 1 };
static int ThreadA, ThreadB, Pool;
static PVOID Current;
static ULONG CurrentSession = 5;
static int Legacy;
static DWORD AbandonError;

static void EngpTestSignal(PCWSTR Name) { CHECK(wcscmp(Name, L"LiberNTDisplayClaimAbandoned") == 0); Signalled++; }

static DWORD EngDeviceIoControl(HANDLE Device, DWORD Code, PVOID In, DWORD InSize, PVOID Out, DWORD OutSize, DWORD *Returned)
{
    VIDEO_DEVICE_SESSION_STATUS *Status = Out;
    (void)Device; (void)In;
    CHECK(InSize == sizeof(*Status) && OutSize == sizeof(*Status) && In == Out);
    if (Code == IOCTL_VIDEO_LIBERNT_ABANDON_SESSION_CLAIM)
    {
        Abandons++;
        if (Legacy) return ERROR_INVALID_FUNCTION;
        if (AbandonError != ERROR_SUCCESS) return AbandonError;
        Status->bSuccess = DxgkpClaimRollback(&Table, &X, Current);
        *Returned = sizeof(*Status);
        return ERROR_SUCCESS;
    }
    CHECK(Code == IOCTL_VIDEO_USE_DEVICE_IN_SESSION && Status->bEnable == FALSE);
    Disables++;
    Status->bSuccess = DxgkpClaimDisable(&Table, &X, CurrentSession);
    *Returned = sizeof(*Status);
    return ERROR_SUCCESS;
}

@ABANDON@

static void Reset(const char *Name, int AsLegacy, DWORD Error)
{
    Scenario = Name;
    CHECK(Refs == 0);
    memset(&X, 0, sizeof(X));
    X.SessionId = MAXULONG;
    DxgkpClaimTableInitialize(&Table, &Ops, NULL);
    DxgkpClaimLink(&Table, &X, &Pool);
    memset(SessionUp, 0, sizeof(SessionUp));
    SessionUp[5] = 1;
    Signalled = Disables = Abandons = 0;
    Legacy = AsLegacy;
    AbandonError = Error;
}

static void Finish(void) { DxgkpClaimUnlink(&Table, &X); CHECK(Refs == 0); }

int main(void)
{
    static const DWORD TransportErrors[] = { ERROR_NOT_ENOUGH_MEMORY, ERROR_INVALID_PARAMETER, ERROR_INSUFFICIENT_BUFFER,
                                             ERROR_DEV_NOT_EXIST, ERROR_INVALID_HANDLE, 0xC0000001u };
    unsigned I;
    ULONG S;

    Reset("supported-fresh-claim", 0, ERROR_SUCCESS);
    Current = &ThreadA;
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &ThreadA, &Owner, TRUE) == DxgkpClaimGranted);
    EngpAbandonGraphicsDeviceInSession(NULL);
    CHECK(Abandons == 1 && Disables == 0 && Signalled == 1 && DxgkpClaimQuery(&Table, &X, NULL) == DxgkpClaimNone);
    Finish();

    Reset("supported-failed-committed-repeat", 0, ERROR_SUCCESS);
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &ThreadA, &Owner, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimCommit(&Table, &X, 5, &ThreadA));
    Current = &ThreadB;
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &ThreadB, &Owner, TRUE) == DxgkpClaimRepeat);
    EngpAbandonGraphicsDeviceInSession(NULL);
    CHECK(Abandons == 1 && Disables == 0 && Signalled == 0);
    CHECK(DxgkpClaimQuery(&Table, &X, &S) == DxgkpClaimCommitted && S == 5);
    Finish();

    for (I = 0; I < sizeof(TransportErrors) / sizeof(TransportErrors[0]); I++)
    {
        Reset("supported-transport-error-keeps-committed", 0, TransportErrors[I]);
        CHECK(DxgkpClaimAcquire(&Table, &X, 5, &ThreadA, &Owner, TRUE) == DxgkpClaimGranted);
        CHECK(DxgkpClaimCommit(&Table, &X, 5, &ThreadA));
        Current = &ThreadB;
        CHECK(DxgkpClaimAcquire(&Table, &X, 5, &ThreadB, &Owner, TRUE) == DxgkpClaimRepeat);
        EngpAbandonGraphicsDeviceInSession(NULL);
        CHECK(Abandons == 1 && Disables == 0 && Signalled == 0);
        CHECK(DxgkpClaimQuery(&Table, &X, &S) == DxgkpClaimCommitted && S == 5);
        Finish();

        Reset("supported-transport-error-keeps-provisional", 0, TransportErrors[I]);
        Current = &ThreadA;
        CHECK(DxgkpClaimAcquire(&Table, &X, 5, &ThreadA, &Owner, TRUE) == DxgkpClaimGranted);
        EngpAbandonGraphicsDeviceInSession(NULL);
        CHECK(Abandons == 1 && Disables == 0 && DxgkpClaimQuery(&Table, &X, NULL) == DxgkpClaimProvisional);
        CHECK(DxgkpClaimOwnerExit(&Table, &Owner) == 1);
        Finish();
    }

    Reset("legacy-falls-back-to-disable", 1, ERROR_SUCCESS);
    Current = &ThreadA;
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &ThreadA, &Owner, TRUE) == DxgkpClaimGranted);
    EngpAbandonGraphicsDeviceInSession(NULL);
    CHECK(Abandons == 1 && Disables == 1 && Signalled == 0 && DxgkpClaimQuery(&Table, &X, NULL) == DxgkpClaimNone);
    Finish();

    printf("dxgkrnl.display_abandon: all scenarios passed\n");
    return 0;
}
'''

mutations = [
    ('fallback-on-any-error', '    if (Error != ERROR_INVALID_FUNCTION)\n    {', '    if (FALSE)\n    {'),
    ('no-legacy-fallback', '    if (Error != ERROR_INVALID_FUNCTION)\n    {', '    if (TRUE)\n    {'),
]

def build_and_run(path, text, name):
    source = fixture.replace('@HEADER@', header).replace('@CLAIM@', claim).replace('@ABANDON@', text)
    (path / f'{name}.c').write_text(source)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-Wno-unused-function', '-Wno-unused-but-set-variable',
                    str(path / f'{name}.c'), '-o', str(path / name)], check=True)
    return subprocess.run([str(path / name)], capture_output=True, text=True, timeout=60)

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    result = build_and_run(path, abandon, 'test')
    print(result.stdout, end='')
    if result.returncode != 0:
        raise SystemExit(result.returncode)
    for name, old, new in mutations:
        assert abandon.count(old) == 1, name
        mutant = build_and_run(path, abandon.replace(old, new), 'mutant')
        if mutant.returncode == 0:
            raise SystemExit(f'mutation {name} survived')
        print(f'mutation {name} killed: {mutant.stdout.strip().splitlines()[-1]}')
