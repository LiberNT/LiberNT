#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A present racing the first lookup of the DWM window surface export still gets the export
# COPYRIGHT:   Copyright 2026 LiberNT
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

source = (pathlib.Path(args.root) / 'dll/directx/reactx/d3d9/present.cpp').read_text()
end = re.search(r'(?ms)^static\nPD9_GET_WINDOW_SURFACE\nD9WindowSurfaceExport\(VOID\)\n\{.*?^\}\n', source)
if not end:
    print('FAIL D9WindowSurfaceExport not found in present.cpp')
    sys.exit(1)
start = source.find('static PD9_GET_WINDOW_SURFACE D9WindowSurface;')
if start < 0 or start > end.start():
    start = end.start()
code = source[start:end.end()]

fixture = r'''
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
typedef int BOOL;
typedef unsigned char BOOLEAN;
typedef void VOID;
typedef void *PVOID, *HMODULE;
typedef unsigned short WORD;
typedef long HRESULT;
typedef const wchar_t *PCWSTR;
typedef const char *PCSTR;
#define TRUE 1
#define FALSE 0
#define CALLBACK
#define _In_
#define _Inout_
#define _Inout_opt_
#define _Out_opt_
#define MAKEINTRESOURCEA(Value) ((PCSTR)(uintptr_t)(Value))
typedef HRESULT (*PD9_GET_WINDOW_SURFACE)(void);
static constexpr WORD D9GetWindowSurfaceOrdinal = 100;

typedef struct { int State; } INIT_ONCE, *PINIT_ONCE;
#define INIT_ONCE_STATIC_INIT { 0 }
typedef BOOL (CALLBACK *PINIT_ONCE_FN)(PINIT_ONCE, PVOID, PVOID *);

static pthread_mutex_t Lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static int FirstInside, SecondWaiting, SecondReturned, Loads;
static HRESULT Export(void) { return 0; }
static char Module;

static void Signal(int *Flag)
{
    pthread_mutex_lock(&Lock);
    *Flag = 1;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Lock);
}

static BOOL InitOnceExecuteOnce(PINIT_ONCE Once, PINIT_ONCE_FN Function, PVOID Parameter, PVOID *Context)
{
    pthread_mutex_lock(&Lock);
    if (Once->State == 1)
    {
        SecondWaiting = 1;
        pthread_cond_broadcast(&Changed);
        while (Once->State != 2)
            pthread_cond_wait(&Changed, &Lock);
    }
    if (Once->State == 2)
    {
        pthread_mutex_unlock(&Lock);
        return TRUE;
    }
    Once->State = 1;
    pthread_mutex_unlock(&Lock);
    Function(Once, Parameter, Context);
    pthread_mutex_lock(&Lock);
    Once->State = 2;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Lock);
    return TRUE;
}

static HMODULE LoadLibraryW(PCWSTR Name)
{
    (void)Name;
    pthread_mutex_lock(&Lock);
    Loads++;
    FirstInside = 1;
    pthread_cond_broadcast(&Changed);
    while (!SecondWaiting && !SecondReturned)
        pthread_cond_wait(&Changed, &Lock);
    pthread_mutex_unlock(&Lock);
    return &Module;
}

static PVOID GetProcAddress(HMODULE Dll, PCSTR Name)
{
    (void)Dll;
    return Name == MAKEINTRESOURCEA(D9GetWindowSurfaceOrdinal) ? (PVOID)Export : NULL;
}

static void D9Trace(const wchar_t *Format, ...) { (void)Format; }
'''

harness = r'''
static PD9_GET_WINDOW_SURFACE First, Second;

static void *FirstCaller(void *Unused)
{
    (void)Unused;
    First = D9WindowSurfaceExport();
    return NULL;
}

static void *SecondCaller(void *Unused)
{
    (void)Unused;
    Second = D9WindowSurfaceExport();
    Signal(&SecondReturned);
    return NULL;
}

int main()
{
    pthread_t A, B;
    int Failures = 0;

    pthread_create(&A, NULL, FirstCaller, NULL);
    pthread_mutex_lock(&Lock);
    while (!FirstInside)
        pthread_cond_wait(&Changed, &Lock);
    pthread_mutex_unlock(&Lock);
    pthread_create(&B, NULL, SecondCaller, NULL);
    pthread_join(B, NULL);
    pthread_join(A, NULL);

    if (First != Export)
    {
        printf("FAIL the caller that looked the export up does not get it\n");
        Failures++;
    }
    if (Second != Export)
    {
        printf("FAIL a caller racing the lookup does not get the export\n");
        Failures++;
    }
    if (Loads != 1)
    {
        printf("FAIL dwmapi was loaded %d times\n", Loads);
        Failures++;
    }
    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / 'test.cpp'
    binary = pathlib.Path(temp) / 'test'
    path.write_text(fixture + code + '\n' + harness)
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-Wall', '-Wno-unused-function', '-pthread', '-o', str(binary),
                    str(path), '-lstdc++'], check=True)
    result = subprocess.run([str(binary)])
    raise SystemExit(result.returncode)
