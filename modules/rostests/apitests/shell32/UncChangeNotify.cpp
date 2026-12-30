/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the shell announces when something is renamed in a folder on a network share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <uncshare.h>
#include <waitlimit.h>

/*
 * A server may send the old and the new name of a renamed file in two answers; Samba does so. The changes are made
 * with the file functions, which announce nothing themselves, so all announcements come from the watched folder.
 */
#define WM_FOLDER       (WM_APP + 1)
#define WM_DESKTOP      (WM_APP + 2)
#define MARKERS         100

/* the same share by another name of its server, which to the server is another client */
#define UNC_OTHER_ENV L"APITEST_UNC_OTHER"

static WCHAR Watched[MAX_PATH], Changed[MAX_PATH], Heard[2048], Awaited[MAX_PATH], Next[MAX_PATH];
static BOOL Arrived, Missed, Broken;
static UINT DesktopRenames;

static PCWSTR
NameOf(_In_opt_ PCIDLIST_ABSOLUTE Pidl, _Out_writes_(MAX_PATH) PWSTR Path)
{
    if (!Pidl)
        return L"nothing";
    if (!SHGetPathFromIDListW(Pidl, Path))
        return L"no path";
    return PathFindFileNameW(Path);
}

static VOID
Add(_In_ PCWSTR Event, _In_opt_ PCIDLIST_ABSOLUTE First, _In_opt_ PCIDLIST_ABSOLUTE Second)
{
    WCHAR Path1[MAX_PATH], Path2[MAX_PATH], Text[2 * MAX_PATH];

    if (Second)
        StringCchPrintfW(Text, _countof(Text), L"%s %s > %s;", Event, NameOf(First, Path1), NameOf(Second, Path2));
    else
        StringCchPrintfW(Text, _countof(Text), L"%s %s;", Event, NameOf(First, Path1));
    StringCchCatW(Heard, _countof(Heard), Text);
}

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PIDLIST_ABSOLUTE *Pidls;
    WCHAR Path[MAX_PATH];
    HANDLE Lock;
    LONG Event;

    if (Message != WM_FOLDER && Message != WM_DESKTOP)
        return DefWindowProcW(Window, Message, wParam, lParam);
    Lock = SHChangeNotification_Lock((HANDLE)wParam, (DWORD)lParam, &Pidls, &Event);
    if (!Lock)
        return 0;
    Event &= ~SHCNE_INTERRUPT;
    if (Message == WM_DESKTOP)
        DesktopRenames++;
    else if (Event == SHCNE_CREATE && !_wcsnicmp(NameOf(Pidls[0], Path), L"marker", 6))
        Arrived |= !Awaited[0] || !_wcsicmp(PathFindFileNameW(Path), Awaited);
    else if (Event == SHCNE_CREATE && !_wcsnicmp(NameOf(Pidls[0], Path), L"next", 4))
        Missed |= !_wcsicmp(PathFindFileNameW(Path), Next);
    else if (Event == SHCNE_CREATE)
        Add(L"create", Pidls[0], NULL);
    else if (Event == SHCNE_MKDIR)
        Add(L"mkdir", Pidls[0], NULL);
    else if (Event == SHCNE_DELETE)
        Add(L"delete", Pidls[0], NULL);
    else if (Event == SHCNE_RMDIR)
        Add(L"rmdir", Pidls[0], NULL);
    else if (Event == SHCNE_RENAMEITEM)
        Add(L"rename", Pidls[0], Pidls[1]);
    else if (Event == SHCNE_RENAMEFOLDER)
        Add(L"rename folder", Pidls[0], Pidls[1]);
    else if (Event == SHCNE_UPDATEDIR && !_wcsicmp(NameOf(Pidls[0], Path), PathFindFileNameW(Watched)))
        Missed = TRUE;
    SHChangeNotification_Unlock(Lock);
    return 0;
}

static PCWSTR
In(_In_ PCWSTR Name, _Out_writes_(MAX_PATH) PWSTR Path)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", Changed, Name);
    return Path;
}

