/*
 * PROJECT:     LiberNT Network Connections Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The network connection manager and its enumerator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "netman.h"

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
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    CComObject<CNetConnection> *Connection;
    HDEVINFO Devices;
    ULONG Count = 0, i;
    HRESULT hr;

    Devices = SetupDiGetClassDevsW(&GUID_DEVCLASS_NET, NULL, NULL, DIGCF_PRESENT);
    if (Devices == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());

    while (SetupDiEnumDeviceInfo(Devices, Count, &Device))
        Count++;
    hr = Allocate(Count);

    for (i = 0; i < Count && SUCCEEDED(hr) && SetupDiEnumDeviceInfo(Devices, i, &Device); i++)
    {
        hr = CComObject<CNetConnection>::CreateInstance(&Connection);
        if (FAILED(hr))
            break;
        Connection->AddRef();
        hr = Connection->Initialize(Devices, &Device);
        if (hr == S_OK)
            m_Connections[m_Count++] = Connection;
        else
            Connection->Release();
    }

    SetupDiDestroyDeviceInfoList(Devices);
    return FAILED(hr) ? hr : S_OK;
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
