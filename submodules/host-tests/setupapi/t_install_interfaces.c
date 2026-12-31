/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SetupDiInstallDeviceInterfaces reads the AddInterface lines of a driver as they are documented
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/setupapi/interface.c"
#include <hostcheck.h>
#include "setupstubs.h"

#define TEST_INF ((HINF)(ULONG_PTR)0x5000)
#define TEST_KEY ((HKEY)(ULONG_PTR)0x6000)
#define UNKNOWN_CONTEXT 0xDEADBEEF
#define FIRST L"{11111111-1111-1111-1111-111111111111}"
#define SECOND L"{22222222-2222-2222-2222-222222222222}"
#define BROKEN L"{this text is not an interface class.}"

struct InfLine
{
    PCWSTR Section;
    PCWSTR Key;
    PCWSTR Fields[4];
};

static struct DeviceInfoSet Set;
static struct DeviceInfo Device;
static struct DriverInfoElement Driver;
static struct InfFileDetails Inf;

static const struct InfLine *Lines;
static BOOL ParamsFail, DriverSelected, SectionFails;
static UINT NextSearches, UnknownContexts, KeysOpen;
static char Events[512];

static VOID Record(const char *What, PCWSTR Text)
{
    size_t Length = strlen(Events);

    while (*What)
        Events[Length++] = *What++;
    while (Text && *Text)
        Events[Length++] = (char)*Text++;
    Events[Length++] = ' ';
    Events[Length] = 0;
}

BOOL WINAPI SetupDiGetDeviceInstallParamsW(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA Data, PSP_DEVINSTALL_PARAMS_W Params)
{
    HOST_CHECK(DeviceInfoSet == (HDEVINFO)&Set && Data->Reserved == (ULONG_PTR)&Device);
    if (ParamsFail)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    Params->ClassInstallReserved = DriverSelected ? (ULONG_PTR)&Driver : 0;
    return TRUE;
}

BOOL WINAPI SetupDiGetActualSectionToInstallW(HINF File, PCWSTR Section, PWSTR Actual, DWORD Size, PDWORD Required, PWSTR *Extension)
{
    (void)Extension;
    HOST_CHECK(File == TEST_INF && Section == Driver.Details.SectionName && Size > wcslen(Section));
    if (SectionFails)
    {
        SetLastError(ERROR_SECTION_NOT_FOUND);
        return FALSE;
    }
    wcscpy(Actual, Section);
    if (Required)
        *Required = (DWORD)wcslen(Section) + 1;
    return TRUE;
}

static BOOL FindLine(PINFCONTEXT Context, UINT Line, PCWSTR Section, PCWSTR Key)
{
    for (; Lines && Lines[Line].Section; Line++)
    {
        if (wcscmp(Lines[Line].Section, Section) || wcscmp(Lines[Line].Key, Key))
            continue;
        Context->Inf = TEST_INF;
        Context->CurrentInf = &Inf;
        Context->Section = 0;
        Context->Line = Line;
        return TRUE;
    }
    SetLastError(ERROR_LINE_NOT_FOUND);
    return FALSE;
}

BOOL WINAPI SetupFindFirstLineW(HINF File, PCWSTR Section, PCWSTR Key, PINFCONTEXT Context)
{
    HOST_CHECK(File == TEST_INF);
    return FindLine(Context, 0, Section, Key);
}

BOOL WINAPI SetupFindNextMatchLineW(PINFCONTEXT In, PCWSTR Key, PINFCONTEXT Out)
{
    NextSearches++;
    if (In->Inf != TEST_INF || In->CurrentInf != &Inf)
    {
        UnknownContexts++;
        SetLastError(ERROR_LINE_NOT_FOUND);
        return FALSE;
    }
    return FindLine(Out, In->Line + 1, Lines[In->Line].Section, Key);
}

DWORD WINAPI SetupGetFieldCount(PINFCONTEXT Context)
{
    DWORD Count = 0;

    while (Count < 4 && Lines[Context->Line].Fields[Count])
        Count++;
    return Count;
}

