#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the registry defaults used when a display adapter starts
# COPYRIGHT:   Copyright 2026 Vivyy <21315274+enginelesscc@users.noreply.github.com>

import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=pathlib.Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "drivers/directx/dxgkrnl/display.c").read_text()
match = re.search(r"^static NTSTATUS\nDxgkpDisplaySeedDesktopSettings\(.*?^\}\n",
                  source, re.MULTILINE | re.DOTALL)
if not match:
    raise RuntimeError("Missing desktop settings initializer")

fixture = r"""
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <wchar.h>

typedef unsigned int ULONG;
typedef int NTSTATUS, BOOLEAN;
typedef void VOID;
typedef const wchar_t *PCWSTR, *UNICODE_STRING;
typedef struct { ULONG CommittedWidth, CommittedHeight, PostDisplayWidth, PostDisplayHeight; } ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { PCWSTR Name; ULONG Data; } VALUE;
typedef struct { VALUE Values[16]; ULONG Count, Writes; int FailWrite; NTSTATUS QueryError; } KEY, *HANDLE;
#define _In_
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL (-1)
#define STATUS_OBJECT_NAME_NOT_FOUND (-2)
#define STATUS_BUFFER_TOO_SMALL (-3)
#define STATUS_BUFFER_OVERFLOW (-4)
#define KeyValuePartialInformation 2
#define KeGetCurrentIrql() 0
#define PASSIVE_LEVEL 0
#define KeWaitForSingleObject(...) 0
#define KeReleaseMutex(...) ((void)0)
#define PAGED_CODE() ((void)0)
#define ASSERT(e) assert(e)
#define RtlInitUnicodeString(s,n) (*(s) = (n))

static VALUE *FindValue(KEY *key, PCWSTR name)
{
    for (ULONG i = 0; i < key->Count; ++i)
        if (!wcscmp(name, key->Values[i].Name))
            return &key->Values[i];
    return NULL;
}

static NTSTATUS DxgkpRegWriteDword(KEY *key, PCWSTR name, ULONG data)
{
    VALUE *v = FindValue(key, name);
    if (++key->Writes == (ULONG)key->FailWrite)
        return STATUS_UNSUCCESSFUL;
    if (!v)
    {
        assert(key->Count < RTL_NUMBER_OF(key->Values));
        v = &key->Values[key->Count++];
        v->Name = name;
    }
    v->Data = data;
    return STATUS_SUCCESS;
}

static NTSTATUS ZwQueryValueKey(KEY *key, UNICODE_STRING *name, int cls, void *buf, ULONG len, ULONG *size)
{
    assert(cls == KeyValuePartialInformation && !buf && !len && size);
    if (key->QueryError) return key->QueryError;
    if (!FindValue(key, *name)) return STATUS_OBJECT_NAME_NOT_FOUND;
    *size = sizeof(ULONG) * 4;
    return STATUS_BUFFER_TOO_SMALL;
}
"""

tests = r"""
int main(void)
{
    ADAPTER adapter = {1280, 800, 1920, 1080};
    KEY key = {0}, repaired = {0};
    ULONG writes;
    assert(DxgkpDisplaySeedDesktopSettings(&adapter, &key, 0) == STATUS_SUCCESS);
    assert(key.Count == 12);
    assert(FindValue(&key, L"DefaultSettings.XResolution")->Data == 1280);
    assert(FindValue(&key, L"DefaultSettings.YResolution")->Data == 800);
    assert(FindValue(&key, L"Attach.ToDesktop")->Data == 1);

    FindValue(&key, L"DefaultSettings.XResolution")->Data = 1024;
    FindValue(&key, L"Attach.RelativeX")->Data = 256;
    FindValue(&key, L"Attach.ToDesktop")->Data = 0;
    writes = key.Writes;
    assert(DxgkpDisplaySeedDesktopSettings(&adapter, &key, 1) == STATUS_SUCCESS);
    assert(key.Writes == writes);
    assert(FindValue(&key, L"DefaultSettings.XResolution")->Data == 1024);
    assert(FindValue(&key, L"Attach.RelativeX")->Data == 256);
    assert(FindValue(&key, L"Attach.ToDesktop")->Data == 0);

    for (int failure = 1; failure <= 12; ++failure)
    {
        repaired = (KEY){0};
        repaired.FailWrite = failure;
        assert(DxgkpDisplaySeedDesktopSettings(&adapter, &repaired, 0) == STATUS_UNSUCCESSFUL);
        assert(repaired.Count == (ULONG)(failure - 1));
        repaired.FailWrite = 0;
        assert(DxgkpDisplaySeedDesktopSettings(&adapter, &repaired, 1) == STATUS_SUCCESS);
        assert(repaired.Count == 12 && repaired.Writes == 13);
        assert(FindValue(&repaired, L"DefaultSettings.VRefresh")->Data == 60);
        assert(FindValue(&repaired, L"Attach.ToDesktop")->Data == 1);
    }
    key.QueryError = STATUS_UNSUCCESSFUL;
    assert(DxgkpDisplaySeedDesktopSettings(&adapter, &key, 1) == STATUS_UNSUCCESSFUL);
    assert(key.Writes == writes);
    assert(FindValue(&key, L"Attach.ToDesktop")->Data == 0);
    puts("desktop settings: existing values preserved, all 12 partial-write retries recovered");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as tmp:
    path = pathlib.Path(tmp) / "desktop.c"
    binary = path.with_suffix("")
    path.write_text(fixture + match.group() + tests)
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                    str(path), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
