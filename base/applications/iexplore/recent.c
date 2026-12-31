/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keeps the recently viewed sites and their icons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdlib.h>
#include <strsafe.h>

#include "recent.h"
#include "startpage.h"

#define RECENT_LIST L"sites.txt"
#define RECENT_LIST_LIMIT (64 * 1024)
#define RECENT_ICON_LIMIT (256 * 1024)
#define RECENT_ICON_DAYS 7

typedef struct _ICON_REQUEST
{
    WCHAR Url[START_URL_LENGTH];
    WCHAR Path[MAX_PATH];
} ICON_REQUEST;

static WCHAR Directory[MAX_PATH];
static RECENT_FETCH FetchIcon;

static BOOL
ReadWhole(PCWSTR Path, DWORD Limit, char **Data, DWORD *Length)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER Size;
    BOOL Done = FALSE;

    *Data = NULL;
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (GetFileSizeEx(File, &Size) && Size.QuadPart <= Limit && (*Data = malloc((size_t)Size.QuadPart + 1)))
    {
        Done = ReadFile(File, *Data, (DWORD)Size.QuadPart, Length, NULL) && *Length == Size.QuadPart;
        if (Done)
            (*Data)[*Length] = 0;
    }
    CloseHandle(File);
    if (!Done)
    {
        free(*Data);
        *Data = NULL;
    }
    return Done;
}

/* Another window can read the old file or the new one, but never half of it */
static BOOL
WriteWhole(PCWSTR Path, const void *Data, DWORD Length)
{
    WCHAR Temporary[MAX_PATH];
    DWORD Written = 0;
    HANDLE File;
    BOOL Done;

    if (!GetTempFileNameW(Directory, L"new", 0, Temporary))
        return FALSE;
    File = CreateFileW(Temporary, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    Done = File != INVALID_HANDLE_VALUE && WriteFile(File, Data, Length, &Written, NULL) && Written == Length;
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    Done = Done && MoveFileExW(Temporary, Path, MOVEFILE_REPLACE_EXISTING);
    if (!Done)
        DeleteFileW(Temporary);
    return Done;
}

static char *
ReadList(void)
{
    WCHAR Path[MAX_PATH];
    char *List;
    DWORD Length;

    if (Directory[0] && PathCombineW(Path, Directory, RECENT_LIST) && ReadWhole(Path, RECENT_LIST_LIMIT, &List, &Length))
        return List;
    return calloc(1, 1);
}

static BOOL
IconName(const char *Url, PWSTR Name, size_t Size)
{
    ULONGLONG Hash = 14695981039346656037ULL;
    char Site[START_TITLE_LENGTH];

    if (!StartSite(Url, Site, sizeof(Site)))
        return FALSE;
    for (const char *Character = Site; *Character; Character++)
        Hash = (Hash ^ (unsigned char)*Character) * 1099511628211ULL;
    return SUCCEEDED(StringCchPrintfW(Name, Size, L"%016I64x.icon", Hash));
}

/* Only the sites of the list keep their icons */
static void
RemoveIcons(const char *List)
{
    WCHAR Names[START_SITES][32], Path[MAX_PATH];
    char Url[START_URL_LENGTH], Title[START_TITLE_LENGTH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    int Count = 0;

    while (Count < START_SITES && StartNext(&List, Url, sizeof(Url), Title, sizeof(Title)))
    {
        if (IconName(Url, Names[Count], ARRAYSIZE(Names[Count])))
            Count++;
    }
    if (!PathCombineW(Path, Directory, L"*.icon"))
        return;
    Find = FindFirstFileW(Path, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        int Index = 0;

        while (Index < Count && _wcsicmp(Names[Index], Data.cFileName))
            Index++;
        if (Index == Count && PathCombineW(Path, Directory, Data.cFileName))
            DeleteFileW(Path);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
}

static void
WriteList(const char *List)
{
    WCHAR Path[MAX_PATH];

    if (!Directory[0] || !PathCombineW(Path, Directory, RECENT_LIST))
        return;
    if (*List)
        WriteWhole(Path, List, (DWORD)strlen(List));
    else
        DeleteFileW(Path);
    RemoveIcons(List);
}

static DWORD WINAPI
IconThread(LPVOID Context)
{
    ICON_REQUEST *Request = Context;
    unsigned char *Icon = NULL;
    SIZE_T Length = 0;
    size_t IconLength = 0;
    PSTR Data = NULL;

    if (FetchIcon(Request->Url, &Data, &Length) && Length <= RECENT_ICON_LIMIT)
        Icon = StartIcon((const unsigned char *)Data, Length, &IconLength);
    /* An empty file keeps the browser from asking a site without an icon again on every visit */
    WriteWhole(Request->Path, Icon ? Icon : (const unsigned char *)"", Icon ? (DWORD)IconLength : 0);
    free(Icon);
    free(Data);
    free(Request);
    return 0;
}

static void
UpdateIcon(const char *Url, const char *Html, SIZE_T Length)
{
    char Link[START_URL_LENGTH];
    WCHAR Base[START_URL_LENGTH], Href[START_URL_LENGTH], Name[32];
    ICON_REQUEST *Request;
    WIN32_FILE_ATTRIBUTE_DATA Data;
    ULARGE_INTEGER Now, Then;
    FILETIME Time;
    DWORD Size;
    HANDLE Thread;

    if (!StartIconLink(Html, Length, Link, sizeof(Link)))
        StringCchCopyA(Link, sizeof(Link), "/favicon.ico");
    if (!IconName(Url, Name, ARRAYSIZE(Name)) || !MultiByteToWideChar(CP_UTF8, 0, Url, -1, Base, ARRAYSIZE(Base)) ||
        !MultiByteToWideChar(CP_UTF8, 0, Link, -1, Href, ARRAYSIZE(Href)) || !(Request = calloc(1, sizeof(*Request))))
    {
        return;
    }
    Size = ARRAYSIZE(Request->Url);
    if (!PathCombineW(Request->Path, Directory, Name) || FAILED(UrlCombineW(Base, Href, Request->Url, &Size, 0)) ||
        (_wcsnicmp(Request->Url, L"http://", 7) && _wcsnicmp(Request->Url, L"https://", 8)))
    {
        free(Request);
        return;
    }
    if (GetFileAttributesExW(Request->Path, GetFileExInfoStandard, &Data))
    {
        GetSystemTimeAsFileTime(&Time);
        Now.LowPart = Time.dwLowDateTime;
        Now.HighPart = Time.dwHighDateTime;
        Then.LowPart = Data.ftLastWriteTime.dwLowDateTime;
        Then.HighPart = Data.ftLastWriteTime.dwHighDateTime;
        if (Now.QuadPart >= Then.QuadPart && Now.QuadPart - Then.QuadPart < RECENT_ICON_DAYS * 864000000000ULL)
        {
            free(Request);
            return;
        }
    }
    Thread = CreateThread(NULL, 0, IconThread, Request, 0, NULL);
    if (Thread)
        CloseHandle(Thread);
    else
        free(Request);
}

void
RecentStartup(RECENT_FETCH Fetch)
{
    WCHAR Base[MAX_PATH];

    FetchIcon = Fetch;
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, Base)) ||
        !PathCombineW(Directory, Base, L"LiberNT\\Web Browser\\Recent"))
    {
        Directory[0] = 0;
        return;
    }
    SHCreateDirectoryExW(NULL, Directory, NULL);
}

