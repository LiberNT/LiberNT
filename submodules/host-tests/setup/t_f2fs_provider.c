/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the F2FS formatter dispatch without accessing a device.
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define _In_
#define _In_opt_
#define NTAPI
#define DPRINT1(...) ((void)0)
#define FALSE 0
typedef int BOOLEAN, NTSTATUS, MEDIA_TYPE, FMIFS_MEDIA_FLAG;
typedef uint64_t ULONGLONG;
typedef uint32_t ULONG;
typedef void *HMODULE, *PUNICODE_STRING;
typedef BOOLEAN (*PFMIFSCALLBACK)(int, ULONG, void *);
enum { STATUS_SUCCESS, STATUS_NOT_SUPPORTED, STATUS_UNSUCCESSFUL, DONE,
       FMIFS_REMOVABLE, FMIFS_HARDDISK, RemovableMedia, FixedMedia };

static int Modules, Calls, Notifications, MissingExport, Succeed, Name, Label;
static const ULONGLONG Sectors = UINT64_C(0x100000001);

static BOOLEAN
Notify(int command, ULONG unused, void *result)
{
    if (command != DONE || *(BOOLEAN *)result != Succeed)
        abort();
    ++Notifications;
    return 1;
}

static BOOLEAN
Format(PUNICODE_STRING name, PFMIFSCALLBACK callback, BOOLEAN quick, BOOLEAN compatible,
       MEDIA_TYPE media, PUNICODE_STRING label, ULONG cluster, ULONGLONG length)
{
    if (Modules != 1 || name != &Name || callback != Notify || !quick || compatible ||
        media != FixedMedia || label != &Label || cluster != 4096 || length != Sectors)
        abort();
    ++Calls;
    return Succeed;
}

static HMODULE
LoadLibraryW(const wchar_t *name)
{
    if (wcscmp(name, L"usit.dll") != 0)
        abort();
    ++Modules;
    return &Modules;
}

#define GetProcAddress(module, name) ((MissingExport || strcmp(name, "FormatEx") != 0) ? NULL : Format)
#define FreeLibrary(module) (--Modules)

#include "f2fs_provider.h"

static int Checks, Failures;

#define CHECK(expr) do { ++Checks; if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ++Failures; } } while (0)

int
main(void)
{
    for (int i = 0; i < 3; ++i)
    {
        MissingExport = i == 0;
        Succeed = i == 2;
        NTSTATUS expected = MissingExport ? STATUS_NOT_SUPPORTED :
                            Succeed ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
        NTSTATUS actual = FormatF2fsProvider(&Name, Sectors, FMIFS_HARDDISK, &Label, 1, 4096, Notify);

        CHECK(actual == expected);
        CHECK(Modules == 0);
        CHECK(Calls == i);
        CHECK(Notifications == i + 1);
    }
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
