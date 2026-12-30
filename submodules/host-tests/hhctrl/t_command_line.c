/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A topic number of any length and a file name of any length on the command line are read inside their buffers, and a file without a topic opens its default page
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/hhctrl.ocx/hhctrl.c"
#include <hostcheck.h>
#include <sys/wait.h>
#include <unistd.h>

struct list window_list = LIST_INIT(window_list);

static HHInfo Viewer;
static CHMInfo Help;
static WCHAR OpenedFile[MAX_PATH];
static DWORD ContextId;
static ULONG ContextLookups;
static WCHAR OpenedTopic[MAX_PATH];

WCHAR *wcsdup(const WCHAR *Source)
{
    size_t Size = (wcslen(Source) + 1) * sizeof(WCHAR);

    return memcpy(malloc(Size), Source, Size);
}

LPCWSTR skip_schema(LPCWSTR Url)
{
    return Url;
}

int WINAPI lstrlenW(LPCWSTR Text)
{
    return (int)wcslen(Text);
}

LPWSTR WINAPI lstrcatW(LPWSTR Target, LPCWSTR Source)
{
    LPWSTR Next = Target + wcslen(Target);

    while ((*Next++ = *Source++) != 0)
        ;
    return Target;
}

DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR Source, LPWSTR Target, DWORD Size)
{
    DWORD Length = (DWORD)wcslen(Source) + 1;

    if (Target && Length <= Size)
        memcpy(Target, Source, Length * sizeof(WCHAR));
    return Length;
}

DWORD WINAPI GetFullPathNameW(LPCWSTR Name, DWORD Size, LPWSTR Target, LPWSTR *FilePart)
{
    DWORD Length = (DWORD)wcslen(Name) + 3;

    (void)FilePart;
    if (Length >= Size)
        return Length + 1;
    wcscat(wcscpy(Target, L"C:\\"), Name);
    return Length;
}

UINT WINAPI GetWindowsDirectoryW(LPWSTR Target, UINT Size)
{
    HOST_CHECK(Size == MAX_PATH);
    wcscpy(Target, L"C:\\Windows");
    return 10;
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Name)
{
    size_t Length = wcslen(Name);

    if (Length >= 5 && !wcscmp(Name + Length - 5, L"k.chm") && wcsncmp(Name, L"C:\\Windows", 10) == 0)
        return FILE_ATTRIBUTE_NORMAL;
    return wcscmp(Name, L"C:\\good.chm") ? INVALID_FILE_ATTRIBUTES : FILE_ATTRIBUTE_NORMAL;
}

INT WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCCH Source, INT SourceLength, LPWSTR Target, INT TargetLength)
{
    INT Index, Length = SourceLength < 0 ? (INT)strlen(Source) + 1 : SourceLength;

    (void)CodePage; (void)Flags;
    for (Index = 0; Index < Length && Index < TargetLength; Index++)
        Target[Index] = (UCHAR)Source[Index];
    return Length;
}

HWND WINAPI GetDesktopWindow(VOID)
{
    return NULL;
}

BOOL WINAPI GetMessageW(LPMSG Message, HWND Window, UINT First, UINT Last)
{
    (void)Message; (void)Window; (void)First; (void)Last;
    return FALSE;
}

HHInfo *CreateHelpViewer(HHInfo *Info, LPCWSTR File, HWND Caller)
{
    (void)Info; (void)Caller;
    wcscpy(OpenedFile, File);
    Viewer.pCHMInfo = &Help;
    Viewer.WinType.hwndHelp = (HWND)(ULONG_PTR)0x10;
    return &Viewer;
}

void ReleaseHelpViewer(HHInfo *Info)
{
    (void)Info;
}

LPWSTR FindContextAlias(CHMInfo *Info, DWORD Id)
{
    (void)Info;
    ContextId = Id;
    ContextLookups++;
    return NULL;
}

BOOL NavigateToChm(HHInfo *Info, LPCWSTR File, LPCWSTR Index)
{
    (void)Info; (void)File;
    wcscpy(OpenedTopic, Index ? Index : L"no topic");
    return TRUE;
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line,
                const char *Format, ...)
{
    (void)Class; (void)Channel; (void)File; (void)Function; (void)Line; (void)Format;
    return 0;
}

static VOID CheckId(const char *CommandLine, DWORD Expected)
{
    char *Line = strdup(CommandLine);

    ContextId = ~Expected;
    ContextLookups = 0;
    OpenedFile[0] = 0;
    HOST_CHECK(doWinMain(NULL, Line) == 0);
    HOST_CHECK_MSG(ContextLookups == 1 && ContextId == Expected, "%s: %u lookups, id %u", CommandLine, ContextLookups, ContextId);
    HOST_CHECK(!wcscmp(OpenedFile, L"C:\\good.chm"));
    free(Line);
}

