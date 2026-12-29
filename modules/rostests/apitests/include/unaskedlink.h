/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A shortcut to a file of a server that nobody asks for the file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* a file that nobody has to ask the server for */
class CUnaskedFile : public IFileSystemBindData
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = riid == IID_IUnknown || riid == IID_IFileSystemBindData ? static_cast<IFileSystemBindData *>(this) : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP SetFindData(const WIN32_FIND_DATAW *) override { return S_OK; }
    STDMETHODIMP GetFindData(WIN32_FIND_DATAW *Data) override
    {
        ZeroMemory(Data, sizeof(*Data));
        Data->dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
        return S_OK;
    }
};

/* written by hand ([MS-SHLLINK] 2.1 and 2.2), because IShellLinkW asks the server when it gets a target */
static BOOL CreateUnaskedLink(PCWSTR Path, PCWSTR Target)
{
    struct
    {
        DWORD Size;
        CLSID Class;
        DWORD Flags;
        BYTE Rest[52];
        WORD ListSize;
    } Header = { 0x4C, CLSID_ShellLink, SLDF_HAS_ID_LIST | SLDF_UNICODE };
    CComPtr<IBindCtx> Context;
    CComHeapPtr<ITEMIDLIST> Item;
    CUnaskedFile Data;
    DWORD Written;
    HANDLE File;
    BOOL Done;

    C_ASSERT(FIELD_OFFSET(decltype(Header), ListSize) == 0x4C);
    if (FAILED(CreateBindCtx(0, &Context)) || FAILED(Context->RegisterObjectParam((LPOLESTR)STR_FILE_SYS_BIND_DATA, &Data)) ||
        FAILED(SHParseDisplayName(Target, Context, &Item, 0, NULL)))
        return FALSE;
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    *(int *)&Header.Rest[36] = SW_SHOWNORMAL;
    Header.ListSize = (WORD)ILGetSize(Item);
    Done = WriteFile(File, &Header, FIELD_OFFSET(decltype(Header), ListSize) + sizeof(WORD), &Written, NULL) &&
           WriteFile(File, Item, Header.ListSize, &Written, NULL);
    CloseHandle(File);
    return Done;
}