BOOL WINAPI SetupGetStringFieldW(PINFCONTEXT Context, DWORD Index, PWSTR Buffer, DWORD Size, PDWORD Required)
{
    HOST_CHECK(Context->CurrentInf == &Inf && Index >= 1 && Index <= 4);
    if (Index > SetupGetFieldCount(Context))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Required)
        *Required = (DWORD)wcslen(Lines[Context->Line].Fields[Index - 1]) + 1;
    if (!Buffer)
        return TRUE;
    if (Size <= wcslen(Lines[Context->Line].Fields[Index - 1]))
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    wcscpy(Buffer, Lines[Context->Line].Fields[Index - 1]);
    return TRUE;
}

BOOL GetStringField(PINFCONTEXT Context, DWORD Index, PWSTR *Value)
{
    DWORD Size;

    if (!SetupGetStringFieldW(Context, Index, NULL, 0, &Size))
        return FALSE;
    *Value = malloc(Size * sizeof(WCHAR));
    return SetupGetStringFieldW(Context, Index, *Value, Size, NULL);
}

BOOL WINAPI SetupGetIntField(PINFCONTEXT Context, DWORD Index, PINT Value)
{
    WCHAR Text[LINE_LEN];

    *Value = 0x5A5A5A5A;
    if (!SetupGetStringFieldW(Context, Index, Text, ARRAYSIZE(Text), NULL))
        return FALSE;
    if (Text[0] < L'0' || Text[0] > L'9')
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    *Value = Text[0] - L'0';
    return TRUE;
}

BOOL WINAPI SetupOpenAppendInfFileW(PCWSTR File, HINF Handle, PUINT ErrorLine)
{
    HOST_CHECK(Handle == TEST_INF && !ErrorLine);
    Record("include:", File);
    return TRUE;
}

DWORD WINAPI pSetupStringFromGuid(LPGUID Guid, PWSTR Text, DWORD Size)
{
    HOST_CHECK(Size == MAX_GUID_STRING_LEN);
    wcscpy(Text, Guid->Data1 == 0x11111111 ? FIRST : SECOND);
    return ERROR_SUCCESS;
}

LPWSTR WINAPI CharLowerW(LPWSTR Text)
{
    return Text;
}

BOOL WINAPI SetupDiCreateDeviceInterfaceW(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA Data, const GUID *Guid,
                                          PCWSTR Reference, DWORD Flags, PSP_DEVICE_INTERFACE_DATA Interface)
{
    HOST_CHECK(DeviceInfoSet == (HDEVINFO)&Set && Data->Reserved == (ULONG_PTR)&Device && Flags == 0);
    HOST_CHECK(Interface->cbSize == sizeof(*Interface));
    Record(Guid->Data1 == 0x11111111 ? "first:" : "second:", Reference ? Reference : L"-");
    Interface->Reserved = Guid->Data1;
    return TRUE;
}

HKEY WINAPI SetupDiCreateDeviceInterfaceRegKeyW(HDEVINFO DeviceInfoSet, PSP_DEVICE_INTERFACE_DATA Interface, DWORD Reserved,
                                                REGSAM Access, HINF File, PCWSTR Section)
{
    HOST_CHECK(DeviceInfoSet == (HDEVINFO)&Set && Interface->Reserved && !Reserved && !File && !Section);
    HOST_CHECK((Access & (KEY_READ | KEY_WRITE)) == (KEY_READ | KEY_WRITE));
    KeysOpen++;
    return TEST_KEY;
}

LONG WINAPI RegCloseKey(HKEY Key)
{
    HOST_CHECK(Key == TEST_KEY);
    KeysOpen--;
    return ERROR_SUCCESS;
}

