/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Copies of unsaved pictures for the next start after a crash
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "studio.h"

#include <windows.h>

namespace Paint
{

class Recovery
{
public:
    Recovery();
    ~Recovery();

    bool Open(const wchar_t *folder);
    int Restore(Studio *studio, const wchar_t *format);
    void Save(Studio *studio, DWORD now);
    void Forget(Tab *tab);

private:
    Recovery(const Recovery &);
    Recovery &operator=(const Recovery &);

    bool Alive(const wchar_t *name) const;
    void PathOf(unsigned id, const wchar_t *extension, wchar_t *out) const;
    void WriteName(const Tab *tab, const wchar_t *path) const;

    wchar_t m_Folder[MAX_PATH];
    HANDLE m_Lock;
    unsigned m_Next;
    DWORD m_Due;
    bool m_Waiting;
};

}
