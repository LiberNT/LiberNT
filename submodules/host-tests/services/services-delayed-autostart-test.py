#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Delayed auto-start services wait out AutostartDelay instead of starting in the auto-start pass
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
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
source = (pathlib.Path(args.root) / 'base/system/services/database.c').read_text()

OPTIONAL = ['ScmIsDelayedAutoStart', 'ScmGetAutostartDelay', 'ScmStartDelayedAutoStartServices']
REQUIRED = ['ScmAutoStartServices']


def extract(name):
    match = re.search(r'(?m)^%s\(' % name, source)
    if match is None:
        return None
    lines = source[:match.start()].split('\n')[:-1]
    head = []
    while lines and lines[-1].strip() and not lines[-1].rstrip().endswith('*/') and not lines[-1].startswith('}'):
        head.insert(0, lines.pop())
    end = source.index('\n}\n', match.start()) + 3
    return '\n'.join(head) + '\n' + source[match.start():end]


bodies = []
defines = ''
for name in OPTIONAL + REQUIRED:
    body = extract(name)
    if body is None:
        if name in REQUIRED:
            print('FAIL %s not found in database.c' % name)
            sys.exit(1)
        continue
    defines += '#define HAVE_%s 1\n' % name
    bodies.append(body)

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef int BOOL;
typedef unsigned int DWORD, ULONG;
typedef int LONG;
typedef unsigned char BYTE, *LPBYTE;
typedef void VOID, *PVOID, *HANDLE, *HKEY;
typedef wchar_t WCHAR, *LPWSTR;
typedef const wchar_t *LPCWSTR, *PCWSTR;
#define TRUE 1
#define FALSE 0
#define _In_
#define ERROR_SUCCESS 0u
#define ERROR_FILE_NOT_FOUND 2u
#define REG_SZ 1u
#define REG_DWORD 4u
#define KEY_READ 0x20019u
#define HKEY_LOCAL_MACHINE ((HKEY)(long)0x80000002)
#define SERVICE_WIN32_OWN_PROCESS 0x10u
#define SERVICE_WIN32 0x30u
#define SERVICE_KERNEL_DRIVER 0x1u
#define SERVICE_AUTO_START 2u
#define SERVICE_DEMAND_START 3u
#define SERVICE_STOPPED 1u
#define SERVICE_RUNNING 4u
#define SERVICE_START_REASON_AUTO 2u
#define SERVICE_START_REASON_DELAYEDAUTO 0x10u
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define ASSERT(c) ((void)0)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - (size_t)&((t *)0)->f))
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Depth; } CRITICAL_SECTION;
static void EnterCriticalSection(CRITICAL_SECTION *Cs) { Cs->Depth++; }
static void LeaveCriticalSection(CRITICAL_SECTION *Cs) { Cs->Depth--; }
static HANDLE GetProcessHeap(void) { return NULL; }
static PVOID HeapAlloc(HANDLE h, DWORD f, size_t n) { (void)h; (void)f; return malloc(n); }
static BOOL HeapFree(HANDLE h, DWORD f, PVOID p) { (void)h; (void)f; free(p); return TRUE; }

typedef struct _SERVICE_GROUP
{
    LIST_ENTRY GroupListEntry;
    LPWSTR lpGroupName;
    DWORD TagCount;
    DWORD *TagArray;
} SERVICE_GROUP, *PSERVICE_GROUP;
typedef struct { DWORD dwServiceType; DWORD dwCurrentState; } SERVICE_STATUS;
typedef struct _SERVICE
{
    LIST_ENTRY ServiceListEntry;
    LPWSTR lpServiceName;
    PSERVICE_GROUP lpGroup;
    BOOL bDeleted;
    LONG RefCount;
    SERVICE_STATUS Status;
    DWORD dwStartType;
    DWORD dwTag;
    DWORD dwStartReason;
    BOOL ServiceVisited;
    DWORD DelayedValue;
    DWORD DelayedType;
    int Loads;
    DWORD LoadReason;
} SERVICE, *PSERVICE;

