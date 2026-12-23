/*
 * PROJECT:     LiberNT Network Connections Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The network connection manager and its enumerator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "netman.h"

static
HRESULT
QueryAdapters(
    _Outptr_result_maybenull_ PIP_ADAPTER_ADDRESSES *Adapters)
{
    ULONG Flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG Error = ERROR_BUFFER_OVERFLOW, Size = 16 * 1024;

    *Adapters = NULL;
    while (Error == ERROR_BUFFER_OVERFLOW)
    {
        CoTaskMemFree(*Adapters);
        *Adapters = static_cast<PIP_ADAPTER_ADDRESSES>(CoTaskMemAlloc(Size));
        if (!*Adapters)
            return E_OUTOFMEMORY;
        Error = GetAdaptersAddresses(AF_UNSPEC, Flags, NULL, *Adapters, &Size);
    }
    if (Error == ERROR_SUCCESS)
        return S_OK;

    CoTaskMemFree(*Adapters);
    *Adapters = NULL;
    return Error == ERROR_NO_DATA ? S_OK : HRESULT_FROM_WIN32(Error);
}

CEnumNetConnection::CEnumNetConnection() :
    m_Connections(NULL),
    m_Count(0),
    m_Position(0)
{
}

CEnumNetConnection::~CEnumNetConnection()
{
    ULONG i;

    for (i = 0; i < m_Count; i++)
        m_Connections[i]->Release();
    CoTaskMemFree(m_Connections);
}

HRESULT
CEnumNetConnection::Allocate(
    _In_ ULONG Count)
{
    if (!Count)
        return S_OK;
    m_Connections = static_cast<INetConnection **>(CoTaskMemAlloc(Count * sizeof(*m_Connections)));
    return m_Connections ? S_OK : E_OUTOFMEMORY;
}

HRESULT
CEnumNetConnection::Initialize()
{
    PIP_ADAPTER_ADDRESSES Adapters, Adapter;
    CComObject<CNetConnection> *Connection;
    MIB_IFROW IfEntry;
    ULONG Count = 0;
    HRESULT hr;

    hr = QueryAdapters(&Adapters);
    if (FAILED(hr))
        return hr;

    for (Adapter = Adapters; Adapter; Adapter = Adapter->Next)
        Count++;
    hr = Allocate(Count);

    for (Adapter = Adapters; Adapter && SUCCEEDED(hr); Adapter = Adapter->Next)
    {
        if (Adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK || Adapter->IfType == IF_TYPE_TUNNEL)
            continue;
        ZeroMemory(&IfEntry, sizeof(IfEntry));
        IfEntry.dwIndex = Adapter->IfIndex;
        if (GetIfEntry(&IfEntry) != NO_ERROR)
            continue;

        hr = CComObject<CNetConnection>::CreateInstance(&Connection);
        if (FAILED(hr))
            break;
        Connection->AddRef();
        hr = Connection->Initialize(Adapter, &IfEntry);
        if (SUCCEEDED(hr))
            m_Connections[m_Count++] = Connection;
        else
            Connection->Release();
    }

    CoTaskMemFree(Adapters);
    return hr;
}

STDMETHODIMP
CEnumNetConnection::Next(
    ULONG Count,
    INetConnection **Connections,
    ULONG *Fetched)
{
    ULONG i;

    if ((!Connections && Count) || (!Fetched && Count != 1))
        return E_POINTER;

    Lock();
    for (i = 0; i < Count && m_Position < m_Count; i++)
    {
        Connections[i] = m_Connections[m_Position++];
        Connections[i]->AddRef();
    }
    Unlock();

    if (Fetched)
        *Fetched = i;
    return i == Count ? S_OK : S_FALSE;
}

STDMETHODIMP
CEnumNetConnection::Skip(
    ULONG Count)
{
    HRESULT hr = S_OK;

    Lock();
    if (Count > m_Count - m_Position)
    {
        Count = m_Count - m_Position;
        hr = S_FALSE;
    }
    m_Position += Count;
    Unlock();
    return hr;
}

STDMETHODIMP
CEnumNetConnection::Reset()
{
    Lock();
    m_Position = 0;
    Unlock();
    return S_OK;
}

STDMETHODIMP
CEnumNetConnection::Clone(
    IEnumNetConnection **Enum)
{
    CComObject<CEnumNetConnection> *Copy;
    HRESULT hr;

    if (!Enum)
        return E_POINTER;
    *Enum = NULL;

    hr = CComObject<CEnumNetConnection>::CreateInstance(&Copy);
    if (FAILED(hr))
        return hr;
    Copy->AddRef();
    hr = Copy->Allocate(m_Count);
    if (SUCCEEDED(hr))
    {
        for (; Copy->m_Count < m_Count; Copy->m_Count++)
        {
            Copy->m_Connections[Copy->m_Count] = m_Connections[Copy->m_Count];
            Copy->m_Connections[Copy->m_Count]->AddRef();
        }
        Lock();
        Copy->m_Position = m_Position;
        Unlock();
        hr = Copy->QueryInterface(IID_IEnumNetConnection, reinterpret_cast<void **>(Enum));
    }
    Copy->Release();
    return hr;
}

STDMETHODIMP
CNetConnectionManager::EnumConnections(
    NETCONMGR_ENUM_FLAGS Flags,
    IEnumNetConnection **Enum)
{
    CComObject<CEnumNetConnection> *Connections;
    HRESULT hr;

    if (!Enum)
        return E_POINTER;
    *Enum = NULL;

    hr = CComObject<CEnumNetConnection>::CreateInstance(&Connections);
    if (FAILED(hr))
        return hr;
    Connections->AddRef();
    hr = Connections->Initialize();
    if (SUCCEEDED(hr))
        hr = Connections->QueryInterface(IID_IEnumNetConnection, reinterpret_cast<void **>(Enum));
    Connections->Release();
    return hr;
}
