/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Network and internet pages
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "settings.h"
#include <libernt/nlaprobe.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
extern "C"
{
#include <netioapi.h>
}
#include <wlanapi.h>
#include <wininet.h>
#include <netcfgx.h>
#include <netcfgx_undoc.h>
#include <netcfgn_undoc.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <algorithm>

#define EXPLORER_KEY L"Software\\ReactOS\\Explorer"

class WlanSession
{
public:
    explicit WlanSession(const std::wstring &name) : m_Handle(NULL), m_Interfaces(NULL)
    {
        DWORD version = 0;
        GUID guid;

        if (!name.empty() && FAILED(CLSIDFromString(name.c_str(), &guid)))
            return;
        if (WlanOpenHandle(2, NULL, &version, &m_Handle) != ERROR_SUCCESS)
        {
            m_Handle = NULL;
            return;
        }
        if (WlanEnumInterfaces(m_Handle, NULL, &m_Interfaces) != ERROR_SUCCESS || !m_Interfaces)
        {
            m_Interfaces = NULL;
            return;
        }
        for (DWORD i = 0; i < m_Interfaces->dwNumberOfItems; ++i)
        {
            if (name.empty() || IsEqualGUID(m_Interfaces->InterfaceInfo[i].InterfaceGuid, guid))
            {
                m_Interface = &m_Interfaces->InterfaceInfo[i].InterfaceGuid;
                break;
            }
        }
    }

    ~WlanSession()
    {
        if (m_Interfaces)
            WlanFreeMemory(m_Interfaces);
        if (m_Handle)
            WlanCloseHandle(m_Handle, NULL);
    }

    bool Available() const { return m_Interface != NULL; }
    HANDLE Handle() const { return m_Handle; }
    const GUID *Interface() const { return m_Interface; }

    bool RadioOn()
    {
        PWLAN_RADIO_STATE state = NULL;
        DWORD size = 0;
        bool on = false;

        if (!Available() ||
            WlanQueryInterface(m_Handle, Interface(), wlan_intf_opcode_radio_state, NULL, &size, (PVOID *)&state,
                               NULL) != ERROR_SUCCESS || !state)
            return false;
        for (DWORD i = 0; i < state->dwNumberOfPhys && i < WLAN_MAX_PHY_INDEX; i++)
        {
            if (state->PhyRadioState[i].dot11SoftwareRadioState == dot11_radio_state_on &&
                state->PhyRadioState[i].dot11HardwareRadioState == dot11_radio_state_on)
                on = true;
        }
        WlanFreeMemory(state);
        return on;
    }

    DWORD SetRadio(bool on)
    {
        WLAN_PHY_RADIO_STATE state;

        if (!Available())
            return ERROR_NOT_FOUND;
        ZeroMemory(&state, sizeof(state));
        state.dot11SoftwareRadioState = on ? dot11_radio_state_on : dot11_radio_state_off;
        state.dot11HardwareRadioState = dot11_radio_state_on;
        return WlanSetInterface(m_Handle, Interface(), wlan_intf_opcode_radio_state, sizeof(state), &state, NULL);
    }

private:
    HANDLE m_Handle;
    PWLAN_INTERFACE_INFO_LIST m_Interfaces;
    const GUID *m_Interface = NULL;
};

static bool
AirplaneMode()
{
    return ReadDword(HKEY_CURRENT_USER, EXPLORER_KEY, L"AirplaneMode", 0) != 0;
}

static void
SetAirplaneMode(bool on)
{
    WlanSession wlan(L"");
    bool restore = ReadDword(HKEY_CURRENT_USER, EXPLORER_KEY, L"WifiRestore", 1) != 0;

    if (on)
    {
        WriteDword(HKEY_CURRENT_USER, EXPLORER_KEY, L"WifiRestore", wlan.Available() && wlan.RadioOn());
        if (wlan.Available())
            wlan.SetRadio(false);
    }
    else if (wlan.Available())
    {
        wlan.SetRadio(restore);
    }
    WriteDword(HKEY_CURRENT_USER, EXPLORER_KEY, L"AirplaneMode", on);
}

static std::wstring
SsidText(const DOT11_SSID &ssid)
{
    WCHAR text[DOT11_SSID_MAX_LENGTH + 1];
    int length = MultiByteToWideChar(CP_UTF8, 0, (LPCSTR)ssid.ucSSID, (int)ssid.uSSIDLength, text, DOT11_SSID_MAX_LENGTH);

    text[max(0, length)] = UNICODE_NULL;
    return text;
}

static std::wstring
SocketAddressText(const SOCKET_ADDRESS &address)
{
    WCHAR text[64] = L"";
    const SOCKADDR *sockaddr = address.lpSockaddr;

    if (!sockaddr)
        return std::wstring();
    if (sockaddr->sa_family == AF_INET)
        InetNtopW(AF_INET, &((const SOCKADDR_IN *)sockaddr)->sin_addr, text, _countof(text));
    else if (sockaddr->sa_family == AF_INET6)
        InetNtopW(AF_INET6, &((const SOCKADDR_IN6 *)sockaddr)->sin6_addr, text, _countof(text));
    return text;
}

static std::vector<BYTE>
AdapterTable()
{
    std::vector<BYTE> buffer(size_t(16) * 1024);
    ULONG size = (ULONG)buffer.size();
    ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_INCLUDE_ALL_INTERFACES |
                  GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST;
    ULONG result = GetAdaptersAddresses(AF_UNSPEC, flags, NULL, (PIP_ADAPTER_ADDRESSES)buffer.data(), &size);

    if (result == ERROR_BUFFER_OVERFLOW)
    {
        buffer.resize(size);
        result = GetAdaptersAddresses(AF_UNSPEC, flags, NULL, (PIP_ADAPTER_ADDRESSES)buffer.data(), &size);
    }
    if (result != ERROR_SUCCESS)
        buffer.clear();
    return buffer;
}

static bool
VisibleAdapter(const IP_ADAPTER_ADDRESSES *adapter)
{
    return adapter->AdapterName && *adapter->AdapterName && adapter->IfType != IF_TYPE_SOFTWARE_LOOPBACK &&
           adapter->IfType != IF_TYPE_TUNNEL;
}

static LPCWSTR
AdapterIcon(const IP_ADAPTER_ADDRESSES *adapter, bool rndis)
{
    if (adapter->IfType == IF_TYPE_IEEE80211)
        return L"wifi_1_20_regular";
    if (rndis)
        return L"phone_laptop_20_regular";
    return adapter->OperStatus == IfOperStatusUp ? L"plug_connected_20_regular" : L"plug_disconnected_20_regular";
}

static std::wstring
LinkSpeed(ULONG64 bits)
{
    if (!bits || bits == (ULONG64)-1)
        return std::wstring();
    if (bits >= 1000000000ULL)
        return Printf(L"%I64u Gbps", bits / 1000000000ULL);
    if (bits >= 1000000ULL)
        return Printf(L"%I64u Mbps", bits / 1000000ULL);
    return Printf(L"%I64u Kbps", bits / 1000ULL);
}

static std::wstring
AdapterName(const IP_ADAPTER_ADDRESSES *adapter)
{
    return std::wstring(adapter->AdapterName, adapter->AdapterName + strlen(adapter->AdapterName));
}

static AdapterAddresses
ReadAddresses(const IP_ADAPTER_ADDRESSES *adapter)
{
    AdapterAddresses result;

    result.SetMac(adapter->PhysicalAddress, adapter->PhysicalAddressLength);
    for (auto address = adapter->FirstUnicastAddress; address; address = address->Next)
    {
        const SOCKET_ADDRESS &value = address->Address;
        if (value.lpSockaddr)
            result.AddIp(value.lpSockaddr->sa_family == AF_INET6, SocketAddressText(value));
    }
    return result;
}

