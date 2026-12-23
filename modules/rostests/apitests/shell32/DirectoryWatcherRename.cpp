/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A rename that a watched folder reports in two parts
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define SHChangeNotify RecordNotify
#define ros_dbg_log IgnoreLog
#include "../../../../dll/win32/shell32/shelldesktop/CDirectoryWatcher.cpp"
#undef WINE_DEFAULT_DEBUG_CHANNEL
#define WINE_DEFAULT_DEBUG_CHANNEL(Channel) C_ASSERT(TRUE)
#include "../../../../dll/win32/shell32/shelldesktop/CDirectoryList.cpp"
#undef SHChangeNotify
#include <apitest.h>

EXTERN_C int
IgnoreLog(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
          const char *Function, const int Line, const char *Format, ...)
{
    return 0;
}

static LONG Event;
static ULONG Events;
static WCHAR First[MAX_PATH], Second[MAX_PATH], Base[MAX_PATH];

EXTERN_C void WINAPI
RecordNotify(LONG wEventId, UINT uFlags, LPCVOID dwItem1, LPCVOID dwItem2)
{
    ok((uFlags & SHCNF_TYPE) == SHCNF_PATHW, "flags 0x%x\n", uFlags);
    Event = wEventId & ~SHCNE_INTERRUPT;
    Events++;
    StringCchCopyW(First, _countof(First), dwItem1 ? (PCWSTR)dwItem1 : L"nothing");
    StringCchCopyW(Second, _countof(Second), dwItem2 ? (PCWSTR)dwItem2 : L"nothing");
}

struct Watcher : CDirectoryWatcher
{
    Watcher() : CDirectoryWatcher(NULL, Base, FALSE)
    {
    }

    /* one answer of the server, with one or two changes */
    void Answer(DWORD Action1, PCWSTR Name1, DWORD Action2 = 0, PCWSTR Name2 = NULL)
    {
        PFILE_NOTIFY_INFORMATION Info = (PFILE_NOTIFY_INFORMATION)m_buffer;

        ZeroMemory(m_buffer, sizeof(m_buffer));
        Events = 0;
        Info->Action = Action1;
        Info->FileNameLength = (DWORD)(wcslen(Name1) * sizeof(WCHAR));
        CopyMemory(Info->FileName, Name1, Info->FileNameLength);
        if (Name2)
        {
            Info->NextEntryOffset = 256;
            Info = (PFILE_NOTIFY_INFORMATION)((PBYTE)Info + 256);
            Info->Action = Action2;
            Info->FileNameLength = (DWORD)(wcslen(Name2) * sizeof(WCHAR));
            CopyMemory(Info->FileName, Name2, Info->FileNameLength);
        }
        ProcessNotification();
    }
};

static PCWSTR
In(PCWSTR Name, PWSTR Path)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", Base, Name);
    return Path;
}

static void
Expect(int Line, ULONG Count, LONG ExpectedEvent, PCWSTR Name1, PCWSTR Name2)
{
    WCHAR Path[MAX_PATH];

    ok_(__FILE__, Line)(Events == Count, "%lu events\n", Events);
    if (!Count || !Events)
        return;
    ok_(__FILE__, Line)(Event == ExpectedEvent, "event 0x%lx, not 0x%lx\n", Event, ExpectedEvent);
    ok_(__FILE__, Line)(!wcscmp(First, In(Name1, Path)), "first \"%ls\"\n", First);
    ok_(__FILE__, Line)(!wcscmp(Second, Name2 ? In(Name2, Path) : L"nothing"), "second \"%ls\"\n", Second);
}
#define expect(Count, Event, Name1, Name2) Expect(__LINE__, Count, Event, Name1, Name2)

START_TEST(DirectoryWatcherRename)
{
    WCHAR Path[MAX_PATH], Path2[MAX_PATH];

    GetTempPathW(_countof(Base), Base);
    GetLongPathNameW(Base, Base, _countof(Base));
    StringCchCatW(Base, _countof(Base), L"apitest-watcher");
    CreateDirectoryW(Base, NULL);
    RemoveDirectoryW(In(L"new folder", Path));
    CreateDirectoryW(In(L"old folder", Path), NULL);
    CloseHandle(CreateFileW(In(L"new.txt", Path), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));
    CloseHandle(CreateFileW(In(L"newer.txt", Path), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));
    {
        Watcher Folder;

        ok(Folder.m_hDirectory != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());

        /* both parts in one answer */
        Folder.Answer(FILE_ACTION_RENAMED_OLD_NAME, L"old.txt", FILE_ACTION_RENAMED_NEW_NAME, L"new.txt");
        expect(1, SHCNE_RENAMEITEM, L"old.txt", L"new.txt");

        /* each part in its own */
        Folder.Answer(FILE_ACTION_RENAMED_OLD_NAME, L"older.txt");
        expect(0, 0, NULL, NULL);
        Folder.Answer(FILE_ACTION_RENAMED_NEW_NAME, L"newer.txt");
        expect(1, SHCNE_RENAMEITEM, L"older.txt", L"newer.txt");

        ok(MoveFileW(In(L"old folder", Path), In(L"new folder", Path2)), "error %lu\n", GetLastError());
        Folder.Answer(FILE_ACTION_RENAMED_OLD_NAME, L"old folder");
        expect(0, 0, NULL, NULL);
        Folder.Answer(FILE_ACTION_RENAMED_NEW_NAME, L"new folder");
        expect(1, SHCNE_RENAMEFOLDER, L"old folder", L"new folder");

        /* an old name is used once, and a new name alone is a new file */
        Folder.Answer(FILE_ACTION_RENAMED_NEW_NAME, L"new.txt");
        expect(1, SHCNE_CREATE, L"new.txt", NULL);
    }
    RemoveDirectoryW(In(L"new folder", Path));
    RemoveDirectoryW(In(L"old folder", Path));
    DeleteFileW(In(L"new.txt", Path));
    DeleteFileW(In(L"newer.txt", Path));
    RemoveDirectoryW(Base);
}
