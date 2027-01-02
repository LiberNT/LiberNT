/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PCI start lists on a QEMU bridge, a pinless endpoint and a line interrupt endpoint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <winuser.h>
#include <cfgmgr32.h>
#include "../kmtest/kmtest.h"
#include "IoPciStartLists.h"

static const EXPECTED_RESOURCE Bridge[] =
{
    {CmResourceTypeMemory, IO_RESOURCE_PREFERRED, 0x80, 0x100, 0x100, MAXULONGLONG},
    PCI_TAG(0),
    {CmResourceTypeMemory, 0, 0x40, 0x200000, 0x200000, MAXULONG},
    PCI_TAG(7),
    {CmResourceTypeMemory, 0, 0x44, 0, 0x100000, MAXULONGLONG},
    PCI_TAG(8),
    {CmResourceTypePort, 0, 0xa1, 0, 1, 0xffff},
    PCI_TAG(9),
    {CmResourceTypeNull, 0, 0, 0, 0, 0}
};

static const EXPECTED_RESOURCE Pinless[] =
{
    PCI_FIXED(CmResourceTypeMemory, 0x80, 0x1000),
    PCI_ALT(CmResourceTypeMemory, 0x80, 0x1000, 0x1000, MAXULONG),
    PCI_TAG(0),
    PCI_FIXED(CmResourceTypePort, 0x131, 0x100),
    PCI_ALT(CmResourceTypePort, 0x131, 0x100, 0x100, MAXULONG),
    PCI_TAG(1)
};

static const EXPECTED_RESOURCE Xhci[] =
{
    PCI_FIXED(CmResourceTypeMemory, 0x80, 0x4000),
    PCI_ALT(CmResourceTypeMemory, 0x80, 0x4000, 0x4000, MAXULONGLONG),
    PCI_TAG(0),
    {CmResourceTypeInterrupt, 0, 0, 0, 0, 0}
};

typedef struct _FIXTURE
{
    PCWSTR Prefix;
    ULONG Bus;
    ULONG Slot;
    const EXPECTED_RESOURCE *Expected;
    ULONG Count;
} FIXTURE;

static ULONG
ReadCapture(HKEY Key, PCWSTR Name, PVOID Buffer, ULONG Size)
{
    DWORD Type, Length = Size;
    LONG Error = RegQueryValueExW(Key, Name, NULL, &Type, Buffer, &Length);

    ok(!Error && Type == REG_BINARY, "Missing %ls capture, error %ld\n", Name, Error);
    return !Error && Type == REG_BINARY ? Length : 0;
}

static VOID
CheckStart(HKEY Key, const FIXTURE *Test)
{
    PCI_CAPTURE Cached, Raw, Translated;
    ULONG Size, RawSize, TranslatedSize;
    UCHAR Pin;
    BOOLEAN Valid;

    Size = ReadCapture(Key, L"Pin", &Pin, sizeof(Pin));
    ok(Size == sizeof(Pin) && Pin == (Test->Expected == Pinless ? 0 : 1), "Unexpected interrupt pin\n");
    Size = ReadCapture(Key, L"Filtered", &Cached, sizeof(Cached));
    CheckRequirements(&Cached, Size, Test->Bus, Test->Slot, Test->Expected, Test->Count, FALSE);
    Size = ReadCapture(Key, L"Cached", &Cached, sizeof(Cached));
    Valid = CheckRequirements(&Cached, Size, Test->Bus, Test->Slot, Test->Expected, Test->Count, TRUE);
    RawSize = ReadCapture(Key, L"Raw", &Raw, sizeof(Raw));
    TranslatedSize = ReadCapture(Key, L"Translated", &Translated, sizeof(Translated));
    CheckAssignment(&Raw.Resources, RawSize, Test->Bus, Test->Expected, Test->Count, Valid ? &Cached.Requirements : NULL, FALSE);
    CheckAssignment(&Translated.Resources, TranslatedSize, Test->Bus, Test->Expected, Test->Count, Valid ? &Cached.Requirements : NULL, TRUE);
    if (Test->Expected != Xhci)
        ok(RawSize && RawSize == TranslatedSize && !memcmp(&Raw, &Translated, RawSize), "Raw and translated lists differ\n");
}

static BOOLEAN
Succeeded(CONFIGRET Result, PCSTR Operation)
{
    ok(Result == CR_SUCCESS, "%s returned %lx\n", Operation, Result);
    return Result == CR_SUCCESS;
}

