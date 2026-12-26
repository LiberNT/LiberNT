/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Preview handlers that say what they got and on which thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <propsys.h>
#include <strsafe.h>
#include <new>
#include "panehandler.h"

static LONG s_Objects;

class CRecord
{
public:
    CRecord() : m_Data(NULL)
    {
        m_Section = OpenFileMappingW(FILE_MAP_WRITE, FALSE, PANE_HANDLER_SECTION);
        if (m_Section)
            m_Data = static_cast<PANE_HANDLER_DATA *>(MapViewOfFile(m_Section, FILE_MAP_WRITE, 0, 0, sizeof(*m_Data)));
    }
    ~CRecord()
    {
        if (m_Data)
            UnmapViewOfFile(m_Data);
        if (m_Section)
            CloseHandle(m_Section);
    }
    PANE_HANDLER_DATA *operator->() const { return m_Data; }
    explicit operator bool() const { return m_Data != NULL; }

private:
    HANDLE m_Section;
    PANE_HANDLER_DATA *m_Data;
};

class CPaneHandler final : public IPreviewHandler, public IInitializeWithStream, public IInitializeWithItem, public IInitializeWithFile
{
public:
    explicit CPaneHandler(int Kind) : m_Refs(1), m_Kind(Kind)
    {
        CRecord Record;

        InterlockedIncrement(&s_Objects);
        if (Record)
            InterlockedIncrement(&Record->Created[Kind]);
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IPreviewHandler))
            *ppv = static_cast<IPreviewHandler *>(this);
        else if (m_Kind == PANE_STREAM && IsEqualIID(riid, IID_IInitializeWithStream))
            *ppv = static_cast<IInitializeWithStream *>(this);
        else if (m_Kind == PANE_ITEM && IsEqualIID(riid, IID_IInitializeWithItem))
            *ppv = static_cast<IInitializeWithItem *>(this);
        else if (m_Kind == PANE_FILE && IsEqualIID(riid, IID_IInitializeWithFile))
            *ppv = static_cast<IInitializeWithFile *>(this);
        if (!*ppv)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);

        if (!Refs)
            delete this;
        return Refs;
    }

    STDMETHODIMP Initialize(IStream *Stream, DWORD Mode) override
    {
        STATSTG Stat = {};
        BOOL Named = SUCCEEDED(Stream->Stat(&Stat, STATFLAG_DEFAULT)) && Stat.pwcsName && Stat.pwcsName[0];

        Note(NULL, Named);
        CoTaskMemFree(Stat.pwcsName);
        return S_OK;
    }
    STDMETHODIMP Initialize(IShellItem *Item, DWORD Mode) override
    {
        PWSTR Path = NULL;

        Item->GetDisplayName(SIGDN_FILESYSPATH, &Path);
        Note(Path, FALSE);
        CoTaskMemFree(Path);
        return S_OK;
    }
    STDMETHODIMP Initialize(LPCWSTR Path, DWORD Mode) override
    {
        Note(Path, FALSE);
        return S_OK;
    }

    STDMETHODIMP SetWindow(HWND Window, const RECT *Rect) override { return S_OK; }
    STDMETHODIMP SetRect(const RECT *Rect) override { return S_OK; }
    STDMETHODIMP DoPreview() override
    {
        HANDLE Shown = OpenEventW(EVENT_MODIFY_STATE, FALSE, PANE_HANDLER_SHOWN);

        if (Shown)
        {
            SetEvent(Shown);
            CloseHandle(Shown);
        }
        return S_OK;
    }
    STDMETHODIMP Unload() override { return S_OK; }
    STDMETHODIMP SetFocus() override { return S_OK; }
    STDMETHODIMP QueryFocus(HWND *Window) override
    {
        *Window = NULL;
        return E_FAIL;
    }
    STDMETHODIMP TranslateAccelerator(MSG *Message) override { return S_FALSE; }

private:
    ~CPaneHandler() { InterlockedDecrement(&s_Objects); }

    void Note(PCWSTR Path, BOOL Named)
    {
        CRecord Record;

        if (!Record)
            return;
        Record->Process = GetCurrentProcessId();
        Record->Thread = GetCurrentThreadId();
        Record->Named = Named;
        StringCchCopyW(Record->Path, _countof(Record->Path), Path ? Path : L"");
        InterlockedIncrement(&Record->Initialized[m_Kind]);
    }

    LONG m_Refs;
    int m_Kind;
};

class CPaneHandlerFactory : public IClassFactory
{
public:
    explicit CPaneHandlerFactory(int Kind) : m_Kind(Kind) {}

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory) ? this : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP CreateInstance(IUnknown *Outer, REFIID riid, void **ppv) override
    {
        CPaneHandler *Handler;
        HRESULT hr;

        *ppv = NULL;
        if (Outer)
            return CLASS_E_NOAGGREGATION;
        Handler = new(std::nothrow) CPaneHandler(m_Kind);
        if (!Handler)
            return E_OUTOFMEMORY;
        hr = Handler->QueryInterface(riid, ppv);
        Handler->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL Lock) override
    {
        InterlockedExchangeAdd(&s_Objects, Lock ? 1 : -1);
        return S_OK;
    }

private:
    int m_Kind;
};

static CPaneHandlerFactory s_Factories[PANE_KINDS] =
{
    CPaneHandlerFactory(PANE_STREAM), CPaneHandlerFactory(PANE_ITEM), CPaneHandlerFactory(PANE_FILE)
};

STDAPI DllGetClassObject(REFCLSID Class, REFIID riid, void **ppv)
{
    WCHAR Text[64];
    CLSID Known;
    int Kind;

    *ppv = NULL;
    for (Kind = 0; Kind < PANE_KINDS; Kind++)
    {
        StringCchPrintfW(Text, _countof(Text), PANE_HANDLER_CLSID, Kind);
        if (SUCCEEDED(CLSIDFromString(Text, &Known)) && IsEqualCLSID(Class, Known))
            return s_Factories[Kind].QueryInterface(riid, ppv);
    }
    return CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow()
{
    return InterlockedCompareExchange(&s_Objects, 0, 0) ? S_FALSE : S_OK;
}