static VOID
MakeFile(_In_ PCWSTR Name)
{
    WCHAR Path[MAX_PATH];
    HANDLE File = CreateFileW(In(Name, Path), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);

    ok(File != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Name, GetLastError());
    CloseHandle(File);
}

/* With the long limit a lost announcement ends the wait too: the one for the next file comes first, or the shell says that
 * the whole folder changed. */
static BOOL
HearMarker(_In_ UINT Number, _In_ DWORD Limit)
{
    WCHAR Name[32], Path[MAX_PATH];
    ULONGLONG End;
    MSG Message;
    DWORD Wait;

    StringCchPrintfW(Name, _countof(Name), L"marker%u.txt", Number);
    StringCchCopyW(Awaited, _countof(Awaited), Number < MARKERS ? L"" : Name);
    Arrived = Missed = FALSE;
    DeleteFileW(In(Name, Path));
    MakeFile(Name);
    StringCchPrintfW(Next, _countof(Next), L"next%u.txt", Number);
    if (Limit == WAIT_LIMIT)
    {
        DeleteFileW(In(Next, Path));
        MakeFile(Next);
    }
    End = GetTickCount64() + Limit;
    while (!Arrived && !Missed)
    {
        Wait = WaitWithMessages(0, NULL, QS_ALLINPUT, End);
        Broken = Wait != WAIT_OBJECT_0 && Wait != WAIT_TIMEOUT;
        ok(!Broken, "The wait fails: %lu, error %lu\n", Wait, GetLastError());
        if (Wait != WAIT_OBJECT_0)
            break;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return Arrived;
}

static VOID
Clean(VOID)
{
    static const PCWSTR Names[] = { L"old.txt", L"new.txt", L"old folder", L"new folder" };
    WCHAR Path[MAX_PATH], Name[32];
    ULONG i;

    for (i = 0; i < _countof(Names); i++)
    {
        DeleteFileW(In(Names[i], Path));
        RemoveDirectoryW(Path);
    }
    for (i = 0; i <= MARKERS + 4; i++)
    {
        StringCchPrintfW(Name, _countof(Name), L"marker%lu.txt", i);
        DeleteFileW(In(Name, Path));
        StringCchPrintfW(Name, _countof(Name), L"next%lu.txt", i);
        DeleteFileW(In(Name, Path));
    }
    RemoveDirectoryW(Changed);
}

static VOID
Rename(_In_ PCWSTR Old, _In_ PCWSTR New, _In_ UINT Marker, _In_ PCWSTR Expected, _In_ PCWSTR Expected2)
{
    WCHAR Path1[MAX_PATH], Path2[MAX_PATH];
    ULONG i;

    /* looking for files that are not there makes a client remember which ones are */
    StringCchPrintfW(Path1, _countof(Path1), L"%s\\missing.txt", Watched);
    for (i = 0; i < 3; i++)
        ok(GetFileAttributesW(Path1) == INVALID_FILE_ATTRIBUTES, "%ls is there\n", Path1);

    Heard[0] = UNICODE_NULL;
    ok(MoveFileW(In(Old, Path1), In(New, Path2)), "%ls: error %lu\n", Old, GetLastError());
    ok(HearMarker(Marker, WAIT_LIMIT), "%ls: the shell missed changes\n", Old);
    ok(!wcscmp(Heard, Expected) || !wcscmp(Heard, Expected2), "%ls: \"%ls\", not \"%ls\"\n", Old, Heard, Expected);
}

static VOID
TestRenames(_In_ PCWSTR Other)
{
    Rename(L"old.txt", L"new.txt", MARKERS, L"rename old.txt > new.txt;", L"");
    /* Windows 11 announces a folder both ways */
    Rename(L"old folder", L"new folder", MARKERS + 1, L"rename folder old folder > new folder;",
           L"rename folder old folder > new folder;rename old folder > new folder;");
    if (Other[0])
    {
        StringCchPrintfW(Changed, _countof(Changed), L"%s\\%snotify", Other, UNC_SCRATCH_PREFIX);
        Rename(L"new.txt", L"old.txt", MARKERS + 2, L"rename new.txt > old.txt;", L"");
        Rename(L"new folder", L"old folder", MARKERS + 3, L"rename folder new folder > old folder;",
               L"rename folder new folder > old folder;rename new folder > old folder;");
        StringCchCopyW(Changed, _countof(Changed), Watched);
    }
    else
    {
        skip("APITEST_UNC_OTHER does not name the share a second time\n");
    }
}

START_TEST(UncChangeNotify)
{
    SHChangeNotifyEntry Entry = { NULL, FALSE }, Desktop = { NULL, FALSE };
    ULONG FolderId, DesktopId;
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Other[MAX_PATH] = L"";
    BOOL SignedIn, OtherSignedIn = FALSE;
    WNDCLASSW Class = { 0 };
    PIDLIST_ABSOLUTE Pidl, DesktopPidl = NULL;
    HWND Window;
    ULONGLONG End;
    UINT Marker;

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    if (!GetShellWindow())
    {
        skip("No shell window\n");
        return;
    }
    SignedIn = UncSignIn(Root);
    if (GetEnvironmentVariableW(UNC_OTHER_ENV, Other, _countof(Other)) && _wcsicmp(Other, Root) != 0)
        OtherSignedIn = UncSignIn(Other);
    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only for this account\n");
        goto SignOut;
    }

    StringCchPrintfW(Watched, _countof(Watched), L"%s\\%snotify", Root, UNC_SCRATCH_PREFIX);
    StringCchCopyW(Changed, _countof(Changed), Watched);
    Clean();
    ok(CreateDirectoryW(Watched, NULL), "error %lu\n", GetLastError());
    MakeFile(L"old.txt");
    ok(CreateDirectoryW(In(L"old folder", Path), NULL), "error %lu\n", GetLastError());

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"UncChangeNotify";
    RegisterClassW(&Class);
    Window = CreateWindowW(Class.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "error %lu\n", GetLastError());

    Pidl = ILCreateFromPathW(Watched);
    ok(Pidl != NULL, "no item for %ls\n", Watched);
    Entry.pidl = Pidl;
    SHGetSpecialFolderLocation(NULL, CSIDL_DESKTOP, &DesktopPidl);
    Desktop.pidl = DesktopPidl;
    FolderId = SHChangeNotifyRegister(Window, SHCNRF_InterruptLevel | SHCNRF_NewDelivery,
                                      SHCNE_CREATE | SHCNE_MKDIR | SHCNE_DELETE | SHCNE_RMDIR | SHCNE_RENAMEITEM |
                                      SHCNE_RENAMEFOLDER | SHCNE_UPDATEDIR, WM_FOLDER, 1, &Entry);
    ok(FolderId != 0, "not registered\n");
    DesktopId = SHChangeNotifyRegister(Window, SHCNRF_InterruptLevel | SHCNRF_NewDelivery,
                                       SHCNE_RENAMEITEM | SHCNE_RENAMEFOLDER, WM_DESKTOP, 1, &Desktop);
    ok(DesktopId != 0, "not registered\n");

    /* the watch starts at some moment after the registration, any of these markers shows that it did */
    End = GetTickCount64() + WAIT_LIMIT;
    for (Marker = 0; !HearMarker(Marker % MARKERS, 300) && !Missed && !Broken && GetTickCount64() < End; Marker++)
        ;
    /* the announcements of the other markers end with this one */
    while ((Arrived || Missed) && !HearMarker(MARKERS + 4, WAIT_LIMIT) && GetTickCount64() < End)
        ;
    ok(Arrived, "The shell does not tell of new files\n");
    if (Arrived)
        TestRenames(Other);
    ok(DesktopRenames == 0, "%u renames on the desktop\n", DesktopRenames);

    SHChangeNotifyDeregister(DesktopId);
    SHChangeNotifyDeregister(FolderId);
    DestroyWindow(Window);
    ILFree(Pidl);
    ILFree(DesktopPidl);
    Clean();

SignOut:
    if (OtherSignedIn)
        UncSignOut(Other);
    if (SignedIn)
        UncSignOut(Root);
}