#define NETWORK_CONNECTIONS_KEY L"SYSTEM\\CurrentControlSet\\Control\\Network\\{4D36E972-E325-11CE-BFC1-08002BE10318}"

struct NetworkConnection
{
    std::wstring Guid;
    std::wstring Name;
    std::wstring Instance;
    std::wstring Description;
    bool Disabled = false;
};

static std::vector<NetworkConnection>
NetworkConnections()
{
    std::vector<NetworkConnection> list;
    WCHAR guid[64];
    HKEY key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, NETWORK_CONNECTIONS_KEY, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return list;
    for (DWORD i = 0;; i++)
    {
        DWORD length = _countof(guid);
        if (RegEnumKeyExW(key, i, guid, &length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (guid[0] != L'{')
            continue;

        std::wstring path = std::wstring(NETWORK_CONNECTIONS_KEY L"\\") + guid + L"\\Connection";
        NetworkConnection connection;
        DEVINST device;
        ULONG status = 0, problem = 0, size;
        WCHAR text[256];

        connection.Guid = guid;
        connection.Name = ReadString(HKEY_LOCAL_MACHINE, path.c_str(), L"Name");
        connection.Instance = ReadString(HKEY_LOCAL_MACHINE, path.c_str(), L"PnpInstanceID");
        if (connection.Instance.empty() ||
            CM_Locate_DevNodeW(&device, (DEVINSTID_W)connection.Instance.c_str(), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
            continue;
        connection.Disabled = CM_Get_DevNode_Status(&status, &problem, device, 0) == CR_SUCCESS &&
                              problem == CM_PROB_DISABLED;
        size = sizeof(text);
        if (CM_Get_DevNode_Registry_PropertyW(device, CM_DRP_FRIENDLYNAME, NULL, text, &size, 0) != CR_SUCCESS)
        {
            size = sizeof(text);
            if (CM_Get_DevNode_Registry_PropertyW(device, CM_DRP_DEVICEDESC, NULL, text, &size, 0) != CR_SUCCESS)
                text[0] = UNICODE_NULL;
        }
        connection.Description = text;
        if (connection.Name.empty())
            connection.Name = connection.Description;
        list.push_back(connection);
    }
    RegCloseKey(key);
    std::sort(list.begin(), list.end(),
              [](const NetworkConnection &a, const NetworkConnection &b) { return lstrcmpiW(a.Name.c_str(), b.Name.c_str()) < 0; });
    return list;
}

static DWORD
SetDeviceEnabled(const std::wstring &instance, bool enable)
{
    HDEVINFO set = SetupDiCreateDeviceInfoList(NULL, NULL);
    SP_DEVINFO_DATA data = { sizeof(data) };
    SP_PROPCHANGE_PARAMS params = {};
    DWORD error = ERROR_SUCCESS;

    if (set == INVALID_HANDLE_VALUE)
        return GetLastError();
    params.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
    params.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
    params.StateChange = enable ? DICS_ENABLE : DICS_DISABLE;
    params.Scope = DICS_FLAG_GLOBAL;
    if (!SetupDiOpenDeviceInfoW(set, instance.c_str(), NULL, 0, &data) ||
        !SetupDiSetClassInstallParamsW(set, &data, &params.ClassInstallHeader, sizeof(params)) ||
        !SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, set, &data))
        error = GetLastError();
    SetupDiDestroyDeviceInfoList(set);
    return error;
}

struct Adapter
{
    const IP_ADAPTER_ADDRESSES *Info = NULL;
    NetworkConnection Device;
    std::wstring Title, Description, Label, State;
    AdapterAddresses Addresses;
    LPCWSTR Icon = NULL;
    NetworkStatus Status = NetworkStatus::Disconnected;
    bool Wireless = false;
};

static NetworkStatus
Connectivity(const IP_ADAPTER_ADDRESSES *adapter)
{
    if (adapter->OperStatus != IfOperStatusUp)
        return NetworkStatus::Disconnected;
    WCHAR guid[40];
    GUID id;
    if (ConvertInterfaceLuidToGuid(&adapter->Luid, &id) == NO_ERROR && StringFromGUID2(id, guid, _countof(guid)))
    {
        std::wstring key = std::wstring(NLA_CONNECTIVITY_KEY L"\\") + guid;
        DWORD v4 = ReadDword(HKEY_LOCAL_MACHINE, key.c_str(), NLA_CONNECTIVITY_IPV4, NlaProbeNotRun);
        DWORD v6 = ReadDword(HKEY_LOCAL_MACHINE, key.c_str(), NLA_CONNECTIVITY_IPV6, NlaProbeNotRun);
        if (v4 == NlaProbeInternet || v6 == NlaProbeInternet)
            return NetworkStatus::Online;
        if (v4 == NlaProbeNoInternet || v6 == NlaProbeNoInternet ||
            v4 == NlaProbeCaptivePortal || v6 == NlaProbeCaptivePortal)
            return NetworkStatus::Offline;
    }
    return adapter->FirstUnicastAddress && !adapter->FirstGatewayAddress ? NetworkStatus::Local : NetworkStatus::Connected;
}

static std::wstring
CurrentSsid(const std::wstring &name)
{
    WlanSession wlan(name);
    PVOID data = NULL;
    DWORD size = 0;
    std::wstring ssid;

    if (wlan.Available() && WlanQueryInterface(wlan.Handle(), wlan.Interface(), wlan_intf_opcode_current_connection, NULL,
                                               &size, &data, NULL) == ERROR_SUCCESS && data)
    {
        const auto *connection = static_cast<const WLAN_CONNECTION_ATTRIBUTES *>(data);
        if (size >= sizeof(*connection) && connection->isState == wlan_interface_state_connected)
            ssid = SsidText(connection->wlanAssociationAttributes.dot11Ssid);
        WlanFreeMemory(data);
    }
    return ssid;
}

static void
DescribeAdapter(Adapter &item, unsigned &usb)
{
    const IP_ADAPTER_ADDRESSES *adapter = item.Info;
    item.Description = adapter && adapter->Description ? adapter->Description : item.Device.Description;
    item.Title = adapter && adapter->FriendlyName ? adapter->FriendlyName : item.Device.Name;
    if (item.Title.empty())
        item.Title = item.Description.empty() ? item.Device.Guid : item.Description;
    bool rndis = StrStrIW(item.Description.c_str(), L"RNDIS") || StrStrIW(item.Description.c_str(), L"Remote NDIS");
    item.Wireless = adapter && adapter->IfType == IF_TYPE_IEEE80211;
    item.Icon = adapter ? AdapterIcon(adapter, rndis) : rndis ? L"phone_laptop_20_regular" : L"plug_disconnected_20_regular";
    if (rndis)
    {
        ++usb;
        item.Label = L"RNDIS";
        if (item.Title == item.Description || !StrCmpNIW(item.Title.c_str(), L"Ethernet", 8))
        {
            item.Title = Str(IDS_NET_USB);
            if (usb > 1)
                item.Title += Printf(L" %u", usb);
        }
    }
    if (!adapter || item.Device.Disabled)
    {
        item.State = Str(IDS_ADAPTER_DISABLED);
        return;
    }
    item.Addresses = ReadAddresses(adapter);
    item.Status = Connectivity(adapter);
    if (item.Wireless && adapter->OperStatus == IfOperStatusUp)
        item.Label = CurrentSsid(item.Device.Guid);
    if (item.Label.empty() && item.Description != item.Title)
        item.Label = item.Description;
    switch (item.Status)
    {
        case NetworkStatus::Online: item.State = Str(IDS_NET_ONLINE); break;
        case NetworkStatus::Offline: item.State = Str(IDS_NET_OFFLINE); break;
        case NetworkStatus::Local: item.State = Str(IDS_NET_LOCAL); break;
        case NetworkStatus::Connected: item.State = Str(IDS_NET_CONNECTED); break;
        default:
            item.State = Str(adapter->IfType == IF_TYPE_ETHERNET_CSMACD && !rndis && adapter->OperStatus == IfOperStatusDown
                             ? IDS_NET_UNPLUGGED : IDS_NET_DISCONNECTED);
            break;
    }
}

static std::vector<Adapter>
ReadAdapters(const std::vector<BYTE> &table)
{
    std::vector<Adapter> items;
    std::vector<NetworkConnection> devices = NetworkConnections();
    unsigned usb = 0;

    for (auto entry = table.empty() ? NULL : (const IP_ADAPTER_ADDRESSES *)table.data(); entry; entry = entry->Next)
    {
        if (!VisibleAdapter(entry))
            continue;
        Adapter item;
        item.Info = entry;
        item.Device.Guid = AdapterName(entry);
        for (auto &device : devices)
        {
            if (!lstrcmpiW(device.Guid.c_str(), item.Device.Guid.c_str()))
            {
                item.Device = device;
                device.Guid.clear();
                break;
            }
        }
        DescribeAdapter(item, usb);
        items.push_back(item);
    }
    for (const auto &device : devices)
    {
        if (!device.Disabled || device.Guid.empty())
            continue;
        Adapter item;
        item.Device = device;
        DescribeAdapter(item, usb);
        items.push_back(item);
    }
    return items;
}

static void
AdapterList(PageBuilder &page, bool wirelessOnly, PageId target = PageId::Adapter)
{
    page.Group(Str(IDS_NETWORK_ADAPTERS)).Network = NetworkSection::Columns;
    if (page.Indexing)
        return;
    const UINT columns[] = {IDS_NET_ADAPTER, IDS_NET_IPS, IDS_NET_GATEWAY, IDS_NET_DNS, IDS_NET_INTERNET};
    static_assert(_countof(columns) == (size_t)AdapterColumn::Count);
    for (UINT label : columns)
        page.Add(RowKind::Navigate, Str(label), L"", L"arrow_sort_16_regular");
    auto &group = page.Group();
    group.Network = NetworkSection::Adapters;
    std::vector<BYTE> table = AdapterTable();
    for (const Adapter &item : ReadAdapters(table))
    {
        if (wirelessOnly && !item.Wireless)
            continue;
        SettingRow &row = page.Navigate(item.Title, item.Label, item.Icon, target, item.Device.Guid);
        row.Value = item.State;
        row.Status = item.Status;
        if (item.Info && item.Status != NetworkStatus::Disconnected)
        {
            row.Addresses = item.Addresses;
            for (auto address = item.Info->FirstGatewayAddress; address; address = address->Next)
                row.Addresses.AddGateway(SocketAddressText(address->Address));
            for (auto address = item.Info->FirstDnsServerAddress; address; address = address->Next)
                row.Addresses.AddDns(SocketAddressText(address->Address));
        }
    }
    if (group.Rows.empty())
        page.Text(Str(wirelessOnly ? IDS_WIFI_NONE : IDS_NO_ADAPTERS));
}

static bool QueryProxy(DWORD *flags, std::wstring &server, std::wstring &bypass, std::wstring &script);

void
BuildNetwork(PageBuilder &page)
{
    AdapterList(page, false);
    page.Group(Str(IDS_NETWORK_SERVICES)).Network = NetworkSection::Services;
    auto &proxy = page.Navigate(Str(IDS_PAGE_PROXY), Str(IDS_PROXY_DESC), L"globe_clock_20_regular", PageId::Proxy);
    DWORD flags;
    std::wstring server, bypass, script;
    if (!page.Indexing && QueryProxy(&flags, server, bypass, script))
        proxy.Value = Str(flags & PROXY_TYPE_PROXY ? IDS_MANUAL : flags & PROXY_TYPE_AUTO_PROXY_URL ? IDS_NET_SCRIPT :
                          flags & PROXY_TYPE_AUTO_DETECT ? IDS_NET_AUTO : IDS_OFF);
    page.Navigate(Str(IDS_PAGE_VPN), Str(IDS_VPN_DESC), L"globe_shield_20_regular", PageId::Vpn).Value = L"\u2014";
    page.Navigate(Str(IDS_PAGE_SERVERS), Str(IDS_SERVERS_DESC), L"folder_open_20_regular", PageId::Servers);
}

void
BuildVpn(PageBuilder &page)
{
    /* TODO: Wire profile management when the VPN service is available. */
    page.Group(Str(IDS_VPN_PROFILES)).Network = NetworkSection::Profiles;
    page.Text(Str(IDS_VPN_UNAVAILABLE));
}

template<class Task>
class NetworkJob final : public Settings::Job
{
public:
    NetworkJob(Task task, Settings::RowCallback<void> done) : m_Task(task), m_Done(done) {}
    void Work() override { m_Result = m_Task(); }
    void Done() override { m_Done(m_Result); }

private:
    Task m_Task;
    Settings::RowCallback<void> m_Done;
    int m_Result = ERROR_GEN_FAILURE;
};

static void
ChangeDevice(SettingsHost *host, const NetworkConnection &connection, bool enable)
{
    auto change = [connection, enable]() { return SetDeviceEnabled(connection.Instance, enable); };
    host->StartJob(new NetworkJob<decltype(change)>(change, [host](int result)
    {
        if (result != ERROR_SUCCESS)
            ShowError(host->Window(), result);
        host->Refresh();
    }));
}

void
BuildNetworkAdvanced(PageBuilder &page)
{
    SettingsHost *host = page.Host;
    std::vector<NetworkConnection> connections;
    bool admin = IsAdmin();

    page.Group();
    page.Toggle(Str(IDS_AIRPLANE), Str(IDS_AIRPLANE_DESC), L"airplane_20_regular", !page.Indexing && AirplaneMode(),
                [](int on) { SetAirplaneMode(on != 0); });
    page.Group(Str(IDS_NETWORK_ADAPTERS));
    if (page.Indexing)
        return;
    connections = NetworkConnections();
    if (connections.empty())
        page.Text(Str(IDS_NO_ADAPTERS));
    for (size_t i = 0; i < connections.size(); i++)
    {
        NetworkConnection connection = connections[i];
        std::wstring detail = connection.Description;
        if (connection.Disabled)
            detail += L" \u00b7 " + Str(IDS_ADAPTER_DISABLED);
        SettingRow &row = page.Button(connection.Name, detail, L"plug_connected_20_regular", std::wstring(),
                                      [host, connection](int action)
                                      {
                                          if (action == 1)
                                          {
                                              host->Open(PageId::Adapter, connection.Guid);
                                              return;
                                          }
                                          ChangeDevice(host, connection, connection.Disabled);
                                      });
        row.Actions.push_back(Str(connection.Disabled ? IDS_ENABLE : IDS_DISABLE));
        if (!connection.Disabled)
            row.Actions.push_back(Str(IDS_PROPERTIES));
        row.Enabled = admin;
    }
}

static void
XmlEscape(const std::wstring &text, std::wstring &out)
{
    out.clear();
    for (size_t i = 0; i < text.length(); i++)
    {
        switch (text[i])
        {
            case L'&': out += L"&amp;"; break;
            case L'<': out += L"&lt;"; break;
            case L'>': out += L"&gt;"; break;
            case L'"': out += L"&quot;"; break;
            case L'\'': out += L"&apos;"; break;
            default: out += text[i]; break;
        }
    }
}

static LPCWSTR
AuthName(DOT11_AUTH_ALGORITHM auth)
{
    switch (auth)
    {
        case DOT11_AUTH_ALGO_RSNA_PSK: return L"WPA2PSK";
        case DOT11_AUTH_ALGO_WPA_PSK: return L"WPAPSK";
        case DOT11_AUTH_ALGO_WPA3_SAE: return L"WPA3SAE";
        case DOT11_AUTH_ALGO_80211_SHARED_KEY: return L"shared";
        default: return L"open";
    }
}

static LPCWSTR
CipherName(DOT11_CIPHER_ALGORITHM cipher, bool secure)
{
    switch (cipher)
    {
        case DOT11_CIPHER_ALGO_CCMP: return L"AES";
        case DOT11_CIPHER_ALGO_TKIP: return L"TKIP";
        case DOT11_CIPHER_ALGO_WEP:
        case DOT11_CIPHER_ALGO_WEP40:
        case DOT11_CIPHER_ALGO_WEP104: return L"WEP";
        default: return secure ? L"AES" : L"none";
    }
}

struct WifiNetwork
{
    std::wstring Ssid;
    std::wstring Profile, Signal, Band;
    ULONG Quality;
    bool Secure = false;
    bool Connected = false;
    DOT11_AUTH_ALGORITHM Auth;
    DOT11_CIPHER_ALGORITHM Cipher;
};

static DWORD
ConnectWifi(HWND owner, const std::wstring &name, const WifiNetwork &network)
{
    WlanSession wlan(name);
    WLAN_CONNECTION_PARAMETERS params;
    std::wstring profile = network.Profile;
    DWORD result;

    if (!wlan.Available())
        return ERROR_NOT_FOUND;
    if (network.Auth == DOT11_AUTH_ALGO_RSNA || network.Auth == DOT11_AUTH_ALGO_WPA)
    {
        if (profile.empty())
            return ERROR_NOT_SUPPORTED;
    }
    if (profile.empty())
    {
        std::wstring ssid, key, xml, passphrase;
        DWORD reason = 0;

        if (network.Secure && !InputBox(owner, network.Ssid, Str(IDS_WIFI_PASSWORD), passphrase, true))
            return ERROR_CANCELLED;
        XmlEscape(network.Ssid, ssid);
        XmlEscape(passphrase, key);
        xml = L"<?xml version=\"1.0\"?><WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\">"
              L"<name>" + ssid + L"</name><SSIDConfig><SSID><name>" + ssid + L"</name></SSID></SSIDConfig>"
              L"<connectionType>ESS</connectionType><connectionMode>auto</connectionMode><MSM><security>"
              L"<authEncryption><authentication>" + std::wstring(network.Secure ? AuthName(network.Auth) : L"open") +
              L"</authentication><encryption>" + CipherName(network.Cipher, network.Secure) +
              L"</encryption><useOneX>false</useOneX></authEncryption>";
        if (network.Secure)
            xml += L"<sharedKey><keyType>passPhrase</keyType><protected>false</protected><keyMaterial>" + key +
                   L"</keyMaterial></sharedKey>";
        xml += L"</security></MSM></WLANProfile>";
        result = WlanSetProfile(wlan.Handle(), wlan.Interface(), 0, xml.c_str(), NULL, TRUE, NULL, &reason);
        SecureZeroMemory(&xml[0], xml.length() * sizeof(WCHAR));
        SecureZeroMemory(&key[0], key.length() * sizeof(WCHAR));
        if (result != ERROR_SUCCESS)
            return result;
        profile = network.Ssid;
    }
    ZeroMemory(&params, sizeof(params));
    params.wlanConnectionMode = wlan_connection_mode_profile;
    params.strProfile = profile.c_str();
    params.dot11BssType = dot11_BSS_type_infrastructure;
    return WlanConnect(wlan.Handle(), wlan.Interface(), &params, NULL);
}

void
BuildWiFi(PageBuilder &page)
{
    if (page.Indexing)
    {
        page.Group();
        page.Toggle(Str(IDS_PAGE_WIFI), std::wstring(), L"wifi_1_20_regular", false, nullptr).Keywords = Str(IDS_WIFI_KEYWORDS);
        page.Navigate(Str(IDS_WIFI_KNOWN), Str(IDS_WIFI_KNOWN_DESC), L"wifi_1_20_regular", PageId::WiFiKnown);
        return;
    }
    AdapterList(page, true);
}

static std::wstring
SecurityLabel(const WifiNetwork &network)
{
    if (!network.Secure)
        return Str(IDS_WIFI_UNSECURED);
    switch (network.Auth)
    {
        case DOT11_AUTH_ALGO_RSNA:
        case DOT11_AUTH_ALGO_RSNA_PSK: return L"WPA2";
        case DOT11_AUTH_ALGO_WPA:
        case DOT11_AUTH_ALGO_WPA_PSK: return L"WPA";
        case DOT11_AUTH_ALGO_WPA3_SAE: return L"WPA3";
        default: return Str(IDS_WIFI_PROTECTED);
    }
}

static LPCWSTR
SignalIcon(ULONG quality)
{
    if (quality >= 75)
        return L"wifi_1_24_regular";
    if (quality >= 50)
        return L"wifi_2_24_regular";
    return quality >= 25 ? L"wifi_3_24_regular" : L"wifi_4_24_regular";
}

static void
SignalInfo(WifiNetwork &network, const DOT11_SSID &ssid, const WLAN_BSS_LIST *list)
{
    const WLAN_BSS_ENTRY *best = NULL;
    network.Signal = Printf(L"%lu%%", network.Quality);
    if (!list || ssid.uSSIDLength > sizeof(ssid.ucSSID))
        return;
    for (DWORD i = 0; i < list->dwNumberOfItems; ++i)
    {
        const auto &entry = list->wlanBssEntries[i];
        if (ssid.uSSIDLength == entry.dot11Ssid.uSSIDLength && !memcmp(ssid.ucSSID, entry.dot11Ssid.ucSSID, ssid.uSSIDLength) &&
            (!best || entry.lRssi > best->lRssi))
            best = &entry;
    }
    if (!best)
        return;
    network.Signal = Printf(L"%ld dBm", best->lRssi);
    ULONG mhz = best->ulChCenterFrequency / 1000;
    if (mhz >= 2400 && mhz < 2500)
        network.Band = L"2.4 GHz";
    else if (mhz >= 5000 && mhz < 5925)
        network.Band = L"5 GHz";
    else if (mhz >= 5925 && mhz <= 7125)
        network.Band = L"6 GHz";
}

static std::vector<WifiNetwork>
AvailableNetworks(WlanSession &wlan)
{
    std::vector<WifiNetwork> results;
    PWLAN_AVAILABLE_NETWORK_LIST list = NULL;
    PWLAN_BSS_LIST signals = NULL;
    if (!wlan.Available() || WlanGetAvailableNetworkList(wlan.Handle(), wlan.Interface(), 0, NULL, &list) != ERROR_SUCCESS || !list)
        return results;
    WlanGetNetworkBssList(wlan.Handle(), wlan.Interface(), NULL, dot11_BSS_type_any, FALSE, NULL, &signals);
    for (DWORD i = 0; i < list->dwNumberOfItems; ++i)
    {
        const WLAN_AVAILABLE_NETWORK &entry = list->Network[i];
        if (entry.dot11BssType != dot11_BSS_type_infrastructure)
            continue;
        WifiNetwork network;
        network.Ssid = SsidText(entry.dot11Ssid);
        network.Profile = (entry.dwFlags & WLAN_AVAILABLE_NETWORK_HAS_PROFILE) ? entry.strProfileName : L"";
        network.Quality = entry.wlanSignalQuality;
        network.Secure = entry.bSecurityEnabled != FALSE;
        network.Connected = (entry.dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED) != 0;
        network.Auth = entry.dot11DefaultAuthAlgorithm;
        network.Cipher = entry.dot11DefaultCipherAlgorithm;
        SignalInfo(network, entry.dot11Ssid, signals);
        auto match = std::find_if(results.begin(), results.end(), [&network](const WifiNetwork &other)
        {
            return other.Ssid == network.Ssid && other.Auth == network.Auth && other.Cipher == network.Cipher;
        });
        if (match == results.end())
            results.push_back(network);
        else if (network.Connected || (!match->Connected && !network.Profile.empty()))
            *match = network;
    }
    if (signals)
        WlanFreeMemory(signals);
    WlanFreeMemory(list);
    std::sort(results.begin(), results.end(), [](const WifiNetwork &a, const WifiNetwork &b)
              { return a.Connected != b.Connected ? a.Connected : a.Quality > b.Quality; });
    return results;
}

static std::wstring
WifiKey(const WifiNetwork &network)
{
    return Printf(L"%u-%u-", (UINT)network.Auth, (UINT)network.Cipher) + network.Ssid;
}

static void
JoinPage(PageBuilder &page, const Adapter &item, const WifiNetwork &network)
{
    auto host = page.Host;
    std::wstring name = item.Device.Guid;
    bool saved = !network.Profile.empty();
    page.Title = network.Ssid;
    page.Group().Network = NetworkSection::Join;
    std::wstring summary = item.Title + L" \u00b7 " + (network.Connected ? item.State : network.Ssid);
    auto &row = page.Button(summary, saved ? Str(IDS_WIFI_SAVED) : SecurityLabel(network), SignalIcon(network.Quality),
                            Str(network.Connected ? IDS_DISCONNECT : IDS_CONNECT),
                            [host, name, network, saved](int action)
                            {
                                if (action == (saved ? 2 : 1))
                                {
                                    host->Back();
                                    return;
                                }
                                WlanSession wlan(name);
                                DWORD result = wlan.Available() ? ERROR_SUCCESS : ERROR_NOT_FOUND;
                                if (!result && network.Connected)
                                    result = WlanDisconnect(wlan.Handle(), wlan.Interface(), NULL);
                                if (!result && action == 1)
                                    result = WlanDeleteProfile(wlan.Handle(), wlan.Interface(), network.Profile.c_str(), NULL);
                                if (!result && !network.Connected && !action)
                                    result = ConnectWifi(host->Window(), name, network);
                                if (!result)
                                {
                                    host->Back();
                                    host->SetTimerRefresh(3000);
                                }
                                else if (result != ERROR_CANCELLED)
                                    ShowError(host->Window(), result);
                            });
    row.Options.clear();
    row.Options.push_back(network.Signal);
    row.Options.push_back(SecurityLabel(network));
    row.Options.push_back(AdapterAddresses::First(network.Band));
    row.Accent = true;
    if (saved)
        row.Actions.push_back(Str(network.Connected ? IDS_WIFI_DROP_PROFILE : IDS_FORGET));
    row.Actions.push_back(Str(IDS_CANCEL));
}

static void
AdapterWiFi(PageBuilder &page, const Adapter &item, WlanSession &wlan, bool on, bool saved)
{
    SettingsHost *host = page.Host;
    std::wstring name = item.Device.Guid;
    page.Group().Network = NetworkSection::Tabs;
    page.Navigate(Str(IDS_WIFI_AVAILABLE), L"", NULL, PageId::Adapter, name).Checked = !saved;
    page.Navigate(Str(IDS_WIFI_SAVED), L"", NULL, PageId::WiFiKnown, name).Checked = saved;
    auto &scan = page.Link(Str(IDS_WIFI_SCAN), L"", L"arrow_sync_20_regular", [host, name](int)
    {
        WlanSession session(name);
        DWORD result = session.Available() ? WlanScan(session.Handle(), session.Interface(), NULL, NULL, NULL) : ERROR_NOT_FOUND;
        if (result != ERROR_SUCCESS)
            ShowError(host->Window(), result);
        else
            host->SetTimerRefresh(4000);
    });
    scan.Enabled = on && wlan.Available();

    auto &group = page.Group();
    group.Network = NetworkSection::Networks;
    if (!wlan.Available() || !on)
    {
        page.Text(Str(wlan.Available() ? IDS_ADAPTER_DISABLED : IDS_WIFI_NONE));
        return;
    }

    auto networks = AvailableNetworks(wlan);
    for (const auto &network : networks)
    {
        if (saved && network.Profile.empty())
            continue;
        std::wstring detail;
        if (network.Connected)
        {
            detail = Str(IDS_NET_CONNECTED);
            if (item.Status != NetworkStatus::Connected)
                detail += L" \u00b7 " + item.State;
        }
        else
        {
            if (!network.Profile.empty())
                detail = Str(IDS_WIFI_SAVED) + L" \u00b7 ";
            detail += SecurityLabel(network);
            if (!network.Band.empty())
                detail += L" \u00b7 " + network.Band;
        }
        auto &row = page.Navigate(network.Ssid.empty() ? Str(IDS_WIFI_HIDDEN) : network.Ssid, detail, SignalIcon(network.Quality),
                                  PageId::WiFiJoin, name + L"\n" + WifiKey(network));
        row.Enabled = !network.Ssid.empty();
        row.Checked = network.Secure;
        row.Accent = network.Connected;
        row.Status = item.Status;
        row.Value = network.Signal;
        row.Action = Str(network.Connected ? IDS_WIFI_MANAGE : IDS_CONNECT);
    }
    if (saved)
    {
        PWLAN_PROFILE_INFO_LIST profiles = NULL;
        if (WlanGetProfileList(wlan.Handle(), wlan.Interface(), NULL, &profiles) == ERROR_SUCCESS && profiles)
        {
            for (DWORD i = 0; i < profiles->dwNumberOfItems; ++i)
            {
                std::wstring profile = profiles->ProfileInfo[i].strProfileName;
                if (std::find_if(networks.begin(), networks.end(), [&profile](const WifiNetwork &n) { return n.Profile == profile; }) !=
                    networks.end())
                    continue;
                auto &row = page.Link(profile, Str(IDS_WIFI_SAVED), L"wifi_off_20_regular", [host, name, profile](int)
                {
                    if (!Confirm(host->Window(), Str(IDS_FORGET), profile, Str(IDS_FORGET)))
                        return;
                    WlanSession session(name);
                    DWORD result = session.Available() ? WlanDeleteProfile(session.Handle(), session.Interface(), profile.c_str(), NULL)
                                                       : ERROR_NOT_FOUND;
                    if (result != ERROR_SUCCESS)
                        ShowError(host->Window(), result);
                    host->Refresh();
                });
                row.Action = Str(IDS_FORGET);
            }
            WlanFreeMemory(profiles);
        }
    }
    if (group.Rows.empty())
        page.Text(Str(saved ? IDS_WIFI_NO_KNOWN : IDS_WIFI_NO_NETWORKS));
}

struct TcpipConfig
{
    bool Dhcp = false;
    std::wstring Address;
    std::wstring Mask;
    std::wstring Parameters;
};

class TcpipSession
{
public:
    TcpipSession() : m_Config(NULL), m_Lock(NULL), m_Component(NULL), m_Properties(NULL), m_Locked(false),
                     m_Initialized(false)
    {
        INetCfgComponentPrivate *component = NULL;

        m_Result = CoCreateInstance(CLSID_CNetCfg, NULL, CLSCTX_INPROC_SERVER, IID_INetCfg, (void **)&m_Config);
        if (m_Result == S_OK)
            m_Result = m_Config->QueryInterface(IID_INetCfgLock, (void **)&m_Lock);
        if (m_Result == S_OK)
            m_Result = m_Lock->AcquireWriteLock(5000, L"Settings", NULL);
        m_Locked = m_Result == S_OK;
        if (m_Locked)
            m_Result = m_Config->Initialize(NULL);
        m_Initialized = m_Locked && m_Result == S_OK;
        if (m_Initialized)
            m_Result = m_Config->FindComponent(L"MS_TCPIP", &m_Component);
        if (m_Result == S_OK)
            m_Result = m_Component->QueryInterface(IID_INetCfgComponentPrivate, (void **)&component);
        if (m_Result == S_OK)
        {
            m_Result = component->Unknown1(IID_ITcpipProperties, (void **)&m_Properties);
            component->Release();
        }
        if (m_Result == S_FALSE)
            m_Result = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    }

    ~TcpipSession()
    {
        if (m_Properties)
            m_Properties->Release();
        if (m_Component)
            m_Component->Release();
        if (m_Initialized)
            m_Config->Uninitialize();
        if (m_Locked)
            m_Lock->ReleaseWriteLock();
        if (m_Lock)
            m_Lock->Release();
        if (m_Config)
            m_Config->Release();
    }

    template <class Change>
    HRESULT Update(GUID adapter, Change change)
    {
        PTCPIP_PROPERTIES current = NULL;
        TCPIP_PROPERTIES next;
        TcpipConfig config;
        HRESULT hr = m_Result;

        if (hr == S_OK)
            hr = m_Properties->Unknown1(&adapter, &current);
        if (hr != S_OK)
            return FAILED(hr) ? hr : E_FAIL;
        config.Dhcp = current->dwDhcp != 0;
        config.Address = current->pszIpAddress ? current->pszIpAddress : L"";
        config.Mask = current->pszSubnetMask ? current->pszSubnetMask : L"";
        config.Parameters = current->pszParameters ? current->pszParameters : L"";
        CoTaskMemFree(current);
        change(config);
        next.dwDhcp = config.Dhcp ? MAXDWORD : 0;
        next.pszIpAddress = (PWSTR)config.Address.c_str();
        next.pszSubnetMask = (PWSTR)config.Mask.c_str();
        next.pszParameters = (PWSTR)config.Parameters.c_str();
        hr = m_Properties->Unknown2(&adapter, &next);
        if (hr == S_OK)
            hr = m_Config->Apply();
        return FAILED(hr) ? hr : S_OK;
    }

private:
    INetCfg *m_Config;
    INetCfgLock *m_Lock;
    INetCfgComponent *m_Component;
    ITcpipProperties *m_Properties;
    bool m_Locked;
    bool m_Initialized;
    HRESULT m_Result;
};

static std::wstring
WithParameter(const std::wstring &parameters, LPCWSTR name, const std::wstring &value)
{
    std::wstring key = std::wstring(name) + L"=", result;
    size_t start = 0, end;
    bool found = false;

    while (start < parameters.size())
    {
        end = parameters.find(L';', start);
        if (end == std::wstring::npos)
            end = parameters.size();
        std::wstring item = parameters.substr(start, end - start);
        if (!item.compare(0, key.size(), key))
        {
            item = key + value;
            found = true;
        }
        if (!item.empty())
            result += item + L";";
        start = end + 1;
    }
    if (!found)
        result += key + value + L";";
    return result;
}

static bool
ValidIpv4(const std::wstring &text, bool optional)
{
    IN_ADDR address;

    if (text.empty())
        return optional;
    return InetPtonW(AF_INET, text.c_str(), &address) == 1;
}

static std::wstring
PrefixMask(UINT8 length)
{
    ULONG mask = length ? (length >= 32 ? 0xFFFFFFFF : ~(0xFFFFFFFFu >> length)) : 0;

    return Printf(L"%u.%u.%u.%u", (mask >> 24) & 0xFF, (mask >> 16) & 0xFF, (mask >> 8) & 0xFF, mask & 0xFF);
}

void
ApplyNetworkAssignment(SettingsHost *host, const std::wstring &name, bool dns, bool manual,
                       const std::vector<std::wstring> &values, Settings::RowCallback<void> done)
{
    GUID adapter;
    if (FAILED(CLSIDFromString(name.c_str(), &adapter)))
    {
        done(HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
        return;
    }
    if (values.size() != (dns ? 2 : 3) ||
        (manual && (!ValidIpv4(values[0], false) || !ValidIpv4(values[1], dns) || (!dns && !ValidIpv4(values[2], true)))))
    {
        done(HRESULT_FROM_WIN32(ERROR_INVALID_PARAMETER));
        return;
    }
    auto edit = [dns, manual, values](TcpipConfig &config)
    {
        if (dns)
        {
            std::wstring list;
            if (manual)
                list = values[1].empty() ? values[0] : values[0] + L"," + values[1];
            config.Parameters = WithParameter(config.Parameters, L"DNS", list);
        }
        else
        {
            config.Dhcp = !manual;
            if (manual)
            {
                config.Address = values[0];
                config.Mask = values[1];
            }
            config.Parameters = WithParameter(config.Parameters, L"DefGw", manual ? values[2] : L"");
            config.Parameters = WithParameter(config.Parameters, L"GwMetric", !manual || values[2].empty() ? L"" : L"0");
        }
    };
    auto change = [adapter, edit]()
    {
        TcpipSession session;
        return session.Update(adapter, edit);
    };
    host->StartJob(new NetworkJob<decltype(change)>(change, done));
}

static void
AdapterFact(PageBuilder &page, UINT title, const std::wstring &value)
{
    auto &row = page.Info(Str(title), value);
    size_t start = 0;
    for (;;)
    {
        size_t end = value.find(L", ", start);
        row.Options.push_back(value.empty() ? L"\u2014" : value.substr(start, end - start));
        if (end == std::wstring::npos)
            break;
        start = end + 2;
    }
}

static void
DeviceHeader(PageBuilder &page, const Adapter &item, WlanSession *wlan, bool on)
{
    SettingsHost *host = page.Host;
    const auto &device = item.Device;
    const auto *adapter = item.Info;
    bool radio = wlan && wlan->Available() && !device.Disabled;
    std::wstring title = item.Description.empty() ? item.Title : item.Description;
    if (!item.Label.empty() && item.Label != title && !StrStrIW(title.c_str(), item.Label.c_str()))
        title = item.Label + L" \u00b7 " + title;
    std::wstring detail = item.State;
    if (on && adapter && adapter->OperStatus == IfOperStatusUp)
    {
        detail = Str(IDS_NET_CONNECTED);
        auto speed = LinkSpeed(adapter->ReceiveLinkSpeed);
        if (!speed.empty())
            detail += L" \u00b7 " + speed;
    }
    else if (!on)
        detail = Str(IDS_ADAPTER_DISABLED);
    page.Group().Network = NetworkSection::Device;
    auto &toggle = page.Toggle(title, detail, item.Icon, on, [host, device, radio](int enabled)
    {
        if (radio)
        {
            WlanSession session(device.Guid);
            DWORD error = session.SetRadio(enabled != 0);
            if (error != ERROR_SUCCESS)
                ShowError(host->Window(), error);
            host->SetTimerRefresh(1500);
        }
        else
            ChangeDevice(host, device, enabled != 0);
    });
    toggle.Enabled = radio || (!device.Instance.empty() && IsAdmin());
    toggle.Value = Str(on ? IDS_NET_ENABLED : IDS_ADAPTER_DISABLED);
    page.Group().Network = NetworkSection::Addresses;
    auto &row = page.Info(item.Title, on ? item.State : Str(IDS_ADAPTER_DISABLED));
    row.Addresses = item.Addresses;
    row.Addresses.Ipv6 = item.Addresses.Ipv6.substr(0, item.Addresses.Ipv6.find(L','));
    row.Addresses.Ipv4 = item.Addresses.Ipv4.substr(0, item.Addresses.Ipv4.find(L','));
    row.Status = on ? item.Status : NetworkStatus::Disconnected;
}

static void
AdapterPage(PageBuilder &page, const Adapter &item, PageId mode)
{
    const auto *adapter = item.Info;
    const std::wstring &name = item.Device.Guid;
    const bool properties = mode == PageId::AdapterProperties;
    const bool editor = mode == PageId::AdapterIp || mode == PageId::AdapterDns;
    page.AdapterTitle = item.Title;
    if (!properties && !editor && mode != PageId::WiFiJoin)
        page.Title = item.Title;
    if (mode == PageId::WiFiJoin)
    {
        WlanSession session(name);
        std::wstring key = page.Param.substr(name.size() + 1);
        for (const auto &network : AvailableNetworks(session))
        {
            if (key == WifiKey(network))
            {
                JoinPage(page, item, network);
                return;
            }
        }
        page.Group().Network = NetworkSection::Networks;
        page.Text(Str(IDS_WIFI_NO_NETWORKS));
        return;
    }
    if (!properties && !editor)
    {
        if (item.Wireless)
        {
            WlanSession wlan(name);
            bool on = !item.Device.Disabled && (!wlan.Available() || wlan.RadioOn());
            DeviceHeader(page, item, &wlan, on);
            AdapterWiFi(page, item, wlan, on, mode == PageId::WiFiKnown);
        }
        else
            DeviceHeader(page, item, NULL, !item.Device.Disabled);
    }
    if (!adapter || item.Device.Disabled)
    {
        if (properties || editor)
        {
            page.Group().Network = NetworkSection::Facts;
            page.Text(Str(IDS_ADAPTER_DISABLED));
        }
        return;
    }

    std::wstring key = L"SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces\\" + name;
    bool dhcp = ReadDword(HKEY_LOCAL_MACHINE, key.c_str(), L"EnableDHCP", adapter->Dhcpv4Enabled) != 0;
    bool autoDns = ReadString(HKEY_LOCAL_MACHINE, key.c_str(), L"NameServer").empty();
    std::wstring ip, mask, gateway, firstGateway, dns, dns1, dns2;
    for (auto address = adapter->FirstUnicastAddress; address; address = address->Next)
    {
        if (address->Address.lpSockaddr && address->Address.lpSockaddr->sa_family == AF_INET)
        {
            ip = SocketAddressText(address->Address);
            mask = PrefixMask(address->OnLinkPrefixLength);
            break;
        }
    }
    for (auto address = adapter->FirstGatewayAddress; address; address = address->Next)
    {
        std::wstring value = SocketAddressText(address->Address);
        if (value.empty())
            continue;
        gateway += (gateway.empty() ? L"" : L", ") + value;
        if (firstGateway.empty() && address->Address.lpSockaddr->sa_family == AF_INET)
            firstGateway = value;
    }
    for (auto address = adapter->FirstDnsServerAddress; address; address = address->Next)
    {
        std::wstring value = SocketAddressText(address->Address);
        if (value.empty())
            continue;
        dns += (dns.empty() ? L"" : L", ") + value;
        if (address->Address.lpSockaddr->sa_family == AF_INET)
        {
            if (dns1.empty())
                dns1 = value;
            else if (dns2.empty())
                dns2 = value;
        }
    }
    if (editor)
    {
        bool isDns = mode == PageId::AdapterDns;
        page.Title = isDns ? L"DNS" : L"IPv4";
        page.Group().Network = NetworkSection::Editor;
        std::vector<std::wstring> assignments;
        assignments.push_back(Str(IDS_DHCP));
        assignments.push_back(Str(IDS_MANUAL));
        page.Choice(Str(IDS_NET_ASSIGNMENT), L"", NULL, assignments, (isDns ? autoDns : dhcp) ? 0 : 1, nullptr);
        if (isDns)
        {
            page.Info(Str(IDS_PREFERRED_DNS), dns1);
            page.Info(Str(IDS_ALTERNATE_DNS), dns2);
        }
        else
        {
            page.Info(Str(IDS_IPV4), ip);
            page.Info(Str(IDS_SUBNET_MASK), mask);
            page.Info(Str(IDS_GATEWAY), firstGateway);
        }
        auto &apply = page.Button(L"", L"", NULL, Str(IDS_APPLY_BUTTON), nullptr);
        apply.Actions.push_back(Str(IDS_CANCEL));
        apply.Accent = true;
        return;
    }
    if (!properties)
    {
        bool admin = IsAdmin();
        page.Group(Str(IDS_NET_CONFIGURATION)).Network = NetworkSection::Configuration;
        page.Navigate(Str(IDS_IPV4), Str(dhcp ? IDS_DHCP : IDS_MANUAL), L"edit_16_regular", PageId::AdapterIp, name).Enabled = admin;
        page.Navigate(Str(IDS_DNS_SERVERS), Str(autoDns ? IDS_DHCP : IDS_MANUAL), L"edit_16_regular", PageId::AdapterDns, name).Enabled = admin;
        if (item.Wireless)
        {
            page.Group().Network = NetworkSection::Properties;
            page.Navigate(Str(IDS_NET_PROPERTIES), L"", L"info_16_regular", PageId::AdapterProperties, name);
            return;
        }
    }
    page.Group(properties ? L"" : Str(IDS_PROPERTIES)).Network = NetworkSection::Facts;
    AdapterFact(page, IDS_NET_LINK, Str(adapter->OperStatus == IfOperStatusUp ? IDS_NET_CONNECTED : IDS_NET_DISCONNECTED));
    AdapterFact(page, IDS_LINK_SPEED, LinkSpeed(adapter->ReceiveLinkSpeed));
    AdapterFact(page, IDS_IPV4, item.Addresses.Ipv4);
    AdapterFact(page, IDS_SUBNET_MASK, mask);
    AdapterFact(page, IDS_IPV6, item.Addresses.Ipv6);
    AdapterFact(page, IDS_GATEWAY, gateway);
    AdapterFact(page, IDS_DNS_SERVERS, dns);
    AdapterFact(page, IDS_MAC_ADDRESS, item.Addresses.Mac);
}

static void
SelectAdapter(PageBuilder &page, PageId mode)
{
    if (page.Indexing)
        return;
    if (mode == PageId::WiFiKnown && page.Param.empty())
    {
        AdapterList(page, true, PageId::WiFiKnown);
        return;
    }
    std::wstring name = page.Param.substr(0, page.Param.find(L'\n'));
    auto table = AdapterTable();
    for (const Adapter &item : ReadAdapters(table))
    {
        if (name.empty() ? mode == PageId::Adapter && !item.Wireless : !lstrcmpiW(item.Device.Guid.c_str(), name.c_str()))
        {
            if (mode == PageId::WiFiJoin && (!item.Wireless || page.Param.size() <= name.size()))
                break;
            AdapterPage(page, item, mode);
            return;
        }
    }
    page.Group().Network = NetworkSection::Facts;
    page.Text(Str(IDS_ADAPTER_GONE));
}

void BuildAdapter(PageBuilder &page) { SelectAdapter(page, PageId::Adapter); }
void BuildWiFiKnown(PageBuilder &page) { SelectAdapter(page, PageId::WiFiKnown); }
void BuildWiFiJoin(PageBuilder &page) { SelectAdapter(page, PageId::WiFiJoin); }
void BuildAdapterProperties(PageBuilder &page) { SelectAdapter(page, PageId::AdapterProperties); }
void BuildAdapterIp(PageBuilder &page) { SelectAdapter(page, PageId::AdapterIp); }
void BuildAdapterDns(PageBuilder &page) { SelectAdapter(page, PageId::AdapterDns); }

static bool
QueryProxy(DWORD *flags, std::wstring &server, std::wstring &bypass, std::wstring &script)
{
    INTERNET_PER_CONN_OPTIONW options[4];
    INTERNET_PER_CONN_OPTION_LISTW list = { sizeof(list) };
    DWORD size = sizeof(list);

    options[0].dwOption = INTERNET_PER_CONN_FLAGS;
    options[1].dwOption = INTERNET_PER_CONN_PROXY_SERVER;
    options[2].dwOption = INTERNET_PER_CONN_PROXY_BYPASS;
    options[3].dwOption = INTERNET_PER_CONN_AUTOCONFIG_URL;
    list.dwOptionCount = _countof(options);
    list.pOptions = options;
    if (!InternetQueryOptionW(NULL, INTERNET_OPTION_PER_CONNECTION_OPTION, &list, &size))
        return false;
    *flags = options[0].Value.dwValue;
    server = options[1].Value.pszValue ? options[1].Value.pszValue : L"";
    bypass = options[2].Value.pszValue ? options[2].Value.pszValue : L"";
    script = options[3].Value.pszValue ? options[3].Value.pszValue : L"";
    for (UINT i = 1; i < _countof(options); i++)
    {
        if (options[i].Value.pszValue)
            GlobalFree(options[i].Value.pszValue);
    }
    return true;
}

static void
StoreProxy(HWND owner, DWORD flags, const std::wstring &server, const std::wstring &bypass, const std::wstring &script)
{
    INTERNET_PER_CONN_OPTIONW options[4];
    INTERNET_PER_CONN_OPTION_LISTW list = { sizeof(list) };

    options[0].dwOption = INTERNET_PER_CONN_FLAGS;
    options[0].Value.dwValue = flags;
    options[1].dwOption = INTERNET_PER_CONN_PROXY_SERVER;
    options[1].Value.pszValue = (LPWSTR)server.c_str();
    options[2].dwOption = INTERNET_PER_CONN_PROXY_BYPASS;
    options[2].Value.pszValue = (LPWSTR)bypass.c_str();
    options[3].dwOption = INTERNET_PER_CONN_AUTOCONFIG_URL;
    options[3].Value.pszValue = (LPWSTR)script.c_str();
    list.dwOptionCount = _countof(options);
    list.pOptions = options;
    if (!InternetSetOptionW(NULL, INTERNET_OPTION_PER_CONNECTION_OPTION, &list, sizeof(list)))
    {
        ShowError(owner, GetLastError());
        return;
    }
    InternetSetOptionW(NULL, INTERNET_OPTION_SETTINGS_CHANGED, NULL, 0);
    InternetSetOptionW(NULL, INTERNET_OPTION_REFRESH, NULL, 0);
}

void
BuildProxy(PageBuilder &page)
{
    SettingsHost *host = page.Host;
    DWORD flags = PROXY_TYPE_DIRECT;
    std::wstring server, bypass, script;
    bool local;

    if (!page.Indexing)
        QueryProxy(&flags, server, bypass, script);
    local = bypass.find(L"<local>") != std::wstring::npos;

    page.Group(Str(IDS_PROXY_AUTOMATIC));
    page.Toggle(Str(IDS_PROXY_DETECT), Str(IDS_PROXY_DETECT_DESC), L"globe_20_regular",
                (flags & PROXY_TYPE_AUTO_DETECT) != 0,
                [host, flags, server, bypass, script](int on)
                {
                    StoreProxy(host->Window(), on ? (flags | PROXY_TYPE_AUTO_DETECT) : (flags & ~PROXY_TYPE_AUTO_DETECT),
                               server, bypass, script);
                });
    page.Toggle(Str(IDS_PROXY_SCRIPT), script.empty() ? Str(IDS_PROXY_SCRIPT_DESC) : script, L"code_20_regular",
                (flags & PROXY_TYPE_AUTO_PROXY_URL) != 0,
                [host, flags, server, bypass, script](int on)
                {
                    std::wstring address = script;
                    if (on && address.empty() &&
                        !InputBox(host->Window(), Str(IDS_PROXY_SCRIPT), Str(IDS_PROXY_SCRIPT_ADDRESS), address))
                        return;
                    StoreProxy(host->Window(),
                               on ? (flags | PROXY_TYPE_AUTO_PROXY_URL) : (flags & ~PROXY_TYPE_AUTO_PROXY_URL), server,
                               bypass, address);
                });
    page.Button(Str(IDS_PROXY_SCRIPT_ADDRESS), script, NULL, Str(IDS_EDIT),
                [host, flags, server, bypass, script](int)
                {
                    std::wstring address = script;
                    if (InputBox(host->Window(), Str(IDS_PROXY_SCRIPT), Str(IDS_PROXY_SCRIPT_ADDRESS), address))
                        StoreProxy(host->Window(), flags, server, bypass, address);
                });

    page.Group(Str(IDS_PROXY_MANUAL));
    page.Toggle(Str(IDS_PROXY_USE), Str(IDS_PROXY_USE_DESC), L"globe_shield_20_regular", (flags & PROXY_TYPE_PROXY) != 0,
                [host, flags, server, bypass, script](int on)
                {
                    std::wstring address = server;
                    if (on && address.empty() &&
                        !InputBox(host->Window(), Str(IDS_PROXY_MANUAL), Str(IDS_PROXY_SERVER_PROMPT), address))
                        return;
                    StoreProxy(host->Window(), on ? (flags | PROXY_TYPE_PROXY) : (flags & ~PROXY_TYPE_PROXY), address,
                               bypass, script);
                });
    page.Button(Str(IDS_PROXY_SERVER), server.empty() ? Str(IDS_NOT_SET) : server, NULL, Str(IDS_EDIT),
                [host, flags, server, bypass, script](int)
                {
                    std::wstring address = server;
                    if (InputBox(host->Window(), Str(IDS_PROXY_MANUAL), Str(IDS_PROXY_SERVER_PROMPT), address))
                        StoreProxy(host->Window(), flags, address, bypass, script);
                });
    page.Button(Str(IDS_PROXY_EXCEPTIONS), bypass.empty() ? Str(IDS_NOT_SET) : bypass, NULL, Str(IDS_EDIT),
                [host, flags, server, bypass, script](int)
                {
                    std::wstring list = bypass;
                    if (InputBox(host->Window(), Str(IDS_PROXY_MANUAL), Str(IDS_PROXY_EXCEPTIONS_PROMPT), list))
                        StoreProxy(host->Window(), flags, server, list, script);
                });
    page.Toggle(Str(IDS_PROXY_LOCAL), std::wstring(), NULL, local,
                [host, flags, server, bypass, script](int on)
                {
                    std::wstring list = bypass;
                    size_t at = list.find(L"<local>");
                    if (on && at == std::wstring::npos)
                        list += (list.empty() ? L"" : L";") + std::wstring(L"<local>");
                    else if (!on && at != std::wstring::npos)
                    {
                        list.erase(at, 7);
                        while (!list.empty() && list[list.size() - 1] == L';')
                            list.pop_back();
                        if (!list.empty() && list[0] == L';')
                            list.erase(0, 1);
                    }
                    StoreProxy(host->Window(), flags, server, list, script);
                });
}