static CRITICAL_SECTION StartServiceCriticalSection;
static BOOL ScmInitialize = TRUE;
static LIST_ENTRY ServiceListHead;
static LIST_ENTRY GroupListHead;
static int SharedLocks, ExclusiveLocks, OpenKeys;
static DWORD ControlDelayValue, ControlDelayType;
static int ControlHasDelay;
static DWORD ScmGetSafeBootMode(void) { return 0; }
static DWORD ScmOpenSafeBootKey(DWORD Mode, HKEY *Key) { (void)Mode; *Key = NULL; return 0; }
static BOOL ScmIsSafeBootServiceAllowed(PSERVICE Service, HKEY Key) { (void)Service; (void)Key; return TRUE; }
static BOOL ScmIsDeferredDuringSetup(PSERVICE Service) { (void)Service; return FALSE; }
static PSERVICE ScmGetServiceEntryByName(LPCWSTR Name) { (void)Name; return NULL; }
static DWORD ScmWaitForDependency(PSERVICE Service) { (void)Service; return 0; }
static void ScmLockDatabaseShared(void) { SharedLocks++; }
static void ScmLockDatabaseExclusive(void) { ExclusiveLocks++; }
static void ScmUnlockDatabase(void) {}
static DWORD ScmReferenceService(PSERVICE Service) { return ++Service->RefCount; }
static DWORD ScmDereferenceService(PSERVICE Service) { return --Service->RefCount; }
static PSERVICE FindService(LPCWSTR Name);
static DWORD ScmOpenServiceKey(LPCWSTR Name, DWORD Access, HKEY *Key)
{
    (void)Access;
    *Key = FindService(Name);
    if (*Key == NULL)
        return ERROR_FILE_NOT_FOUND;
    OpenKeys++;
    return ERROR_SUCCESS;
}
static LONG RegOpenKeyExW(HKEY Root, LPCWSTR Path, DWORD Options, DWORD Access, HKEY *Key)
{
    (void)Options; (void)Access;
    if (Root != HKEY_LOCAL_MACHINE || wcscmp(Path, L"System\\CurrentControlSet\\Control") != 0)
        return ERROR_FILE_NOT_FOUND;
    *Key = &ControlDelayValue;
    OpenKeys++;
    return ERROR_SUCCESS;
}
static LONG RegQueryValueExW(HKEY Key, LPCWSTR Name, DWORD *Reserved, DWORD *Type, LPBYTE Data, DWORD *Size)
{
    (void)Reserved;
    if (Key == &ControlDelayValue)
    {
        if (!ControlHasDelay || wcscmp(Name, L"AutostartDelay") != 0)
            return ERROR_FILE_NOT_FOUND;
        *Type = ControlDelayType;
        memcpy(Data, &ControlDelayValue, sizeof(DWORD));
        *Size = sizeof(DWORD);
        return ERROR_SUCCESS;
    }
    if (wcscasecmp(Name, L"DelayedAutostart") != 0 || ((PSERVICE)Key)->DelayedType == 0)
        return ERROR_FILE_NOT_FOUND;
    *Type = ((PSERVICE)Key)->DelayedType;
    memcpy(Data, &((PSERVICE)Key)->DelayedValue, sizeof(DWORD));
    *Size = sizeof(DWORD);
    return ERROR_SUCCESS;
}
static LONG RegCloseKey(HKEY Key)
{
    if (Key != NULL)
        OpenKeys--;
    return 0;
}
static DWORD ScmLoadService(PSERVICE Service, DWORD argc, const PCWSTR *argv)
{
    (void)argc; (void)argv;
    Service->Loads++;
    Service->LoadReason = Service->dwStartReason;
    Service->Status.dwCurrentState = SERVICE_RUNNING;
    return ERROR_SUCCESS;
}
'''

harness = r'''
static int Failures;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); Failures++; } else printf("ok %s\n", m); } while (0)

static SERVICE Delayed, Regular, DelayedDemand, DelayedDriver, DelayedText;
static PSERVICE All[] = { &Delayed, &Regular, &DelayedDemand, &DelayedDriver, &DelayedText };

static PSERVICE FindService(LPCWSTR Name)
{
    for (size_t i = 0; i < sizeof(All) / sizeof(All[0]); i++)
        if (wcscmp(All[i]->lpServiceName, Name) == 0)
            return All[i];
    return NULL;
}

