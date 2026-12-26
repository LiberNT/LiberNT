/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that what a listed file already says is not asked from its server again
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <winsock2.h>
#include <propkey.h>
#include <shellutils.h>
#include "../include/waitlimit.h"

#define BIG_FILE L"\\\\127.0.0.1\\lntheld\\big.txt"
#define SMALL_FILE L"\\\\127.0.0.1\\lntheld\\small.txt"
#define BIG_SIZE 0x500000001ull
#define SMALL_SIZE 0x80000001ull

static SOCKET Listener = INVALID_SOCKET;
static LONG Connections;

/* counts a connection before its client learns that it is over */
static DWORD WINAPI CountingServerThread(PVOID)
{
    SOCKET Client;

    while ((Client = accept(Listener, NULL, NULL)) != INVALID_SOCKET)
    {
        InterlockedIncrement(&Connections);
        closesocket(Client);
    }
    return 0;
}

class CFileData : public IFileSystemBindData
{
public:
    CFileData(ULONGLONG Size) : m_Size(Size) {}
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IFileSystemBindData) ? static_cast<IFileSystemBindData *>(this)
                                                                                           : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP SetFindData(const WIN32_FIND_DATAW *) override { return S_OK; }
    STDMETHODIMP GetFindData(WIN32_FIND_DATAW *Data) override
    {
        ZeroMemory(Data, sizeof(*Data));
        Data->dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
        Data->nFileSizeLow = (DWORD)m_Size;
        Data->nFileSizeHigh = (DWORD)(m_Size >> 32);
        return S_OK;
    }

private:
    ULONGLONG m_Size;
};

static PIDLIST_ABSOLUTE CreateListedFile(PCWSTR Path, ULONGLONG Size)
{
    CFileData Data(Size);
    CComPtr<IBindCtx> Context;
    PIDLIST_ABSOLUTE Pidl = NULL;

    ok_hex(CreateBindCtx(0, &Context), S_OK);
    ok_hex(Context->RegisterObjectParam((LPOLESTR)STR_FILE_SYS_BIND_DATA, &Data), S_OK);
    ok_hex(SHParseDisplayName(Path, Context, &Pidl, 0, NULL), S_OK);
    return Pidl;
}

static void CheckNotAsked(PCSTR What)
{
    LONG Asked = InterlockedExchange(&Connections, 0);

    ok(!Asked, "%s asked the server %ld times\n", What, Asked);
}

static void TestSize(PCIDLIST_ABSOLUTE Pidl, ULONGLONG Size)
{
    CComPtr<IShellFolder2> Folder;
    PCUITEMID_CHILD Child;
    CComVariant Value;
    SHELLDETAILS Details;
    WCHAR Text[64], Expected[64];
    const SHCOLUMNID Column = { PKEY_Size.fmtid, PKEY_Size.pid };
    SFGAOF Attributes = SFGAO_FOLDER | SFGAO_STREAM | SFGAO_READONLY | SFGAO_LINK;

    ok_hex(SHBindToParent(Pidl, IID_PPV_ARG(IShellFolder2, &Folder), &Child), S_OK);
    CheckNotAsked("SHBindToParent");
    if (!Folder)
        return;
    ok_hex(Folder->GetDetailsEx(Child, &Column, &Value), S_OK);
    ok(Value.vt == VT_UI8 && Value.ullVal == Size, "The size is %I64x of type %u instead of %I64x\n", Value.ullVal, Value.vt, Size);
    CheckNotAsked("GetDetailsEx for the size");
    ok_hex(Folder->GetDetailsOf(Child, 1, &Details), S_OK);
    ok_hex(StrRetToBufW(&Details.str, Child, Text, _countof(Text)), S_OK);
    StrFormatKBSizeW(Size, Expected, _countof(Expected));
    ok_wstr(Text, Expected);
    CheckNotAsked("The size column");
    ok_hex(Folder->GetAttributesOf(1, &Child, &Attributes), S_OK);
    ok(!(Attributes & SFGAO_FOLDER), "The file is a folder: %#lx\n", Attributes);
    CheckNotAsked("GetAttributesOf");
}

START_TEST(SlowFolderItems)
{
    CCoInit Init;
    sockaddr_in Address = { 0 };
    CComHeapPtr<ITEMIDLIST> Big, Small;
    CComPtr<IShellFolder> Folder;
    PCUITEMID_CHILD Child;
    HANDLE Thread;
    WSADATA Data;
    HRESULT hr;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    Address.sin_family = AF_INET;
    Address.sin_port = htons(445);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Listener = socket(AF_INET, SOCK_STREAM, 0);
    if (Listener == INVALID_SOCKET || bind(Listener, (sockaddr *)&Address, sizeof(Address)) || listen(Listener, SOMAXCONN))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        WSACleanup();
        return;
    }
    Thread = CreateThread(NULL, 0, CountingServerThread, NULL, 0, NULL);

    Big.Attach(CreateListedFile(BIG_FILE, BIG_SIZE));
    Small.Attach(CreateListedFile(SMALL_FILE, SMALL_SIZE));
    CheckNotAsked("SHParseDisplayName with the data of the file");
    if (Big && Small)
    {
        TestSize(Big, BIG_SIZE);
        TestSize(Small, SMALL_SIZE);
        ok_hex(SHBindToParent(Big, IID_PPV_ARG(IShellFolder, &Folder), &Child), S_OK);
        hr = Folder ? Folder->CompareIDs(1, Child, ILFindLastID(Small)) : E_FAIL;
        ok(SUCCEEDED(hr) && (short)HRESULT_CODE(hr) > 0, "Sorting by size gives %#lx\n", hr);
        CheckNotAsked("Sorting by size");
    }

    closesocket(Listener);
    AwaitThread(Thread);
    CloseHandle(Thread);
    WSACleanup();
}
