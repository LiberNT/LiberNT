/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PS/2 port driver refuses registry settings of another type
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/input/i8042prt/registry.c"
#include <hostrt.h>

#include "registry_query.h"

/* A debug build crashes on Ctrl+Scroll Lock by default */
#define CRASH_ON_CTRL_SCROLL (DBG ? 1 : 0)

static BOOLEAN Named(const UNICODE_STRING *String, PCWSTR Expected)
{
    return String->Buffer && String->Length == wcslen(Expected) * sizeof(WCHAR) &&
           !memcmp(String->Buffer, Expected, String->Length);
}

static void Read(PCWSTR Name, ULONG Type, const void *Data, ULONG Length, const char *Overran, const char *Lost)
{
    static WCHAR Path[] = L"S";
    UNICODE_STRING RegistryPath = { 2, 4, Path };
    /* The settings live in a zeroed driver extension, so the bytes around them are zero */
    struct { UCHAR Before[32]; I8042_SETTINGS Settings; UCHAR After[32]; } Slot;
    UCHAR Guard[32];
    I8042_SETTINGS *s = &Slot.Settings;
    NTSTATUS Status;

    memset(&Slot, 0, sizeof(Slot));
    memset(Guard, 0, sizeof(Guard));
    StoredName = Name;
    StoredType = Type;
    StoredLength = Length;
    memcpy(StoredData, Data, Length);
    Status = ReadRegistryEntries(&RegistryPath, s);
    HOST_CHECK_MSG(!memcmp(Slot.Before, Guard, sizeof(Guard)) && !memcmp(Slot.After, Guard, sizeof(Guard)), "%s", Overran);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && s->KeyboardDataQueueSize == 0x64 && s->MouseDataQueueSize == 0x64 &&
                   s->NumberOfButtons == 2 && s->SampleRate == 100 && s->CrashOnCtrlScroll == CRASH_ON_CTRL_SCROLL &&
                   Named(&s->KeyboardDeviceBaseName, L"KeyboardPort") && Named(&s->PointerDeviceBaseName, L"PointerPort"),
                   "%s", Lost);
}

int main(void)
{
    static const WCHAR One[] = L"1";
    static const ULONG Number = 0x00410041;

    Read(L"CrashOnCtrlScroll", REG_SZ, One, sizeof(One),
         "a string CrashOnCtrlScroll was written past the settings",
         "a string CrashOnCtrlScroll left the settings without their defaults");
    Read(L"KeyboardDeviceBaseName", REG_DWORD, &Number, sizeof(Number),
         "a number KeyboardDeviceBaseName was written past the settings",
         "a number KeyboardDeviceBaseName left the settings without their defaults");
    return HOST_CHECK_DONE();
}