void
RecentAdd(const char *Url, const char *Title, const char *Html, SIZE_T Length)
{
    char *List, *Changed;

    if (!Directory[0] || !(List = ReadList()))
        return;
    Changed = StartAdd(List, Url, Title);
    if (Changed)
    {
        WriteList(Changed);
        UpdateIcon(Url, Html, Length);
    }
    free(Changed);
    free(List);
}

void
RecentRemove(const char *Url)
{
    char *List = ReadList(), *Changed = List ? StartRemove(List, Url) : NULL;

    if (Changed)
        WriteList(Changed);
    free(Changed);
    free(List);
}

void
RecentClear(void)
{
    WriteList("");
}

char *
RecentPage(const char *Logo, const char *Hint, const char *Heading, const char *Clear, SIZE_T *Length)
{
    const START_TEXTS Texts = { Logo, Hint, Heading, Clear };
    char Url[START_URL_LENGTH], Title[START_TITLE_LENGTH];
    char *Icons[START_SITES] = { NULL }, *List = ReadList(), *Page;
    const char *Next = List;
    size_t PageLength = 0;

    if (!List)
        return NULL;
    for (int Index = 0; Index < START_SITES && StartNext(&Next, Url, sizeof(Url), Title, sizeof(Title)); Index++)
    {
        WCHAR Name[32], Path[MAX_PATH];
        DWORD IconLength;
        char *Icon;

        if (!IconName(Url, Name, ARRAYSIZE(Name)) || !PathCombineW(Path, Directory, Name) ||
            !ReadWhole(Path, RECENT_ICON_LIMIT + 22, &Icon, &IconLength))
        {
            continue;
        }
        if (IconLength)
            Icons[Index] = StartDataUrl((const unsigned char *)Icon, IconLength);
        free(Icon);
    }
    Page = StartHtml(&Texts, List, Icons, &PageLength);
    for (int Index = 0; Index < START_SITES; Index++)
        free(Icons[Index]);
    free(List);
    *Length = PageLength;
    return Page;
}