BOOL WINAPI SetupInstallFromInfSectionW(HWND Owner, HINF File, PCWSTR Section, UINT Flags, HKEY Root, PCWSTR Source,
                                        UINT CopyFlags, PSP_FILE_CALLBACK_W Handler, PVOID Context, HDEVINFO DeviceInfoSet,
                                        PSP_DEVINFO_DATA Data)
{
    (void)Owner; (void)Source; (void)CopyFlags; (void)Handler; (void)Context; (void)DeviceInfoSet; (void)Data;
    HOST_CHECK(File == TEST_INF && Root == TEST_KEY && (Flags & SPINST_REGISTRY));
    Record("section:", Section);
    if (!wcscmp(Section, L"Failing"))
    {
        SetLastError(ERROR_BADKEY);
        return FALSE;
    }
    SetLastError(UNKNOWN_CONTEXT);
    return TRUE;
}

static BOOL Install(DWORD *Error)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    BOOL Result;

    Data.Reserved = (ULONG_PTR)&Device;
    NextSearches = UnknownContexts = KeysOpen = 0;
    Events[0] = 0;
    SetLastError(UNKNOWN_CONTEXT);
    Result = SetupDiInstallDeviceInterfaces((HDEVINFO)&Set, &Data);
    *Error = GetLastError();
    HOST_CHECK_MSG(UnknownContexts == 0, "%u searches from a line that was never found", UnknownContexts);
    HOST_CHECK_MSG(KeysOpen == 0, "%u keys left open", KeysOpen);
    return Result;
}

static VOID CheckLines(const char *Name, const struct InfLine *InfLines, BOOL Success, DWORD Expected, const char *Wanted)
{
    DWORD Error;
    BOOL Result;

    Lines = InfLines;
    Result = Install(&Error);
    HOST_CHECK_MSG(Result == Success, "%s: returned %d", Name, Result);
    HOST_CHECK_MSG(Error == Expected, "%s: error %#x", Name, Error);
    HOST_CHECK_MSG(!strcmp(Events, Wanted), "%s: did '%s'", Name, Events);
}

#define OWN L"TestInstall.Interfaces"

