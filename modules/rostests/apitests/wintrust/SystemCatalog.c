/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The files of the system are listed in a signed catalog that the system trusts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <softpub.h>
#include <mscat.h>
#include <wintrust.h>

static GUID Action = WINTRUST_ACTION_GENERIC_VERIFY_V2;

enum { AdminSame, AdminNone, AdminOther };
enum { TagRight, TagNone, TagWrong };
enum { HashRight, HashNone, HashWrong };

static const struct
{
    BYTE Admin, Tag, Hash;
    LONG Sha1, Sha256;
} Cases[] =
{
    { AdminSame,  TagRight, HashRight, ERROR_SUCCESS, ERROR_SUCCESS },
    { AdminSame,  TagNone,  HashRight, ERROR_SUCCESS, ERROR_SUCCESS },
    { AdminSame,  TagWrong, HashRight, ERROR_SUCCESS, ERROR_SUCCESS },
    { AdminSame,  TagRight, HashWrong, TRUST_E_BAD_DIGEST, TRUST_E_BAD_DIGEST },
    { AdminSame,  TagNone,  HashWrong, TRUST_E_NOSIGNATURE, TRUST_E_NOSIGNATURE },
    { AdminSame,  TagWrong, HashWrong, TRUST_E_NOSIGNATURE, TRUST_E_NOSIGNATURE },
    { AdminSame,  TagRight, HashNone,  ERROR_SUCCESS, ERROR_SUCCESS },
    { AdminSame,  TagWrong, HashNone,  TRUST_E_NOSIGNATURE, TRUST_E_NOSIGNATURE },
    { AdminSame,  TagNone,  HashNone,  TRUST_E_NOSIGNATURE, TRUST_E_NOSIGNATURE },
    { AdminNone,  TagRight, HashRight, ERROR_SUCCESS, TRUST_E_NOSIGNATURE },
    { AdminNone,  TagNone,  HashRight, ERROR_SUCCESS, TRUST_E_NOSIGNATURE },
    { AdminNone,  TagRight, HashWrong, TRUST_E_BAD_DIGEST, TRUST_E_BAD_DIGEST },
    { AdminNone,  TagRight, HashNone,  ERROR_SUCCESS, ERROR_SUCCESS },
    { AdminOther, TagRight, HashRight, TRUST_E_NOSIGNATURE, TRUST_E_NOSIGNATURE },
    { AdminOther, TagRight, HashWrong, TRUST_E_BAD_DIGEST, TRUST_E_BAD_DIGEST },
    { AdminOther, TagRight, HashNone,  ERROR_SUCCESS, ERROR_SUCCESS },
};

static
LONG
VerifyMember(
    _In_ PCWSTR Path,
    _In_ HANDLE File,
    _In_ PCWSTR Catalog,
    _In_opt_ HCATADMIN Admin,
    _In_opt_ PCWSTR Tag,
    _In_opt_ PBYTE Hash,
    _In_ DWORD Length)
{
    WINTRUST_CATALOG_INFO Member = { sizeof(Member) };
    WINTRUST_DATA Data = { sizeof(Data) };
    LONG Result;

    Member.pcwszCatalogFilePath = Catalog;
    Member.pcwszMemberTag = Tag;
    Member.pcwszMemberFilePath = Path;
    Member.hMemberFile = File;
    Member.pbCalculatedFileHash = Hash;
    Member.cbCalculatedFileHash = Hash ? Length : 0;
    Member.hCatAdmin = Admin;
    Data.dwUIChoice = WTD_UI_NONE;
    Data.fdwRevocationChecks = WTD_REVOKE_NONE;
    Data.dwUnionChoice = WTD_CHOICE_CATALOG;
    Data.pCatalog = &Member;
    Data.dwStateAction = WTD_STATEACTION_VERIFY;
    Data.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    Result = WinVerifyTrust(INVALID_HANDLE_VALUE, &Action, &Data);
    Data.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(INVALID_HANDLE_VALUE, &Action, &Data);
    return Result;
}