static VOID
Restart(HKEY Key, DEVINST Node, const FIXTURE *Test)
{
    static WCHAR Name[] = L"KmtIoPciStartLists\0";
    BOOLEAN Unbound = Test->Expected == Pinless;
    ULONG Property = Unbound ? CM_DRP_SERVICE : CM_DRP_LOWERFILTERS;
    WCHAR Existing[2];
    ULONG Flags = 0, Zero = 0, Status, Problem, Size = sizeof(Existing);
    CONFIGRET Result;
    BOOLEAN Installed, Enabled, HaveFlags = FALSE;

    if (!Succeeded(CM_Get_DevNode_Status(&Status, &Problem, Node, 0), "status"))
        return;
    if (Unbound ? Problem != CM_PROB_FAILED_INSTALL : !(Status & DN_STARTED))
    {
        ok(FALSE, "Unexpected initial status %lx problem %lu\n", Status, Problem);
        return;
    }
    Result = CM_Get_DevNode_Registry_PropertyW(Node, Property, NULL, Existing, &Size, 0);
    ok(Result == CR_NO_SUCH_VALUE, "Expected absent property %lu, got %lx\n", Property, Result);
    if (Result != CR_NO_SUCH_VALUE)
        return;
    if (Unbound)
    {
        Size = sizeof(Flags);
        Result = CM_Get_DevNode_Registry_PropertyW(Node, CM_DRP_CONFIGFLAGS, NULL, &Flags, &Size, 0);
        HaveFlags = Result == CR_SUCCESS;
        if (Result != CR_NO_SUCH_VALUE && !Succeeded(Result, "read flags"))
            return;
    }
    if (!Succeeded(CM_Disable_DevNode(Node, CM_DISABLE_UI_NOT_OK), "disable"))
        return;
    Installed = Succeeded(CM_Set_DevNode_Registry_PropertyW(Node, Property, Name, sizeof(Name) - (Unbound ? sizeof(WCHAR) : 0), 0), "install");
    if (Installed && Unbound)
        Succeeded(CM_Set_DevNode_Registry_PropertyW(Node, CM_DRP_CONFIGFLAGS, &Zero, sizeof(Zero), 0), "clear flags");
    Enabled = Succeeded(CM_Enable_DevNode(Node, 0), "enable");
    if (Installed && Enabled)
    {
        if (Unbound)
            Succeeded(CM_Setup_DevNode(Node, CM_SETUP_DEVNODE_READY), "setup");
        if (Succeeded(CM_Get_DevNode_Status(&Status, &Problem, Node, 0), "status"))
            ok((Status & DN_STARTED) && !Problem, "After enable status %lx problem %lu\n", Status, Problem);
        CheckStart(Key, Test);
        Succeeded(CM_Disable_DevNode(Node, CM_DISABLE_UI_NOT_OK), "detach");
    }
    if (Installed)
    {
        Succeeded(CM_Set_DevNode_Registry_PropertyW(Node, Property, NULL, 0, 0), "remove");
        if (Unbound)
            Succeeded(CM_Set_DevNode_Registry_PropertyW(Node, CM_DRP_CONFIGFLAGS, HaveFlags ? &Flags : NULL, HaveFlags ? sizeof(Flags) : 0, 0), "restore flags");
        Succeeded(CM_Enable_DevNode(Node, 0), "restore");
    }
}

static VOID
RunFixture(PWSTR Ids, const FIXTURE *Test)
{
    static const WCHAR Path[] = L"SOFTWARE\\KmtIoPciStartLists";
    DEVINST Node;
    ULONG Size, Bus, Address;
    DWORD Disposition;
    HKEY Key;
    LONG Error;

    trace("Checking PCI %lu:%lx.0\n", Test->Bus, Test->Slot);
    for (PWSTR Id = Ids; *Id; Id += wcslen(Id) + 1)
    {
        if (_wcsnicmp(Id, Test->Prefix, wcslen(Test->Prefix)) != 0 || CM_Locate_DevNodeW(&Node, Id, 0))
            continue;
        Size = sizeof(Bus);
        if (CM_Get_DevNode_Registry_PropertyW(Node, CM_DRP_BUSNUMBER, NULL, &Bus, &Size, 0) || Bus != Test->Bus)
            continue;
        Size = sizeof(Address);
        if (CM_Get_DevNode_Registry_PropertyW(Node, CM_DRP_ADDRESS, NULL, &Address, &Size, 0) || Address != Test->Slot << 16)
            continue;
        Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, REG_OPTION_VOLATILE, KEY_READ, NULL, &Key, &Disposition);
        ok(!Error && Disposition == REG_CREATED_NEW_KEY, "Cannot create capture key, error %ld\n", Error);
        if (Error)
            return;
        if (Disposition == REG_CREATED_NEW_KEY)
            Restart(Key, Node, Test);
        RegCloseKey(Key);
        if (Disposition == REG_CREATED_NEW_KEY)
        {
            Error = RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path);
            ok_eq_long(Error, ERROR_SUCCESS);
        }
        return;
    }
    ok(FALSE, "Missing %ls at %lu:%lx.0\n", Test->Prefix, Test->Bus, Test->Slot);
}

START_TEST(IoPciStartLists)
{
    static const FIXTURE Tests[] =
    {
        {L"PCI\\VEN_1B36&DEV_000E&", 1, 0, Bridge, ARRAYSIZE(Bridge)},
        {L"PCI\\VEN_1B36&DEV_0005&", 0, 0x11, Pinless, ARRAYSIZE(Pinless)},
        {L"PCI\\VEN_1B36&DEV_000D&", 0, 0x12, Xhci, ARRAYSIZE(Xhci)}
    };
    static WCHAR Ids[32768];
    SC_HANDLE Service = NULL;
    DWORD Error;

    if (!Succeeded(CM_Get_Device_ID_ListW(L"PCI", Ids, ARRAYSIZE(Ids), CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT), "list"))
        return;
    Error = KmtCreateService(L"KmtIoPciStartLists", L"iopcistartlists_drv.sys", NULL, &Service);
    ok_eq_ulong(Error, ERROR_SUCCESS);
    if (Error)
        return;
    for (ULONG I = 0; I < ARRAYSIZE(Tests); ++I)
        RunFixture(Ids, &Tests[I]);
    Error = KmtDeleteService(NULL, &Service);
    ok_eq_ulong(Error, ERROR_SUCCESS);
}
