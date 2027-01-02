/*
 * PROJECT:     LiberNT Network Connections Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Common declarations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H

#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winsvc.h>
#include <atlbase.h>
#include <atlcom.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devguid.h>
#include <netcon.h>
#include <netcfgx.h>
#include <strsafe.h>
#include <shlguid_undoc.h>

#define NDEBUG
#include <debug.h>

#define NCCF_NOTIFY_DISCONNECTED 0x100000

class CNetConnection :
    public CComObjectRootEx<CComMultiThreadModel>,
    public INetConnection
{
public:
    CNetConnection();
    ~CNetConnection();
    HRESULT Initialize(_In_ HDEVINFO Devices, _In_ PSP_DEVINFO_DATA Device);

    STDMETHOD(Connect)() override;
    STDMETHOD(Disconnect)() override;
    STDMETHOD(Delete)() override;
    STDMETHOD(Duplicate)(LPCWSTR Name, INetConnection **Connection) override;
    STDMETHOD(GetProperties)(NETCON_PROPERTIES **Properties) override;
    STDMETHOD(GetUiObjectClassId)(CLSID *Class) override;
    STDMETHOD(Rename)(LPCWSTR Name) override;

    DECLARE_NOT_AGGREGATABLE(CNetConnection)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CNetConnection)
        COM_INTERFACE_ENTRY_IID(IID_INetConnection, INetConnection)
    END_COM_MAP()

private:
    NETCON_STATUS QueryStatus() const;

    NETCON_PROPERTIES m_Properties;
    WCHAR m_InstanceId[MAX_DEVICE_ID_LEN];
};

class CEnumNetConnection :
    public CComObjectRootEx<CComMultiThreadModel>,
    public IEnumNetConnection
{
public:
    CEnumNetConnection();
    ~CEnumNetConnection();
    HRESULT Initialize();

    STDMETHOD(Next)(ULONG Count, INetConnection **Connections, ULONG *Fetched) override;
    STDMETHOD(Skip)(ULONG Count) override;
    STDMETHOD(Reset)() override;
    STDMETHOD(Clone)(IEnumNetConnection **Enum) override;

    DECLARE_NOT_AGGREGATABLE(CEnumNetConnection)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CEnumNetConnection)
        COM_INTERFACE_ENTRY_IID(IID_IEnumNetConnection, IEnumNetConnection)
    END_COM_MAP()

private:
    HRESULT Allocate(_In_ ULONG Count);

    INetConnection **m_Connections;
    ULONG m_Count;
    ULONG m_Position;
};

class CNetConnectionManager :
    public CComCoClass<CNetConnectionManager, &CLSID_ConnectionManager>,
    public CComObjectRootEx<CComMultiThreadModel>,
    public INetConnectionManager
{
public:
    STDMETHOD(EnumConnections)(NETCONMGR_ENUM_FLAGS Flags, IEnumNetConnection **Enum) override;

    DECLARE_CLASSFACTORY_SINGLETON(CNetConnectionManager)
    DECLARE_NO_REGISTRY()
    DECLARE_NOT_AGGREGATABLE(CNetConnectionManager)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CNetConnectionManager)
        COM_INTERFACE_ENTRY_IID(IID_INetConnectionManager, INetConnectionManager)
    END_COM_MAP()
};