static void AddService(PSERVICE Service, LPWSTR Name, DWORD Type, DWORD Start, DWORD DelayedType, DWORD DelayedValue)
{
    memset(Service, 0, sizeof(*Service));
    Service->lpServiceName = Name;
    Service->Status.dwServiceType = Type;
    Service->Status.dwCurrentState = SERVICE_STOPPED;
    Service->dwStartType = Start;
    Service->DelayedType = DelayedType;
    Service->DelayedValue = DelayedValue;
    Service->ServiceListEntry.Blink = ServiceListHead.Blink;
    Service->ServiceListEntry.Flink = &ServiceListHead;
    ServiceListHead.Blink->Flink = &Service->ServiceListEntry;
    ServiceListHead.Blink = &Service->ServiceListEntry;
}

int main(void)
{
    ServiceListHead.Flink = ServiceListHead.Blink = &ServiceListHead;
    GroupListHead.Flink = GroupListHead.Blink = &GroupListHead;
    AddService(&Delayed, L"Delayed", SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START, REG_DWORD, 1);
    AddService(&Regular, L"Regular", SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START, 0, 0);
    AddService(&DelayedDemand, L"DelayedDemand", SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, REG_DWORD, 1);
    AddService(&DelayedDriver, L"DelayedDriver", SERVICE_KERNEL_DRIVER, SERVICE_AUTO_START, REG_DWORD, 1);
    AddService(&DelayedText, L"DelayedText", SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START, REG_SZ, 1);

    ScmAutoStartServices();
    CHECK(Delayed.Loads == 0, "a delayed auto-start service is not started in the auto-start pass");
    CHECK(Regular.Loads == 1 && Regular.LoadReason == SERVICE_START_REASON_AUTO, "a regular auto-start service is");
    CHECK(DelayedDriver.Loads == 1, "the delayed flag does not hold back a driver");
    CHECK(DelayedText.Loads == 1, "a delayed flag that is not a DWORD is ignored");
    CHECK(DelayedDemand.Loads == 0, "a demand-start service stays stopped");
    CHECK(OpenKeys == 0, "every service key opened is closed");

#ifdef HAVE_ScmGetAutostartDelay
    ControlHasDelay = 0;
    CHECK(ScmGetAutostartDelay() == 120000, "the delay defaults to 120 seconds");
    ControlHasDelay = 1;
    ControlDelayType = REG_DWORD;
    ControlDelayValue = 5000;
    CHECK(ScmGetAutostartDelay() == 5000, "Control\\AutostartDelay sets the delay");
    ControlDelayType = REG_SZ;
    CHECK(ScmGetAutostartDelay() == 120000, "an AutostartDelay that is not a DWORD is ignored");
    CHECK(OpenKeys == 0, "the Control key is closed");
#else
    CHECK(0, "the delay comes from Control\\AutostartDelay");
#endif

#ifdef HAVE_ScmStartDelayedAutoStartServices
    ScmStartDelayedAutoStartServices();
    CHECK(Delayed.Loads == 1 && Delayed.LoadReason == SERVICE_START_REASON_DELAYEDAUTO,
          "the delayed start runs the delayed service with the delayed start reason");
    CHECK(Regular.Loads == 1 && DelayedDriver.Loads == 1 && DelayedDemand.Loads == 0,
          "the delayed start leaves every other service alone");
    CHECK(Delayed.RefCount == 0 && Regular.RefCount == 0, "the delayed start drops every reference it took");
    CHECK(StartServiceCriticalSection.Depth == 0 && OpenKeys == 0, "the start lock and keys are released");
    ScmStartDelayedAutoStartServices();
    CHECK(Delayed.Loads == 1, "a delayed service already running is not started again");
#else
    CHECK(0, "delayed auto-start services are started after the delay");
#endif

    if (Failures)
        return 1;
    printf("PASS\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    c = pathlib.Path(tmp) / 't.c'
    exe = pathlib.Path(tmp) / 't'
    c.write_text(defines + fixture + '\n'.join(bodies) + harness)
    build = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(exe), str(c)],
                           capture_output=True, text=True)
    if build.returncode != 0:
        print('FAIL build\n' + build.stderr)
        sys.exit(1)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    print(run.stdout, end='')
    sys.exit(run.returncode)
