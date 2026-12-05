/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the program folders of a 64-bit system and registry security by object type
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "appsmoke.h"

#include <winreg.h>
#include <aclapi.h>
#include <shlobj.h>
#include <strsafe.h>
#include <userenv.h>

START_TEST(program_folders)
{
    static const struct
    {
        int Id;
        const char *Name;
    } Folders[] =
    {
        { CSIDL_PROGRAM_FILES, "CSIDL_PROGRAM_FILES" },
        { CSIDL_PROGRAM_FILESX86, "CSIDL_PROGRAM_FILESX86" },
        { CSIDL_PROGRAM_FILES_COMMON, "CSIDL_PROGRAM_FILES_COMMON" },
        { CSIDL_PROGRAM_FILES_COMMONX86, "CSIDL_PROGRAM_FILES_COMMONX86" },
    };
    WCHAR Native[MAX_PATH] = L"", Emulated[MAX_PATH] = L"", Current[MAX_PATH] = L"", Folder[MAX_PATH];
    BOOL Wow64 = FALSE;
    DWORD Attributes;
    HRESULT Hr;
    UINT Index;

    IsWow64Process(GetCurrentProcess(), &Wow64);
    if (sizeof(void *) == 4 && !Wow64)
    {
        skip("The system is not 64-bit\n");
        return;
    }

    ok(GetEnvironmentVariableW(L"ProgramW6432", Native, ARRAYSIZE(Native)) != 0, "ProgramW6432 is not set\n");
    ok(GetEnvironmentVariableW(L"ProgramFiles(x86)", Emulated, ARRAYSIZE(Emulated)) != 0,
       "ProgramFiles(x86) is not set\n");
    ok(GetEnvironmentVariableW(L"CommonProgramW6432", Folder, ARRAYSIZE(Folder)) != 0,
       "CommonProgramW6432 is not set\n");
    ok(GetEnvironmentVariableW(L"CommonProgramFiles(x86)", Folder, ARRAYSIZE(Folder)) != 0,
       "CommonProgramFiles(x86) is not set\n");
    ok(GetEnvironmentVariableW(L"ProgramFiles", Current, ARRAYSIZE(Current)) != 0, "ProgramFiles is not set\n");
    ok(!lstrcmpiW(Current, sizeof(void *) == 8 ? Native : Emulated), "ProgramFiles is %ls in a %u-bit process\n",
       Current, (UINT)sizeof(void *) * 8);

    for (Index = 0; Index < ARRAYSIZE(Folders); Index++)
    {
        Folder[0] = 0;
        Hr = SHGetFolderPathW(NULL, Folders[Index].Id, NULL, SHGFP_TYPE_CURRENT, Folder);
        ok(Hr == S_OK, "SHGetFolderPathW(%s) returned %#lx for %ls\n", Folders[Index].Name, Hr, Folder);
        Attributes = GetFileAttributesW(Folder);
        ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY),
           "%s is %ls, which is not a directory\n", Folders[Index].Name, Folder);
    }
}

START_TEST(profile_appdata)
{
    WCHAR Profile[MAX_PATH], AppData[MAX_PATH], Drive[4];
    DWORD Attributes;
    HRESULT Hr;

    Hr = SHGetFolderPathW(NULL, CSIDL_PROFILE, NULL, SHGFP_TYPE_CURRENT, Profile);
    if (Hr != S_OK || lstrlenW(Profile) < 3 || Profile[1] != L':' || Profile[2] != L'\\')
    {
        skip("No local profile directory (0x%lx)\n", Hr);
        return;
    }

    Drive[0] = Profile[0];
    Drive[1] = L':';
    Drive[2] = L'\\';
    Drive[3] = 0;
    Attributes = GetFileAttributesW(Profile);
    if (GetDriveTypeW(Drive) != DRIVE_FIXED || Attributes == INVALID_FILE_ATTRIBUTES ||
        !(Attributes & FILE_ATTRIBUTE_DIRECTORY) || (Attributes & FILE_ATTRIBUTE_REPARSE_POINT))
    {
        skip("The active profile is not an ordinary directory on a fixed drive\n");
        return;
    }

    Hr = StringCchPrintfW(AppData, ARRAYSIZE(AppData), L"%ls\\AppData", Profile);
    if (FAILED(Hr))
    {
        skip("The profile AppData path does not fit (0x%lx)\n", Hr);
        return;
    }

    Attributes = GetFileAttributesW(AppData);
    if (Attributes == INVALID_FILE_ATTRIBUTES)
    {
        skip("Could not query profile AppData: error %lu\n", GetLastError());
        return;
    }
    if (!(Attributes & FILE_ATTRIBUTE_DIRECTORY) || (Attributes & FILE_ATTRIBUTE_REPARSE_POINT))
    {
        skip("Profile AppData is not an ordinary directory: attributes 0x%lx\n", Attributes);
        return;
    }

    trace("Profile AppData attributes 0x%lx\n", Attributes);
    ok(Attributes & FILE_ATTRIBUTE_HIDDEN, "Profile AppData is visible: attributes 0x%lx\n", Attributes);
}

