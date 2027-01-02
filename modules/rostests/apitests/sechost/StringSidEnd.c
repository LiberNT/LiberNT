/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests that SID and security descriptor strings are parsed exactly up to their end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <ndk/ntndk.h>
#include <sddl.h>

typedef struct _EXPECTED
{
    PCWSTR String;
    BOOL Result;
    DWORD Error;
} EXPECTED;

static const EXPECTED Sids[] =
{
    { L"", FALSE, ERROR_INVALID_SID },
    { L" ", FALSE, ERROR_INVALID_SID },
    { L"W", FALSE, ERROR_INVALID_SID },
    { L"S", FALSE, ERROR_INVALID_SID },
    { L"S-", FALSE, ERROR_INVALID_SID },
    { L"S-1", FALSE, ERROR_INVALID_SID },
    { L"S-1-", FALSE, ERROR_INVALID_SID },
    { L"S-1-5", FALSE, ERROR_INVALID_SID },
    { L"S-1-5-", FALSE, ERROR_INVALID_SID },
    { L"S-1-5-18", TRUE, ERROR_SUCCESS },
    { L"WD", TRUE, ERROR_SUCCESS },
    { L"wd", TRUE, ERROR_SUCCESS },
    { L" WD", FALSE, ERROR_INVALID_SID },
    { L"WD ", FALSE, ERROR_INVALID_SID },
    { L" S-1-5-18", FALSE, ERROR_INVALID_SID },
    { L"S-1-5-18 ", FALSE, ERROR_INVALID_SID },
    { L"S-1-5-18X", FALSE, ERROR_INVALID_SID },
    { L"S-1-5-18-", FALSE, ERROR_INVALID_SID },
    { L"WDX", FALSE, ERROR_INVALID_SID },
    { L"ZZ", FALSE, ERROR_INVALID_SID },
};

static const EXPECTED Descriptors[] =
{
    { L"O:", FALSE, ERROR_NONE_MAPPED },
    { L"O:W", FALSE, ERROR_NONE_MAPPED },
    { L"O:WD", TRUE, ERROR_SUCCESS },
    { L"G:", FALSE, ERROR_NONE_MAPPED },
    { L"G:W", FALSE, ERROR_NONE_MAPPED },
    { L"G:WD", TRUE, ERROR_SUCCESS },
    { L"O:G:WD", FALSE, ERROR_INVALID_SID },
    { L"D:(A;;GA;;;)", FALSE, ERROR_NONE_MAPPED },
    { L"D:(A;;GA;;;W)", FALSE, ERROR_INVALID_SID },
    { L"D:(A;;GA;;;WD)", TRUE, ERROR_SUCCESS },
    { L"O::", FALSE, ERROR_NONE_MAPPED },
    { L"G::WD", FALSE, ERROR_INVALID_SID },
    { L"D::", FALSE, ERROR_INVALID_PARAMETER },
    { L"S::(A;;GA;;;WD)", FALSE, ERROR_INVALID_PARAMETER },
    { L"D:", TRUE, ERROR_SUCCESS },
    { L"S:", TRUE, ERROR_SUCCESS },
    { L"D:G:WD", TRUE, ERROR_SUCCESS },
    { L"O:ZZ", FALSE, ERROR_INVALID_SID },
    { L"O:WDX", FALSE, ERROR_INVALID_PARAMETER },
    { L"O: WD", FALSE, ERROR_INVALID_SID },
    { L"O:WD ", TRUE, ERROR_SUCCESS },
    { L"O:WD G:WD", TRUE, ERROR_SUCCESS },
    { L"O:WDG:WD", TRUE, ERROR_SUCCESS },
    { L"O:WDXG:WD", FALSE, ERROR_INVALID_PARAMETER },
    { L"O:WG:WD", FALSE, ERROR_INVALID_SID },
    { L"O:BG:WD", FALSE, ERROR_INVALID_PARAMETER },
    { L"O:S-1-5-18", TRUE, ERROR_SUCCESS },
    { L"O:S-1-5-18X", FALSE, ERROR_INVALID_SID },
    { L"O:S-1-5-18G:WD", TRUE, ERROR_SUCCESS },
    { L"O:S-1", FALSE, ERROR_INVALID_SID },
    { L"D:(A;;GA;;;ZZ)", FALSE, ERROR_INVALID_SID },
    { L"D:(A;;GA;;;WDX)", FALSE, ERROR_INVALID_ACL },
    { L"D:(A;;GA;;; WD)", TRUE, ERROR_SUCCESS },
    { L"D:(A;;GA;;;WD )", TRUE, ERROR_SUCCESS },
    { L"D:(A;;GA;;;S-1-5-18)", TRUE, ERROR_SUCCESS },
    { L"D:(A;;GA;;;S-1)", FALSE, ERROR_INVALID_SID },
    { L"D:(A;;GA;;;", FALSE, ERROR_NONE_MAPPED },
    { L"D:(A;;GA;;;W", FALSE, ERROR_NONE_MAPPED },
    { L"D:(A;;GA;;;WD", FALSE, ERROR_INVALID_ACL },
};

/* The string ends exactly where the readable memory ends */
static PWSTR PlaceAtEnd(PCHAR Page, ULONG PageSize, PCWSTR String)
{
    SIZE_T Size = (wcslen(String) + 1) * sizeof(WCHAR);

    return memcpy(Page + PageSize - Size, String, Size);
}

START_TEST(StringSidEnd)
{
    PSECURITY_DESCRIPTOR Descriptor;
    SYSTEM_INFO Info;
    PCHAR Pages;
    PWSTR String;
    BOOL Result;
    DWORD Error, Old;
    ULONG i;
    PSID Sid;

    GetSystemInfo(&Info);
    Pages = VirtualAlloc(NULL, 2 * Info.dwPageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Pages != NULL, "VirtualAlloc failed, error %lu\n", GetLastError());
    if (!Pages) return;
    ok(VirtualProtect(Pages + Info.dwPageSize, Info.dwPageSize, PAGE_NOACCESS, &Old), "VirtualProtect failed\n");

    for (i = 0; i < _countof(Sids); i++)
    {
        String = PlaceAtEnd(Pages, Info.dwPageSize, Sids[i].String);
        Result = 2;
        Sid = NULL;
        SetLastError(0xdeadbeef);
        StartSeh()
            Result = ConvertStringSidToSidW(String, &Sid);
        EndSeh(STATUS_SUCCESS);
        Error = Result ? ERROR_SUCCESS : GetLastError();
        ok(Result == Sids[i].Result && Error == Sids[i].Error, "'%ls': returned %d, error %lu\n", String, Result, Error);
        if (Result == TRUE) LocalFree(Sid);
    }

    for (i = 0; i < _countof(Descriptors); i++)
    {
        String = PlaceAtEnd(Pages, Info.dwPageSize, Descriptors[i].String);
        Result = 2;
        Descriptor = NULL;
        SetLastError(0xdeadbeef);
        StartSeh()
            Result = ConvertStringSecurityDescriptorToSecurityDescriptorW(String, SDDL_REVISION_1, &Descriptor, NULL);
        EndSeh(STATUS_SUCCESS);
        Error = Result ? ERROR_SUCCESS : GetLastError();
        ok(Result == Descriptors[i].Result && Error == Descriptors[i].Error, "'%ls': returned %d, error %lu\n", String, Result, Error);
        if (Result == TRUE) LocalFree(Descriptor);
    }

    VirtualFree(Pages, 0, MEM_RELEASE);
}
