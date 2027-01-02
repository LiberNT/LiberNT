/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The strings, numbers, flags and data blocks of a shell link
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* A string that starts with an at sign names a resource, the reader gets its text */
static HRESULT CopyField(PCWSTR Field, PWSTR Buffer, INT Count)
{
    if (Count <= 0)
        return E_INVALIDARG;
    Buffer[0] = UNICODE_NULL;
    return Field ? SHLoadIndirectString(Field, Buffer, Count, NULL) : S_OK;
}

static HRESULT CopyField(PCWSTR Field, PSTR Buffer, INT Count)
{
    CComHeapPtr<WCHAR> Text;
    HRESULT hr;

    if (Count <= 0)
        return E_INVALIDARG;
    Buffer[0] = ANSI_NULL;
    if (!Text.Allocate(Count))
        return E_OUTOFMEMORY;
    hr = CopyField(Field, Text, Count);
    if (SUCCEEDED(hr))
        SHUnicodeToAnsi(Text, Buffer, Count);
    return hr;
}

HRESULT CShellLink::SetField(CComHeapPtr<WCHAR> &Field, PCWSTR Value)
{
    PWSTR Copy = NULL;
    HRESULT hr;

    if (Field ? (Value && !wcscmp(Field, Value)) : !Value)
        return S_OK;
    if (Value)
    {
        hr = SHStrDupW(Value, &Copy);
        if (FAILED(hr))
            return hr;
    }
    Field.Free();
    Field.Attach(Copy);
    m_Dirty = TRUE;
    return S_OK;
}

HRESULT CShellLink::SetField(CComHeapPtr<WCHAR> &Field, PCSTR Value)
{
    CComHeapPtr<WCHAR> Wide;
    HRESULT hr;

    if (Value)
    {
        hr = SHStrDupA(Value, &Wide);
        if (FAILED(hr))
            return hr;
    }
    return SetField(Field, (PCWSTR)Wide);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetDescription(LPSTR Buffer, INT Count)
{
    return CopyField(m_Description, Buffer, Count);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetDescription(LPWSTR Buffer, INT Count)
{
    return CopyField(m_Description, Buffer, Count);
}

HRESULT STDMETHODCALLTYPE CShellLink::SetDescription(LPCSTR Description)
{
    return SetField(m_Description, Description);
}

HRESULT STDMETHODCALLTYPE CShellLink::SetDescription(LPCWSTR Description)
{
    return SetField(m_Description, Description);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetWorkingDirectory(LPSTR Buffer, INT Count)
{
    return CopyField(m_WorkingDirectory, Buffer, Count);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetWorkingDirectory(LPWSTR Buffer, INT Count)
{
    return CopyField(m_WorkingDirectory, Buffer, Count);
}

HRESULT STDMETHODCALLTYPE CShellLink::SetWorkingDirectory(LPCSTR Directory)
{
    return SetField(m_WorkingDirectory, Directory);
}

HRESULT STDMETHODCALLTYPE CShellLink::SetWorkingDirectory(LPCWSTR Directory)
{
    return SetField(m_WorkingDirectory, Directory);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetArguments(LPSTR Buffer, INT Count)
{
    return CopyField(m_Arguments, Buffer, Count);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetArguments(LPWSTR Buffer, INT Count)
{
    return CopyField(m_Arguments, Buffer, Count);
}

HRESULT STDMETHODCALLTYPE CShellLink::SetArguments(LPCSTR Arguments)
{
    return SetField(m_Arguments, Arguments);
}

HRESULT STDMETHODCALLTYPE CShellLink::SetArguments(LPCWSTR Arguments)
{
    return SetField(m_Arguments, Arguments);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetHotkey(WORD *Hotkey)
{
    *Hotkey = m_Header.wHotKey;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetHotkey(WORD Hotkey)
{
    if (m_Header.wHotKey != Hotkey)
    {
        m_Header.wHotKey = Hotkey;
        m_Dirty = TRUE;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetShowCmd(INT *ShowCommand)
{
    *ShowCommand = m_Header.nShowCommand;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetShowCmd(INT ShowCommand)
{
    if (m_Header.nShowCommand != (DWORD)ShowCommand)
    {
        m_Header.nShowCommand = ShowCommand;
        m_Dirty = TRUE;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetFlags(DWORD *Flags)
{
    *Flags = m_Header.dwFlags;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetFlags(DWORD Flags)
{
    if (m_Header.dwFlags == Flags)
        return S_FALSE;
    m_Header.dwFlags = Flags;
    m_Dirty = TRUE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::AddDataBlock(void *Block)
{
    if (SHAddDataBlock(&m_Blocks, (const DATABLOCK_HEADER *)Block))
        m_Dirty = TRUE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::CopyDataBlock(DWORD Signature, void **Block)
{
    const DATABLOCK_HEADER *Found = SHFindDataBlock(m_Blocks, Signature);

    *Block = NULL;
    if (!Found)
        return E_FAIL;
    *Block = LocalAlloc(LMEM_FIXED, Found->cbSize);
    if (!*Block)
        return E_OUTOFMEMORY;
    CopyMemory(*Block, Found, Found->cbSize);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::RemoveDataBlock(DWORD Signature)
{
    if (SHRemoveDataBlock(&m_Blocks, Signature))
        m_Dirty = TRUE;
    return S_OK;
}
