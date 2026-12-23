/*
 * PROJECT:     LiberNT Network Connections Service
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     A network connection
 * COPYRIGHT:   Copyright 2008 Johannes Anderwald (johannes.anderwald@reactos.org)
 *              Copyright 2026 LiberNT
 */

#include "netman.h"

#define NETWORK_KEY L"SYSTEM\\CurrentControlSet\\Control\\Network\\{4D36E972-E325-11CE-BFC1-08002BE10318}"

static const CLSID CLSID_LanConnection =
    { 0xBA126ADB, 0x2166, 0x11D1, { 0xB1, 0xD0, 0x00, 0x80, 0x5F, 0xC1, 0x27, 0x0E } };

static
HRESULT
QueryCallerToken(
    _In_ HANDLE Token)
{
    BYTE Admins[SECURITY_MAX_SID_SIZE];
    SECURITY_IMPERSONATION_LEVEL Level;
    DWORD Size = sizeof(Admins);
    BOOL Member;

    if (!CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Admins, &Size) ||
        !GetTokenInformation(Token, TokenImpersonationLevel, &Level, sizeof(Level), &Size) ||
        !CheckTokenMembership(Token, Admins, &Member))
    {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    if (Level < SecurityImpersonation || !Member)
        return HRESULT_FROM_WIN32(ERROR_ELEVATION_REQUIRED);
    return S_OK;
}

static
HRESULT
CheckCaller()
{
    HANDLE Token;
    HRESULT hr, Revert;

    hr = CoImpersonateClient();
    if (FAILED(hr))
        return hr;

    if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token))
    {
        hr = QueryCallerToken(Token);
        CloseHandle(Token);
    }
    else
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
    }

    Revert = CoRevertToSelf();
    return FAILED(Revert) ? Revert : hr;
}

static
PWSTR
DuplicateString(
    _In_ PCWSTR String)
{
    SIZE_T Size = (wcslen(String) + 1) * sizeof(WCHAR);
    PWSTR Copy;

    Copy = static_cast<PWSTR>(CoTaskMemAlloc(Size));
    if (Copy)
        CopyMemory(Copy, String, Size);
    return Copy;
}

static
LONG
OpenConnectionKey(
    _In_ REFGUID Id,
    _In_ REGSAM Access,
    _Out_ HKEY *Key)
{
    WCHAR Path[_countof(NETWORK_KEY) + 64], Guid[40];
    HRESULT hr;

    StringFromGUID2(Id, Guid, _countof(Guid));
    hr = StringCchPrintfW(Path, _countof(Path), NETWORK_KEY L"\\%s\\Connection", Guid);
    if (FAILED(hr))
        return HRESULT_CODE(hr);
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, Access, Key);
}

static
VOID
ReadFlag(
    _In_ HKEY Key,
    _In_ PCWSTR Value,
    _In_ DWORD Flag,
    _Inout_ DWORD *Character)
{
    DWORD Data, Size = sizeof(Data);

    if (RegGetValueW(Key, NULL, Value, RRF_RT_REG_DWORD, NULL, &Data, &Size) != ERROR_SUCCESS)
        return;
    if (Data)
        *Character |= Flag;
    else
        *Character &= ~Flag;
}

static BOOL
FindNetworkAdapter(HDEVINFO hInfo, SP_DEVINFO_DATA *pDevInfo, LPCWSTR pGuid)
{
    DWORD dwIndex, dwSize, dwType;
    HKEY hSubKey;
    WCHAR szDriver[MAX_PATH], szNetCfg[64], szDetail[MAX_PATH];

    for (dwIndex = 0; ; dwIndex++)
    {
        ZeroMemory(pDevInfo, sizeof(SP_DEVINFO_DATA));
        pDevInfo->cbSize = sizeof(SP_DEVINFO_DATA);

        if (!SetupDiEnumDeviceInfo(hInfo, dwIndex, pDevInfo))
            break;
        if (!SetupDiGetDeviceRegistryPropertyW(hInfo, pDevInfo, SPDRP_DRIVER, NULL,
                                               (LPBYTE)szDriver, sizeof(szDriver), &dwSize))
            continue;
        if (FAILED(StringCchPrintfW(szDetail, _countof(szDetail),
                                   L"SYSTEM\\CurrentControlSet\\Control\\Class\\%s", szDriver)))
            continue;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, szDetail, 0, KEY_READ, &hSubKey) != ERROR_SUCCESS)
            continue;

        dwSize = sizeof(szNetCfg);
        if (RegQueryValueExW(hSubKey, L"NetCfgInstanceId", NULL, &dwType,
                            (LPBYTE)szNetCfg, &dwSize) != ERROR_SUCCESS || dwType != REG_SZ)
        {
            RegCloseKey(hSubKey);
            continue;
        }
        RegCloseKey(hSubKey);
        if (!_wcsicmp(pGuid, szNetCfg))
            return TRUE;
    }

    return FALSE;
}

