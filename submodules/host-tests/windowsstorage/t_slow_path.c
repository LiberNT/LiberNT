/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which paths the shell takes for those of another computer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <wchar.h>
#include <windef.h>
#include <winbase.h>
#include <hostcheck.h>

BOOL WINAPI PathIsUNCW(LPCWSTR Path);
int _wcsnicmp(const WCHAR *First, const WCHAR *Second, size_t Count);
#include <libernt/netfolder.h>

static const WCHAR *Targets[26];
static DWORD Error;

BOOL WINAPI PathIsUNCW(LPCWSTR Path) { return Path[0] == L'\\' && Path[1] == L'\\' && Path[2] != L'?'; }
DWORD WINAPI GetLastError(VOID) { return Error; }

static ULONG Asked;

/* C:\\far is a link to a server, C:\\near one to a folder: nothing below a link may be asked for */
DWORD WINAPI
GetFileAttributesW(LPCWSTR Path)
{
    static const struct { const WCHAR *Path; DWORD Attributes; } Files[] =
    {
        { L"C:\\a", FILE_ATTRIBUTE_DIRECTORY },
        { L"C:\\a\\b", FILE_ATTRIBUTE_DIRECTORY },
        { L"C:\\a\\b\\c.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"C:\\a\\far.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_REPARSE_POINT },
        { L"C:\\far", FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT },
        { L"C:\\near", FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT },
    };
    ULONG i;

    Asked++;
    HOST_CHECK_MSG(wcsncmp(Path, L"C:\\far\\", 7) && wcsncmp(Path, L"C:\\near\\", 8), "a link was followed");
    HOST_CHECK(Path[0] == L'C');
    for (i = 0; i < ARRAYSIZE(Files); i++)
    {
        if (!wcscmp(Path, Files[i].Path))
            return Files[i].Attributes;
    }
    return INVALID_FILE_ATTRIBUTES;
}

static BOOL
Leaves(LPCWSTR Path, ULONG Expected)
{
    BOOL Result;

    Asked = 0;
    Result = LntMayLeaveComputer(Path);
    HOST_CHECK(Asked == Expected);
    return Result;
}

static WCHAR Upper(WCHAR Char) { return Char >= L'a' && Char <= L'z' ? Char - 32 : Char; }

DWORD WINAPI
QueryDosDeviceW(LPCWSTR Device, LPWSTR Target, DWORD Size)
{
    const WCHAR *From = Upper(Device[0]) >= L'A' && Upper(Device[0]) <= L'Z' ? Targets[Upper(Device[0]) - L'A'] : NULL;
    DWORD Length = 0;

    HOST_CHECK(Device[1] == L':' && !Device[2]);
    Error = ERROR_FILE_NOT_FOUND;
    if (!From)
        return 0;
    while (From[Length])
        Length++;
    Error = ERROR_INSUFFICIENT_BUFFER;
    if (Length + 2 > Size)
        return 0;
    memcpy(Target, From, (Length + 1) * sizeof(WCHAR));
    Target[Length + 1] = 0;
    return Length + 2;
}

int
main(void)
{
    static WCHAR Deep[600] = L"\\Device\\LanmanRedirector\\;L:0000000000012345\\nas\\data\\";
    ULONG i;

    for (i = 0; Deep[i]; i++)
        ;
    for (; i < 599; i++)
        Deep[i] = L'd';
    Targets['C' - 'A'] = L"\\Device\\HarddiskVolume2";
    Targets['X' - 'A'] = L"\\Device\\LanmanRedirector\\;X:0000000000012345\\nas\\data";
    Targets['L' - 'A'] = Deep;
    Targets['N' - 'A'] = L"\\Device\\nfs41_driver\\;N:\\nas\\nfs4\\data";
    Targets['S' - 'A'] = L"\\??\\C:\\work";
    Targets['T' - 'A'] = L"\\??\\UNC\\nas\\data";
    Targets['U' - 'A'] = L"\\??\\x:\\folder";
    Targets['V' - 'A'] = L"\\??\\U:\\deeper";
    Targets['P' - 'A'] = L"\\??\\Q:\\";
    Targets['Q' - 'A'] = L"\\??\\P:\\";

    HOST_CHECK(LntIsSlowPath(L"\\\\nas\\data"));
    HOST_CHECK(LntIsSlowPath(L"X:\\a") && LntIsSlowPath(L"x:"));
    HOST_CHECK(!LntIsSlowPath(L"C:\\a") && !LntIsSlowPath(L"S:\\a") && !LntIsSlowPath(L"M:\\a"));
    HOST_CHECK(!LntIsSlowPath(L"") && !LntIsSlowPath(L"a") && !LntIsSlowPath(L"folder\\x:"));
    HOST_CHECK(LntIsSlowPath(L"N:\\a"));
    HOST_CHECK(LntIsSlowPath(L"L:\\a"));
    HOST_CHECK(LntIsSlowPath(L"T:\\a"));
    HOST_CHECK(LntIsSlowPath(L"U:\\a") && LntIsSlowPath(L"V:\\a"));
    HOST_CHECK(!LntIsSlowPath(L"P:\\a"));

    HOST_CHECK(Leaves(L"\\\\nas\\data", 0) && Leaves(L"X:\\a", 0));
    HOST_CHECK(!Leaves(L"C:\\a\\b\\c.txt", 3) && !Leaves(L"C:\\a\\b\\", 3));
    HOST_CHECK(!Leaves(L"C:\\", 0) && !Leaves(L"C:", 0) && !Leaves(L"", 0) && !Leaves(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 0));
    HOST_CHECK(Leaves(L"C:\\a\\far.txt", 2));
    HOST_CHECK(Leaves(L"C:\\far\\deep\\d.txt", 1) && Leaves(L"C:\\near\\d.txt", 1));
    HOST_CHECK(!Leaves(L"C:\\a\\gone\\d.txt", 2));
    Deep[0] = L'C';
    Deep[1] = L':';
    Deep[2] = L'\\';
    for (i = 3; i < 599; i++)
        Deep[i] = L'd';
    HOST_CHECK(Leaves(Deep, 0));
    return HOST_CHECK_DONE();
}
