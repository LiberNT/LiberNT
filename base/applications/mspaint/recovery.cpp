/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Copies of unsaved pictures for the next start after a crash
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "recovery.h"
#include "codec.h"

#include <shlwapi.h>
#include <strsafe.h>

namespace Paint
{

static const DWORD SaveEvery = 60000;
static const DWORD Rest = 20;

Recovery::Recovery() : m_Lock(INVALID_HANDLE_VALUE), m_Next(1), m_Due(0), m_Waiting(false)
{
    m_Folder[0] = 0;
}

Recovery::~Recovery()
{
    if (m_Lock != INVALID_HANDLE_VALUE)
        CloseHandle(m_Lock);
}

bool Recovery::Open(const wchar_t *folder)
{
    wchar_t path[MAX_PATH];

    if (FAILED(StringCchCopyW(m_Folder, ARRAYSIZE(m_Folder), folder)) || lstrlenW(folder) > MAX_PATH - 64)
        return false;
    if (!CreateDirectoryW(m_Folder, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return false;
    StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\%lu.lock", m_Folder, GetCurrentProcessId());
    m_Lock = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    return m_Lock != INVALID_HANDLE_VALUE;
}

void Recovery::PathOf(unsigned id, const wchar_t *extension, wchar_t *out) const
{
    StringCchPrintfW(out, MAX_PATH, L"%s\\%lu-%u.%s", m_Folder, GetCurrentProcessId(), id, extension);
}

bool Recovery::Alive(const wchar_t *name) const
{
    wchar_t path[MAX_PATH], owner[16];
    HANDLE file;
    int i;

    for (i = 0; name[i] >= '0' && name[i] <= '9' && i < 15; i++)
        owner[i] = name[i];
    owner[i] = 0;
    if ((DWORD)StrToIntW(owner) == GetCurrentProcessId())
        return false;
    StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\%s.lock", m_Folder, owner);
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (file != INVALID_HANDLE_VALUE)
    {
        CloseHandle(file);
        DeleteFileW(path);
        return false;
    }
    return GetLastError() == ERROR_SHARING_VIOLATION || GetLastError() == ERROR_ACCESS_DENIED;
}

int Recovery::Restore(Studio *studio, const wchar_t *format)
{
    List<WIN32_FIND_DATAW> found;
    wchar_t path[MAX_PATH], from[MAX_PATH], mine[MAX_PATH], title[MAX_PATH], shown[MAX_PATH];
    WIN32_FIND_DATAW item;
    HANDLE search;
    int count = 0;

    if (m_Lock == INVALID_HANDLE_VALUE)
        return 0;
    StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\*.lpaint", m_Folder);
    search = FindFirstFileW(path, &item);
    if (search == INVALID_HANDLE_VALUE)
        return 0;
    do
        found.Add(item);
    while (FindNextFileW(search, &item));
    FindClose(search);
    for (int i = 0; i < found.Count(); i++)
    {
        Document *document;
        DWORD done = 0;
        HANDLE file;
        int index;
        if (Alive(found[i].cFileName))
            continue;
        StringCchPrintfW(from, ARRAYSIZE(from), L"%s\\%s", m_Folder, found[i].cFileName);
        do
            PathOf(m_Next++, L"lpaint", mine);
        while (lstrcmpiW(mine, from) && GetFileAttributesW(mine) != INVALID_FILE_ATTRIBUTES);
        if (lstrcmpiW(mine, from) && !MoveFileW(from, mine))
            continue;
        title[0] = 0;
        PathRenameExtensionW(from, L".txt");
        file = CreateFileW(from, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (file != INVALID_HANDLE_VALUE)
        {
            if (!ReadFile(file, title, sizeof(title) - sizeof(wchar_t), &done, NULL))
                done = 0;
            CloseHandle(file);
            title[done / sizeof(wchar_t)] = 0;
        }
        PathOf(m_Next - 1, L"txt", path);
        if (lstrcmpiW(path, from))
            MoveFileExW(from, path, MOVEFILE_REPLACE_EXISTING);
        if (LoadPicture(mine, L"", &document) != LoadResult::Good)
        {
            PathRenameExtensionW(mine, L".damaged");
            PathOf(m_Next - 1, L"lpaint", from);
            MoveFileExW(from, mine, MOVEFILE_REPLACE_EXISTING);
            continue;
        }
        Format(shown, ARRAYSIZE(shown), format, title, 0, 0);
        document->MarkChanged();
        index = studio->AddTab(document, L"", shown);
        if (index < 0)
            continue;
        studio->At(index)->RecoveryId = m_Next - 1;
        studio->At(index)->RecoveryStamp = document->Stamp();
        count++;
    }
    return count;
}

void Recovery::WriteName(const Tab *tab, const wchar_t *path) const
{
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD done;

    if (file == INVALID_HANDLE_VALUE)
        return;
    WriteFile(file, tab->Title, (DWORD)(lstrlenW(tab->Title) * sizeof(wchar_t)), &done, NULL);
    CloseHandle(file);
}

void Recovery::Save(Studio *studio, DWORD now)
{
    DWORD start = GetTickCount();

    if (m_Lock == INVALID_HANDLE_VALUE)
        return;
    if (!m_Waiting)
    {
        m_Waiting = true;
        m_Due = now + SaveEvery;
    }
    if ((int32_t)(now - m_Due) < 0 || studio->Busy())
        return;
    for (int i = 0; i < studio->TabCount(); i++)
    {
        Tab *tab = studio->At(i);
        wchar_t path[MAX_PATH];
        if (!tab->Doc->Modified())
        {
            Forget(tab);
            continue;
        }
        if (tab->Doc->Editing() || (tab->RecoveryId && tab->RecoveryStamp == tab->Doc->Stamp()))
            continue;
        if (!tab->RecoveryId)
            tab->RecoveryId = m_Next++;
        PathOf(tab->RecoveryId, L"txt", path);
        WriteName(tab, path);
        PathOf(tab->RecoveryId, L"lpaint", path);
        if (SavePicture(tab->Doc, path))
            tab->RecoveryStamp = tab->Doc->Stamp();
    }
    m_Due = now + Max(SaveEvery, (GetTickCount() - start) * Rest);
}

void Recovery::Forget(Tab *tab)
{
    wchar_t path[MAX_PATH];

    if (!tab->RecoveryId || m_Lock == INVALID_HANDLE_VALUE)
        return;
    PathOf(tab->RecoveryId, L"lpaint", path);
    DeleteFileW(path);
    PathOf(tab->RecoveryId, L"txt", path);
    DeleteFileW(path);
    tab->RecoveryId = 0;
}

}