static HRESULT
SetNetworkAdapterState(const GUID *pGuid, DWORD StateChange, DWORD ConfigFlags)
{
    HKEY hKey;
    WCHAR szGuid[40], szPath[MAX_PATH * 2];
    DWORD dwSize, dwType;
    LPWSTR pPnp;
    HDEVINFO hInfo;
    SP_DEVINFO_DATA DevInfo;
    SP_PROPCHANGE_PARAMS PropChangeParams;
    LSTATUS error;
    HRESULT hr = S_OK;

    if (!StringFromGUID2(*pGuid, szGuid, _countof(szGuid)))
        return E_INVALIDARG;

    hInfo = SetupDiGetClassDevsW(&GUID_DEVCLASS_NET, NULL, NULL, DIGCF_PRESENT);
    if (hInfo == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());
    if (!FindNetworkAdapter(hInfo, &DevInfo, szGuid))
        hr = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    else
    {
        ZeroMemory(&PropChangeParams, sizeof(PropChangeParams));
        PropChangeParams.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
        PropChangeParams.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
        PropChangeParams.StateChange = StateChange;
        PropChangeParams.Scope = DICS_FLAG_CONFIGSPECIFIC;

        if (!SetupDiSetClassInstallParamsW(hInfo, &DevInfo, &PropChangeParams.ClassInstallHeader,
                                          sizeof(PropChangeParams)) ||
            !SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, hInfo, &DevInfo))
            hr = HRESULT_FROM_WIN32(GetLastError());
    }
    SetupDiDestroyDeviceInfoList(hInfo);
    if (FAILED(hr))
        return hr;

    hr = StringCchPrintfW(szPath, _countof(szPath),
                         NETWORK_KEY L"\\%s\\Connection", szGuid);
    if (FAILED(hr))
        return hr;

    error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, szPath, 0, KEY_QUERY_VALUE, &hKey);
    if (error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(error);

    dwSize = 0;
    error = RegQueryValueExW(hKey, L"PnpInstanceID", NULL, &dwType, NULL, &dwSize);
    if (error != ERROR_SUCCESS || dwType != REG_SZ)
    {
        RegCloseKey(hKey);
        return HRESULT_FROM_WIN32(error != ERROR_SUCCESS ? error : ERROR_INVALID_DATA);
    }

    pPnp = static_cast<PWSTR>(CoTaskMemAlloc(dwSize));
    if (!pPnp)
    {
        RegCloseKey(hKey);
        return E_OUTOFMEMORY;
    }

    error = RegQueryValueExW(hKey, L"PnpInstanceID", NULL, &dwType, (LPBYTE)pPnp, &dwSize);
    RegCloseKey(hKey);
    if (error == ERROR_SUCCESS)
        hr = StringCchPrintfW(szPath, _countof(szPath),
                             L"System\\CurrentControlSet\\Hardware Profiles\\Current\\"
                             L"System\\CurrentControlSet\\Enum\\%s", pPnp);
    CoTaskMemFree(pPnp);
    if (error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(error);
    if (FAILED(hr))
        return hr;

    error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, szPath, 0, NULL, 0, KEY_SET_VALUE,
                            NULL, &hKey, NULL);
    if (error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(error);
    error = RegSetValueExW(hKey, L"CSConfigFlags", 0, REG_DWORD,
                           (const BYTE *)&ConfigFlags, sizeof(ConfigFlags));
    RegCloseKey(hKey);

    return HRESULT_FROM_WIN32(error);
}

static
PWSTR
QueryDeviceName(
    _In_ HDEVINFO Devices,
    _In_ PSP_DEVINFO_DATA Device)
{
    WCHAR Name[LINE_LEN];
    PBYTE Buffer = reinterpret_cast<PBYTE>(Name);

    if ((SetupDiGetDeviceRegistryPropertyW(Devices, Device, SPDRP_FRIENDLYNAME, NULL, Buffer, sizeof(Name), NULL) &&
         Name[0]) ||
        (SetupDiGetDeviceRegistryPropertyW(Devices, Device, SPDRP_DEVICEDESC, NULL, Buffer, sizeof(Name), NULL) &&
         Name[0]))
    {
        return DuplicateString(Name);
    }
    return DuplicateString(L"Network adapter");
}

CNetConnection::CNetConnection()
{
    m_InstanceId[0] = UNICODE_NULL;
    ZeroMemory(&m_Properties, sizeof(m_Properties));
}

CNetConnection::~CNetConnection()
{
    CoTaskMemFree(m_Properties.pszwName);
    CoTaskMemFree(m_Properties.pszwDeviceName);
}

HRESULT
CNetConnection::Initialize(
    _In_ HDEVINFO Devices,
    _In_ PSP_DEVINFO_DATA Device)
{
    DWORD Characteristics = 0, Type = IF_TYPE_ETHERNET_CSMACD, Size;
    WCHAR Name[256];
    LONG Error;
    HKEY Key;

    if (!SetupDiGetDeviceInstanceIdW(Devices, Device, m_InstanceId, _countof(m_InstanceId), NULL))
        return HRESULT_FROM_WIN32(GetLastError());

    Key = SetupDiOpenDevRegKey(Devices, Device, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
    if (Key == INVALID_HANDLE_VALUE)
        return S_FALSE;
    Size = sizeof(Name);
    Error = RegGetValueW(Key, NULL, L"NetCfgInstanceId", RRF_RT_REG_SZ, NULL, Name, &Size);
    Size = sizeof(Characteristics);
    RegGetValueW(Key, NULL, L"Characteristics", RRF_RT_REG_DWORD, NULL, &Characteristics, &Size);
    Size = sizeof(Type);
    RegGetValueW(Key, NULL, L"*IfType", RRF_RT_REG_DWORD, NULL, &Type, &Size);
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS || (Characteristics & NCF_HIDDEN) ||
        FAILED(CLSIDFromString(Name, &m_Properties.guidId)))
    {
        return S_FALSE;
    }

    m_Properties.MediaType = Type == IF_TYPE_IEEE80211 ? NCM_SHAREDACCESSHOST_RAS : NCM_LAN;
    m_Properties.dwCharacter = NCCF_ALL_USERS | NCCF_ALLOW_RENAME | NCCF_HOMENET_CAPABLE | NCCF_SHOW_ICON;
    m_Properties.clsidThisObject = CLSID_LanConnection;
    m_Properties.clsidUiObject = CLSID_LanConnectionUi;

    Name[0] = UNICODE_NULL;
    if (OpenConnectionKey(m_Properties.guidId, KEY_QUERY_VALUE, &Key) == ERROR_SUCCESS)
    {
        Size = sizeof(Name);
        if (RegGetValueW(Key, NULL, L"Name", RRF_RT_REG_SZ, NULL, Name, &Size) != ERROR_SUCCESS)
            Name[0] = UNICODE_NULL;
        RegCloseKey(Key);
    }
    if (Name[0])
        m_Properties.pszwName = DuplicateString(Name);
    else if (Type == IF_TYPE_IEEE80211)
        m_Properties.pszwName = DuplicateString(L"Wireless Network Connection");
    else
        m_Properties.pszwName = DuplicateString(L"Local Area Connection");
    m_Properties.pszwDeviceName = QueryDeviceName(Devices, Device);

    return m_Properties.pszwName && m_Properties.pszwDeviceName ? S_OK : E_OUTOFMEMORY;
}

NETCON_STATUS
CNetConnection::QueryStatus() const
{
    WCHAR InstanceId[MAX_DEVICE_ID_LEN];
    ULONG Status, Problem;
    MIB_IF_ROW2 Row;
    DEVINST Device;

    CopyMemory(InstanceId, m_InstanceId, sizeof(InstanceId));
    if (CM_Locate_DevNodeW(&Device, InstanceId, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS ||
        CM_Get_DevNode_Status(&Status, &Problem, Device, 0) != CR_SUCCESS)
    {
        return NCS_HARDWARE_NOT_PRESENT;
    }
    if ((Status & DN_HAS_PROBLEM) && Problem == CM_PROB_DISABLED)
        return NCS_DISCONNECTED;

    ZeroMemory(&Row, sizeof(Row));
    if (ConvertInterfaceGuidToLuid(&m_Properties.guidId, &Row.InterfaceLuid) == NO_ERROR &&
        GetIfEntry2(&Row) == NO_ERROR && Row.OperStatus == IfOperStatusUp)
    {
        return NCS_CONNECTED;
    }
    return NCS_MEDIA_DISCONNECTED;
}

STDMETHODIMP
CNetConnection::Connect()
{
    HRESULT hr = CheckCaller();

    return FAILED(hr) ? hr : SetNetworkAdapterState(&m_Properties.guidId, DICS_ENABLE, 0);
}

STDMETHODIMP
CNetConnection::Disconnect()
{
    HRESULT hr = CheckCaller();

    return FAILED(hr) ? hr : SetNetworkAdapterState(&m_Properties.guidId, DICS_DISABLE, 1);
}

STDMETHODIMP
CNetConnection::Delete()
{
    HRESULT hr = CheckCaller();

    return FAILED(hr) ? hr : E_FAIL;
}

STDMETHODIMP
CNetConnection::Duplicate(
    LPCWSTR Name,
    INetConnection **Connection)
{
    if (Connection)
        *Connection = NULL;
    return E_NOTIMPL;
}

STDMETHODIMP
CNetConnection::GetProperties(
    NETCON_PROPERTIES **Properties)
{
    NETCON_PROPERTIES *Copy;
    WCHAR Name[256];
    DWORD Size = sizeof(Name);
    HKEY Key;

    if (!Properties)
        return E_POINTER;
    *Properties = NULL;

    Copy = static_cast<NETCON_PROPERTIES *>(CoTaskMemAlloc(sizeof(*Copy)));
    if (!Copy)
        return E_OUTOFMEMORY;

    Lock();
    *Copy = m_Properties;
    Copy->pszwName = DuplicateString(m_Properties.pszwName);
    Unlock();
    Copy->pszwDeviceName = DuplicateString(m_Properties.pszwDeviceName);

    if (OpenConnectionKey(Copy->guidId, KEY_QUERY_VALUE, &Key) == ERROR_SUCCESS)
    {
        ReadFlag(Key, L"ShowIcon", NCCF_SHOW_ICON, &Copy->dwCharacter);
        ReadFlag(Key, L"IpCheckingEnabled", NCCF_NOTIFY_DISCONNECTED, &Copy->dwCharacter);
        if (RegGetValueW(Key, NULL, L"Name", RRF_RT_REG_SZ, NULL, Name, &Size) == ERROR_SUCCESS && Name[0])
        {
            CoTaskMemFree(Copy->pszwName);
            Copy->pszwName = DuplicateString(Name);
        }
        RegCloseKey(Key);
    }

    if (!Copy->pszwName || !Copy->pszwDeviceName)
    {
        CoTaskMemFree(Copy->pszwName);
        CoTaskMemFree(Copy->pszwDeviceName);
        CoTaskMemFree(Copy);
        return E_OUTOFMEMORY;
    }

    Copy->Status = QueryStatus();
    *Properties = Copy;
    return S_OK;
}

STDMETHODIMP
CNetConnection::GetUiObjectClassId(
    CLSID *Class)
{
    if (!Class)
        return E_POINTER;
    *Class = m_Properties.clsidUiObject;
    return S_OK;
}

STDMETHODIMP
CNetConnection::Rename(
    LPCWSTR Name)
{
    PWSTR Copy;
    HKEY Key;
    HRESULT hr;
    LONG Error;

    if (!Name)
        return E_POINTER;
    hr = CheckCaller();
    if (FAILED(hr))
        return hr;
    if (!NcIsValidConnectionName(Name))
        return E_INVALIDARG;

    Copy = DuplicateString(Name);
    if (!Copy)
        return E_OUTOFMEMORY;

    Error = OpenConnectionKey(m_Properties.guidId, KEY_SET_VALUE, &Key);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSetValueExW(Key, L"Name", 0, REG_SZ, reinterpret_cast<const BYTE *>(Copy),
                               static_cast<DWORD>((wcslen(Copy) + 1) * sizeof(WCHAR)));
        RegCloseKey(Key);
    }
    if (Error != ERROR_SUCCESS)
    {
        CoTaskMemFree(Copy);
        return HRESULT_FROM_WIN32(Error);
    }

    Lock();
    CoTaskMemFree(m_Properties.pszwName);
    m_Properties.pszwName = Copy;
    Unlock();
    return S_OK;
}