static
BOOL
IsVersion2(
    _In_ PWSTR Catalog)
{
    CRYPTCATSTORE *Store;
    HANDLE Handle;
    BOOL Version2;

    Handle = CryptCATOpen(Catalog, CRYPTCAT_OPEN_EXISTING, 0, 0, 0);
    ok(Handle != INVALID_HANDLE_VALUE, "%S: open failed with %lu\n", Catalog, GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Store = CryptCATStoreFromHandle(Handle);
    ok(Store != NULL, "%S: no store\n", Catalog);
    Version2 = Store && Store->dwPublicVersion == CRYPTCAT_VERSION_2;
    CryptCATClose(Handle);
    return Version2;
}

static
VOID
CheckFile(
    _In_ PCWSTR Name,
    _In_ BOOL Sha256)
{
    WCHAR Path[MAX_PATH], Tag[2 * 32 + 1] = L"", WrongTag[2 * 32 + 1];
    BYTE Hash[32], WrongHash[32];
    CATALOG_INFO Catalog = { sizeof(Catalog) };
    HCATADMIN Admin = NULL, Other = NULL;
    HCATINFO Found;
    DWORD Length = sizeof(Hash), i;
    HANDLE File;
    LONG Result, Expected;
    BOOL Version2;

    GetSystemDirectoryW(Path, RTL_NUMBER_OF(Path));
    wcscat(Path, L"\\");
    wcscat(Path, Name);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%S: open failed with %lu\n", Name, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    ok(CryptCATAdminAcquireContext2(&Admin, NULL, Sha256 ? L"SHA256" : NULL, NULL, 0), "%S: no context, error %lu\n", Name, GetLastError());
    ok(CryptCATAdminAcquireContext2(&Other, NULL, Sha256 ? NULL : L"SHA256", NULL, 0), "%S: no context, error %lu\n", Name, GetLastError());
    ok(CryptCATAdminCalcHashFromFileHandle2(Admin, File, &Length, Hash, 0), "%S: no hash, error %lu\n", Name, GetLastError());
    ok(Length == (Sha256 ? 32 : 20), "%S: hash of %lu bytes\n", Name, Length);
    for (i = 0; i < Length; i++)
        swprintf(Tag + 2 * i, 3, L"%02X", Hash[i]);
    memcpy(WrongHash, Hash, sizeof(WrongHash));
    WrongHash[0] ^= 1;
    wcscpy(WrongTag, Tag);
    WrongTag[0] = Tag[0] == L'0' ? L'1' : L'0';

    Found = CryptCATAdminEnumCatalogFromHash(Admin, Hash, Length, 0, NULL);
    ok(Found != NULL, "%S: no catalog lists the file, error %lu\n", Name, GetLastError());
    if (Found)
    {
        ok(CryptCATCatalogInfoFromContext(Found, &Catalog, 0), "%S: no catalog name, error %lu\n", Name, GetLastError());
        Version2 = IsVersion2(Catalog.wszCatalogFile);
        for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
        {
            Expected = Sha256 ? Cases[i].Sha256 : Cases[i].Sha1;
            /* A version 2 catalog hashes the file with SHA-256, which never matches a SHA-1 member */
            if (Version2 && !Sha256 && Cases[i].Hash == HashNone && Cases[i].Tag == TagRight)
                Expected = TRUST_E_BAD_DIGEST;
            Result = VerifyMember(Path, File, Catalog.wszCatalogFile,
                                  Cases[i].Admin == AdminSame ? Admin : Cases[i].Admin == AdminOther ? Other : NULL,
                                  Cases[i].Tag == TagRight ? Tag : Cases[i].Tag == TagWrong ? WrongTag : NULL,
                                  Cases[i].Hash == HashRight ? Hash : Cases[i].Hash == HashWrong ? WrongHash : NULL, Length);
            ok(Result == Expected, "%S, %lu byte hash, case %lu: 0x%lx, expected 0x%lx\n", Name, Length, i, Result, Expected);
        }
        CryptCATAdminReleaseCatalogContext(Admin, Found, 0);
    }

    CryptCATAdminReleaseContext(Other, 0);
    CryptCATAdminReleaseContext(Admin, 0);
    CloseHandle(File);
}

START_TEST(SystemCatalog)
{
    static const PCWSTR Names[] = { L"ntdll.dll", L"kernel32.dll", L"user32.dll", L"gdi32.dll", L"crypt32.dll", L"wintrust.dll", L"cmd.exe", L"drivers\\ntfs.sys" };
    BOOL Wow64 = FALSE;
    ULONG i;

    ok(IsWow64Process(GetCurrentProcess(), &Wow64), "IsWow64Process failed with %lu\n", GetLastError());
    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        /* The folder of the 32-bit files has no drivers */
        if (Wow64 && wcschr(Names[i], L'\\'))
            continue;
        CheckFile(Names[i], FALSE);
        CheckFile(Names[i], TRUE);
    }
}