START_TEST(profile_ntuser)
{
    static const WCHAR * const Logs[] = { L"NTUSER.DAT.LOG1", L"NTUSER.DAT.LOG2" };
    WCHAR Profile[MAX_PATH], File[MAX_PATH], Drive[4], FileSystem[32], Fresh[2];
    DWORD Characters = ARRAYSIZE(Profile), Attributes, Error, i;
    HANDLE Token;
    WCHAR *Cursor, *Component;
    BOOL Query;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
    {
        skip("Cannot query the current process token (error %lu)\n", GetLastError());
        return;
    }
    Query = GetUserProfileDirectoryW(Token, Profile, &Characters);
    Error = GetLastError();
    CloseHandle(Token);
    if (!Query)
    {
        skip("Cannot resolve the current token profile (error %lu)\n", Error);
        return;
    }
    if (lstrlenW(Profile) < 4 || Profile[1] != L':' || Profile[2] != L'\\' ||
        !((Profile[0] >= L'A' && Profile[0] <= L'Z') || (Profile[0] >= L'a' && Profile[0] <= L'z')))
    {
        skip("The current token profile has no ordinary local path\n");
        return;
    }

    Drive[0] = Profile[0];
    Drive[1] = L':';
    Drive[2] = L'\\';
    Drive[3] = 0;
    if (GetDriveTypeW(Drive) != DRIVE_FIXED ||
        !GetVolumeInformationW(Drive, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)))
    {
        skip("The current token profile has no verified fixed filesystem\n");
        return;
    }
    Attributes = GetFileAttributesW(Drive);
    if (Attributes == INVALID_FILE_ATTRIBUTES || !(Attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (Attributes & FILE_ATTRIBUTE_REPARSE_POINT))
    {
        skip("The profile root is not an ordinary directory (attributes 0x%lx)\n", Attributes);
        return;
    }
    for (Cursor = Component = Profile + 3; ; ++Cursor)
    {
        WCHAR Saved = *Cursor;

        if (Saved && Saved != L'\\')
        {
            if (Saved == L'/' || Saved == L':' || Saved == L'*' || Saved == L'?' || Saved < L' ')
            {
                skip("The profile contains an ambiguous path component\n");
                return;
            }
            continue;
        }
        if (Cursor == Component || Cursor[-1] == L'.' || Cursor[-1] == L' ')
        {
            skip("The profile contains an ambiguous path component\n");
            return;
        }
        *Cursor = 0;
        Attributes = GetFileAttributesW(Profile);
        Error = GetLastError();
        *Cursor = Saved;
        if (Attributes == INVALID_FILE_ATTRIBUTES)
        {
            skip("Cannot query a profile ancestor (error %lu)\n", Error);
            return;
        }
        if (!(Attributes & FILE_ATTRIBUTE_DIRECTORY) || (Attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        {
            skip("A profile ancestor is not an ordinary directory (attributes 0x%lx)\n", Attributes);
            return;
        }
        if (!Saved)
            break;
        Component = Cursor + 1;
    }

    if (FAILED(StringCchPrintfW(File, ARRAYSIZE(File), L"%ls\\NTUSER.DAT", Profile)))
    {
        skip("Cannot form the current profile's NTUSER.DAT path\n");
        return;
    }
    Attributes = GetFileAttributesW(File);
    if (Attributes == INVALID_FILE_ATTRIBUTES)
    {
        skip("Cannot query profile NTUSER.DAT (attributes 0xffffffff, error %lu)\n", GetLastError());
        return;
    }
    if (Attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
    {
        skip("NTUSER.DAT is not an ordinary file (attributes 0x%lx)\n", Attributes);
        return;
    }

    trace("Fixed non-reparse profile, filesystem '%ls', NTUSER.DAT attributes 0x%lx\n", FileSystem, Attributes);
    ok(Attributes & FILE_ATTRIBUTE_HIDDEN, "NTUSER.DAT lacks FILE_ATTRIBUTE_HIDDEN (attributes 0x%lx)\n", Attributes);

    if (GetEnvironmentVariableW(L"LIBERNT_TEST_FRESH_PROFILE", Fresh, ARRAYSIZE(Fresh)) != 1 ||
        Fresh[0] != L'1')
    {
        skip("The profile log defaults require a fresh local profile fixture\n");
        return;
    }

    for (i = 0; i < ARRAYSIZE(Logs); ++i)
    {
        if (FAILED(StringCchPrintfW(File, ARRAYSIZE(File), L"%ls\\%ls", Profile, Logs[i])))
        {
            skip("Cannot form the current profile's %ls path\n", Logs[i]);
            continue;
        }

        Attributes = GetFileAttributesW(File);
        if (Attributes == INVALID_FILE_ATTRIBUTES)
        {
            Error = GetLastError();
            if (Error == ERROR_FILE_NOT_FOUND)
                skip("%ls is absent in this profile\n", Logs[i]);
            else
                ok(0, "Cannot query %ls (error %lu)\n", Logs[i], Error);
            continue;
        }

        if (Attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
        {
            skip("%ls is not an ordinary file (attributes 0x%lx)\n", Logs[i], Attributes);
            continue;
        }

        ok(Attributes & FILE_ATTRIBUTE_HIDDEN, "%ls lacks FILE_ATTRIBUTE_HIDDEN (attributes 0x%lx)\n",
           Logs[i], Attributes);
    }
}

START_TEST(registry_security)
{
    static const struct
    {
        SE_OBJECT_TYPE Type;
        const char *Name;
        DWORD HandleError;
    } Types[] =
    {
        { SE_REGISTRY_KEY, "SE_REGISTRY_KEY", ERROR_SUCCESS },
        { SE_REGISTRY_WOW64_32KEY, "SE_REGISTRY_WOW64_32KEY", ERROR_INVALID_PARAMETER },
        { SE_REGISTRY_WOW64_64KEY, "SE_REGISTRY_WOW64_64KEY", ERROR_INVALID_PARAMETER },
    };
    WCHAR Name[] = L"MACHINE\\SOFTWARE";
    PSECURITY_DESCRIPTOR Descriptor, ScratchDescriptor = NULL;
    PACL Dacl = NULL;
    PSID Owner;
    HKEY Key, Scratch = NULL;
    DWORD Error;
    UINT Index;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\LiberNTAppSmoke", 0, NULL, REG_OPTION_VOLATILE,
                            READ_CONTROL | WRITE_DAC, NULL, &Scratch, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW returned %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = GetSecurityInfo(Scratch, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, NULL, NULL, &Dacl, NULL,
                                &ScratchDescriptor);
        ok(Error == ERROR_SUCCESS, "GetSecurityInfo(DACL) returned %lu\n", Error);
    }

    for (Index = 0; Index < ARRAYSIZE(Types); Index++)
    {
        Descriptor = NULL;
        Owner = NULL;
        Error = GetNamedSecurityInfoW(Name, Types[Index].Type, OWNER_SECURITY_INFORMATION, &Owner, NULL, NULL, NULL,
                                      &Descriptor);
        ok(Error == ERROR_SUCCESS, "GetNamedSecurityInfoW(%s) returned %lu\n", Types[Index].Name, Error);
        ok(Error != ERROR_SUCCESS || (Owner && IsValidSid(Owner)), "%s gave no owner\n", Types[Index].Name);
        if (Descriptor)
            LocalFree(Descriptor);

        if (Dacl)
        {
            Error = SetSecurityInfo(Scratch, Types[Index].Type, DACL_SECURITY_INFORMATION, NULL, NULL, Dacl, NULL);
            ok(Error == Types[Index].HandleError, "SetSecurityInfo(%s) returned %lu\n", Types[Index].Name, Error);
        }

        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE", 0, READ_CONTROL, &Key);
        ok(Error == ERROR_SUCCESS, "RegOpenKeyExW returned %lu\n", Error);
        if (Error != ERROR_SUCCESS)
            continue;
        Descriptor = NULL;
        Owner = NULL;
        Error = GetSecurityInfo(Key, Types[Index].Type, OWNER_SECURITY_INFORMATION, &Owner, NULL, NULL, NULL,
                                &Descriptor);
        ok(Error == Types[Index].HandleError, "GetSecurityInfo(%s) returned %lu\n", Types[Index].Name, Error);
        if (Descriptor)
            LocalFree(Descriptor);
        RegCloseKey(Key);
    }

    if (ScratchDescriptor)
        LocalFree(ScratchDescriptor);
    if (Scratch)
    {
        RegCloseKey(Scratch);
        RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\LiberNTAppSmoke");
    }
}