int main(void)
{
    static const struct InfLine Full[] =
    {
        { OWN, L"AddInterface", { FIRST, L"wave", L"Wave.Section", L"0" } },
        { OWN, L"AddInterface", { SECOND, L"topo", L"Topo.Section" } },
        { 0 }
    };
    static const struct InfLine Short[] =
    {
        { OWN, L"AddInterface", { FIRST } },
        { OWN, L"AddInterface", { SECOND, L"wave" } },
        { OWN, L"AddInterface", { FIRST, L"", L"Wave.Section" } },
        { 0 }
    };
    static const struct InfLine Shared[] =
    {
        { OWN, L"Include", { L"shared.inf" } },
        { OWN, L"Needs", { L"Other", L"Missing", L"More" } },
        { L"More", L"AddInterface", { FIRST, L"more" } },
        { L"Other", L"AddInterface", { SECOND, L"other" } },
        { OWN, L"AddInterface", { FIRST, L"own" } },
        { 0 }
    };
    static const struct InfLine LateBroken[] =
    {
        { OWN, L"AddInterface", { FIRST, L"wave", L"Wave.Section" } },
        { OWN, L"AddInterface", { BROKEN } },
        { 0 }
    };
    static const struct InfLine Broken[] = { { OWN, L"AddInterface", { BROKEN } }, { 0 } };
    static const struct InfLine NoClass[] = { { OWN, L"AddInterface", { NULL } }, { 0 } };
    static const struct InfLine LongClass[] = { { OWN, L"AddInterface", { FIRST L"0" } }, { 0 } };
    static const struct InfLine Flagged[] = { { OWN, L"AddInterface", { FIRST, L"wave", L"Wave.Section", L"1" } }, { 0 } };
    static const struct InfLine LateFlagged[] =
    {
        { OWN, L"AddInterface", { FIRST, L"wave" } },
        { OWN, L"AddInterface", { SECOND, L"wave", L"Wave.Section", L"1" } },
        { 0 }
    };
    static const struct InfLine NoFlags[] =
    {
        { OWN, L"AddInterface", { FIRST, L"wave", NULL, L"0" } },
        { OWN, L"AddInterface", { SECOND, L"wave", NULL, L"0" } },
        { 0 }
    };
    static const struct InfLine Failing[] =
    {
        { OWN, L"AddInterface", { FIRST, L"wave", L"Failing" } },
        { OWN, L"AddInterface", { SECOND, L"wave" } },
        { 0 }
    };
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    DWORD Error;

    Set.magic = SETUP_DEVICE_INFO_SET_MAGIC;
    Device.instanceId = L"ROOT\\TEST\\0000";
    Inf.hInf = TEST_INF;
    Driver.InfFileDetails = &Inf;
    wcscpy(Driver.Details.SectionName, L"TestInstall");

    HOST_CHECK(!SetupDiInstallDeviceInterfaces(NULL, &Data) && GetLastError() == ERROR_INVALID_PARAMETER);
    HOST_CHECK(!SetupDiInstallDeviceInterfaces(INVALID_HANDLE_VALUE, &Data) && GetLastError() == ERROR_INVALID_HANDLE);
    HOST_CHECK(!SetupDiInstallDeviceInterfaces(&Set, NULL) && GetLastError() == ERROR_INVALID_PARAMETER);
    HOST_CHECK(!SetupDiInstallDeviceInterfaces(&Set, &Data) && GetLastError() == ERROR_INVALID_USER_BUFFER);
    Set.magic = 0;
    HOST_CHECK(!SetupDiInstallDeviceInterfaces(&Set, &Data) && GetLastError() == ERROR_INVALID_HANDLE);
    Set.magic = SETUP_DEVICE_INFO_SET_MAGIC;

    CheckLines("no driver selected", NULL, TRUE, NO_ERROR, "");
    HOST_CHECK(NextSearches == 0);
    ParamsFail = TRUE;
    HOST_CHECK(!Install(&Error));
    HOST_CHECK_MSG(Error == ERROR_INVALID_USER_BUFFER, "no install parameters: error %#x", Error);
    HOST_CHECK(NextSearches == 0);
    ParamsFail = FALSE;

    DriverSelected = TRUE;
    SectionFails = TRUE;
    HOST_CHECK(!Install(&Error));
    HOST_CHECK_MSG(Error == ERROR_SECTION_NOT_FOUND, "no install section: error %#x", Error);
    HOST_CHECK(NextSearches == 0);
    SectionFails = FALSE;

    CheckLines("no interface", NULL, TRUE, NO_ERROR, "");
    CheckLines("full lines", Full, TRUE, NO_ERROR, "first:wave section:Wave.Section second:topo section:Topo.Section ");
    CheckLines("short lines", Short, TRUE, NO_ERROR, "first:- second:wave first:- section:Wave.Section ");
    CheckLines("needed sections", Shared, TRUE, NO_ERROR, "include:shared.inf first:own second:other first:more ");
    CheckLines("broken class", Broken, FALSE, ERROR_BAD_INTERFACE_INSTALLSECT, "");
    CheckLines("no class", NoClass, FALSE, ERROR_BAD_INTERFACE_INSTALLSECT, "");
    CheckLines("long class", LongClass, FALSE, ERROR_BAD_INTERFACE_INSTALLSECT, "");
    CheckLines("broken class after a good line", LateBroken, FALSE, ERROR_BAD_INTERFACE_INSTALLSECT, "");
    CheckLines("flags", Flagged, FALSE, ERROR_INVALID_FLAGS, "");
    CheckLines("flags after a good line", LateFlagged, FALSE, ERROR_INVALID_FLAGS, "first:wave ");
    CheckLines("no flags", NoFlags, TRUE, NO_ERROR, "first:wave second:wave ");
    CheckLines("failing section", Failing, FALSE, ERROR_BADKEY, "first:wave section:Failing ");
    return HOST_CHECK_DONE();
}