static VOID TestShortIds(VOID)
{
    CheckId("-mapid 5 good.chm", 5);
    CheckId("-mapid 123456789 good.chm", 123456789);
    CheckId("-mapid 123456789 \"good.chm\"", 123456789);
    CheckId("-mapid 0 good.chm", 0);
}

static VOID TestTenDigits(VOID)
{
    CheckId("-mapid 1234567890 good.chm", 1234567890);
}

static VOID TestLargestId(VOID)
{
    CheckId("-mapid 4294967294 good.chm", 4294967294u);
}

static VOID TestLongNumber(VOID)
{
    CheckId("-mapid 000000000000000000000000000000000000000000000000000000000042 good.chm", 42);
}

static VOID TestHexadecimal(VOID)
{
    CheckId("-mapid 0x1f good.chm", 0x1f);
    CheckId("-mapid 0x1F good.chm", 0x1f);
    CheckId("-mapid 0xfffffffe good.chm", 0xfffffffe);
    CheckId("-mapid +0x10 \"good.chm\"", 0x10);
    CheckId("-mapid 0X1f good.chm", 0);
    CheckId("-mapid 1f good.chm", 1);
    CheckId("-mapid 010 good.chm", 10);
    CheckId("-mapid -12 good.chm", -12);
}

static VOID TestNoNumber(VOID)
{
    char *Line = strdup("-mapid");

    ContextLookups = 0;
    HOST_CHECK(doWinMain(NULL, Line) == 0);
    HOST_CHECK(!ContextLookups);
    free(Line);
}

static VOID LongName(WCHAR *Name, ULONG Length)
{
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
        Name[Index] = 'a';
    wcscpy(Name + Length - 5, L"k.chm");
}

static VOID TestLongFileName(VOID)
{
    WCHAR Name[1024];

    LongName(Name, 600);
    HOST_CHECK(!HtmlHelpW(NULL, Name, HH_DISPLAY_TOPIC, 0));
    HOST_CHECK(!HtmlHelpW(NULL, Name, HH_HELP_CONTEXT, 0));
}

static VOID TestHelpDirectory(VOID)
{
    static const WCHAR Directory[] = L"C:\\Windows\\help\\";
    ULONG Fits = MAX_PATH - ARRAY_SIZE(Directory);
    WCHAR Name[1024];

    LongName(Name, Fits);
    OpenedFile[0] = 0;
    HOST_CHECK(HtmlHelpW(NULL, Name, HH_HELP_CONTEXT, 0) != NULL);
    HOST_CHECK(wcslen(OpenedFile) == MAX_PATH - 1);
    HOST_CHECK(!wcsncmp(OpenedFile, Directory, ARRAY_SIZE(Directory) - 1));

    LongName(Name, Fits + 1);
    HOST_CHECK(!HtmlHelpW(NULL, Name, HH_HELP_CONTEXT, 0));
}

LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    (void)Window; (void)Message; (void)WParam; (void)LParam;
    return 0;
}

static VOID TestDefaultPage(VOID)
{
    HOST_CHECK(HtmlHelpW(NULL, L"good.chm", HH_DISPLAY_TOPIC, 0) != NULL);
    HOST_CHECK(!wcscmp(OpenedTopic, L"/default.htm"));
    Viewer.WinType.pszFile = L"";
    HOST_CHECK(HtmlHelpW(NULL, L"good.chm", HH_DISPLAY_TOPIC, 0) != NULL);
    HOST_CHECK(!wcscmp(OpenedTopic, L"/default.htm"));
    Viewer.WinType.pszFile = L"start.htm";
    HOST_CHECK(HtmlHelpW(NULL, L"good.chm", HH_DISPLAY_TOPIC, 0) != NULL);
    HOST_CHECK(!wcscmp(OpenedTopic, L"start.htm"));
    HOST_CHECK(HtmlHelpW(NULL, L"good.chm", HH_DISPLAY_TOPIC, (DWORD_PTR)L"other.htm") != NULL);
    HOST_CHECK(!wcscmp(OpenedTopic, L"other.htm"));
}

static VOID Run(const char *Name, VOID (*Test)(VOID))
{
    int Status;
    pid_t Child;

    fflush(stdout);
    fflush(stderr);
    Child = fork();
    if (Child == 0)
    {
        HostCheckFailures = 0;
        Test();
        fflush(stderr);
        _exit(HostCheckFailures != 0);
    }
    waitpid(Child, &Status, 0);
    HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s ended with 0x%x", Name, Status);
}

int main(void)
{
    Run("short numbers", TestShortIds);
    Run("ten digits", TestTenDigits);
    Run("largest number", TestLargestId);
    Run("long number", TestLongNumber);
    Run("hexadecimal", TestHexadecimal);
    Run("no number", TestNoNumber);
    Run("long file name", TestLongFileName);
    Run("name in the help directory", TestHelpDirectory);
    Run("default page", TestDefaultPage);
    return HOST_CHECK_DONE();
}
