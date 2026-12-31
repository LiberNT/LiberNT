/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Firewall and network protection page
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "settings.h"
#include <netlistmgr.h>
#include <netfw.h>
#include <memory>

#define FIREWALL_POLICY_KEY L"SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\FirewallPolicy\\"

enum FirewallProfile
{
    FirewallDomain = 1,
    FirewallPrivate = 2,
    FirewallPublic = 4
};

static const struct
{
    FirewallProfile Profile;
    UINT Title;
    LPCWSTR Key;
    LPCWSTR LogKey;
} FirewallProfiles[] =
{
    { FirewallDomain, IDS_FIREWALL_DOMAIN, FIREWALL_POLICY_KEY L"DomainProfile",
      FIREWALL_POLICY_KEY L"DomainProfile\\Logging" },
    { FirewallPrivate, IDS_FIREWALL_PRIVATE, FIREWALL_POLICY_KEY L"StandardProfile",
      FIREWALL_POLICY_KEY L"StandardProfile\\Logging" },
    { FirewallPublic, IDS_FIREWALL_PUBLIC, FIREWALL_POLICY_KEY L"PublicProfile",
      FIREWALL_POLICY_KEY L"PublicProfile\\Logging" },
};

static unsigned
ActiveProfiles()
{
    INetworkListManager *manager;
    IEnumNetworks *networks;
    INetwork *network;
    unsigned profiles = 0;
    ULONG fetched;

    if (FAILED(CoCreateInstance(CLSID_NetworkListManager, NULL, CLSCTX_ALL, IID_PPV_ARG(INetworkListManager, &manager))))
        return FirewallPublic;
    if (manager->GetNetworks(NLM_ENUM_NETWORK_CONNECTED, &networks) == S_OK)
    {
        while (networks->Next(1, &network, &fetched) == S_OK)
        {
            NLM_NETWORK_CATEGORY category;

            if (FAILED(network->GetCategory(&category)) || category == NLM_NETWORK_CATEGORY_PUBLIC)
                profiles |= FirewallPublic;
            else if (category == NLM_NETWORK_CATEGORY_PRIVATE)
                profiles |= FirewallPrivate;
            else
                profiles |= FirewallDomain;
            network->Release();
        }
        networks->Release();
    }
    manager->Release();
    return profiles ? profiles : FirewallPublic;
}

static void
ProfileToggle(PageBuilder &page, UINT title, UINT detail, LPCWSTR icon, LPCWSTR key, LPCWSTR value, DWORD fallback, bool inverted = false)
{
    SettingsHost *host = page.Host;

    page.Toggle(Str(title), Str(detail), icon, (ReadDword(HKEY_LOCAL_MACHINE, key, value, fallback) != 0) != inverted,
                [host, key, value, inverted](int on)
                {
                    if (!WriteDword(HKEY_LOCAL_MACHINE, key, value, (on != 0) != inverted))
                        ShowError(host->Window(), ERROR_ACCESS_DENIED);
                    host->Refresh();
                });
}

void
BuildFirewall(PageBuilder &page)
{
    SettingsHost *host = page.Host;
    unsigned active = page.Indexing ? 0 : ActiveProfiles();

    for (const auto &profile : FirewallProfiles)
    {
        std::wstring title = Str(profile.Title);

        if (active & profile.Profile)
            title = Format(IDS_FIREWALL_ACTIVE, title.c_str());
        page.Group(title);
        ProfileToggle(page, IDS_FIREWALL_ON, IDS_FIREWALL_ON_DESC, L"globe_shield_20_regular",
                      profile.Key, L"EnableFirewall", TRUE);
        ProfileToggle(page, IDS_FIREWALL_BLOCK_UNLISTED, IDS_FIREWALL_BLOCK_UNLISTED_DESC, L"globe_shield_20_regular",
                      profile.Key, L"DefaultInboundAction", TRUE);
        ProfileToggle(page, IDS_FIREWALL_BLOCK_ALL, IDS_FIREWALL_BLOCK_ALL_DESC, L"globe_shield_20_regular",
                      profile.Key, L"DoNotAllowExceptions", FALSE);
        ProfileToggle(page, IDS_FIREWALL_NOTIFY, IDS_FIREWALL_NOTIFY_DESC, L"globe_shield_20_regular",
                      profile.Key, L"DisableNotifications", FALSE, true);
        ProfileToggle(page, IDS_FIREWALL_LOG, IDS_FIREWALL_LOG_DESC, L"globe_shield_20_regular",
                      profile.LogKey, L"LogDroppedPackets", FALSE);
    }

    page.Group();
    page.Navigate(Str(IDS_PAGE_FIREWALL_APPS), Str(IDS_FIREWALL_APPS_DESC), L"globe_shield_20_regular",
                  PageId::FirewallApps);
    page.Navigate(Str(IDS_PAGE_FIREWALL_RULES), Str(IDS_FIREWALL_RULES_DESC), L"globe_shield_20_regular",
                  PageId::FirewallRules);
    page.Button(Str(IDS_FIREWALL_RESTORE), Str(IDS_FIREWALL_RESTORE_DESC), L"globe_shield_20_regular",
                Str(IDS_FIREWALL_RESTORE_ACTION),
                [host](int)
                {
                    INetFwPolicy2 *policy = NULL;

                    if (MessageBoxW(host->Window(), Str(IDS_FIREWALL_RESTORE_CONFIRM).c_str(),
                                    Str(IDS_FIREWALL_RESTORE).c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
                        return;
                    HRESULT hr = CoCreateInstance(CLSID_NetFwPolicy2, NULL, CLSCTX_INPROC_SERVER,
                                                  IID_PPV_ARG(INetFwPolicy2, &policy));
                    if (SUCCEEDED(hr))
                    {
                        hr = policy->RestoreLocalFirewallDefaults();
                        policy->Release();
                    }
                    if (FAILED(hr))
                        ShowError(host->Window(), HRESULT_CODE(hr));
                    host->Refresh();
                });
}

using FirewallRulePtr = std::shared_ptr<INetFwRule>;

static std::wstring
RuleString(INetFwRule *rule, HRESULT (STDMETHODCALLTYPE INetFwRule::*get)(BSTR *))
{
    BSTR value = NULL;
    std::wstring result;

    if (SUCCEEDED((rule->*get)(&value)) && value)
        result = value;
    SysFreeString(value);
    return result;
}

static INetFwRules *
FirewallRules()
{
    INetFwPolicy2 *policy;
    INetFwRules *rules = NULL;

    if (FAILED(CoCreateInstance(CLSID_NetFwPolicy2, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(INetFwPolicy2, &policy))))
        return NULL;
    if (FAILED(policy->get_Rules(&rules)))
        rules = NULL;
    policy->Release();
    return rules;
}

static std::vector<FirewallRulePtr>
ListRules()
{
    std::vector<FirewallRulePtr> list;
    INetFwRules *rules = FirewallRules();
    IUnknown *unknown = NULL;
    IEnumVARIANT *items = NULL;
    VARIANT item;
    ULONG fetched;

    if (!rules)
        return list;
    if (SUCCEEDED(rules->get__NewEnum(&unknown)) &&
        SUCCEEDED(unknown->QueryInterface(IID_PPV_ARG(IEnumVARIANT, &items))))
    {
        VariantInit(&item);
        while (items->Next(1, &item, &fetched) == S_OK)
        {
            INetFwRule *rule;

            if (V_VT(&item) == VT_DISPATCH &&
                SUCCEEDED(V_DISPATCH(&item)->QueryInterface(IID_PPV_ARG(INetFwRule, &rule))))
            {
                list.push_back(FirewallRulePtr(rule, [](INetFwRule *object) { object->Release(); }));
            }
            VariantClear(&item);
        }
        items->Release();
    }
    if (unknown)
        unknown->Release();
    rules->Release();
    return list;
}

static void
ReportRule(SettingsHost *host, HRESULT hr)
{
    if (FAILED(hr))
        ShowError(host->Window(), hr == E_ACCESSDENIED ? ERROR_ACCESS_DENIED : ERROR_GEN_FAILURE);
    host->Refresh();
}

static void
RemoveRule(SettingsHost *host, INetFwRule *rule)
{
    INetFwRules *rules = FirewallRules();
    GUID id;
    WCHAR text[40];
    HRESULT hr = rules ? CoCreateGuid(&id) : E_FAIL;

    if (SUCCEEDED(hr) && StringFromGUID2(id, text, _countof(text)))
    {
        BSTR name = SysAllocString(text);

        hr = name ? rule->put_Name(name) : E_OUTOFMEMORY;
        if (SUCCEEDED(hr))
            hr = rules->Remove(name);
        SysFreeString(name);
    }
    if (rules)
        rules->Release();
    ReportRule(host, hr);
}

static HRESULT
AllowApp(const std::wstring &path)
{
    INetFwRules *rules = FirewallRules();
    INetFwRule *rule = NULL;
    BSTR name = SysAllocString(PathFindFileNameW(path.c_str()));
    BSTR program = SysAllocString(path.c_str());
    HRESULT hr = rules && name && program
                     ? CoCreateInstance(CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(INetFwRule, &rule))
                     : E_FAIL;

    if (SUCCEEDED(hr))
        hr = rule->put_Name(name);
    if (SUCCEEDED(hr))
        hr = rule->put_ApplicationName(program);
    if (SUCCEEDED(hr))
        hr = rule->put_Profiles(NET_FW_PROFILE2_DOMAIN | NET_FW_PROFILE2_PRIVATE);
    if (SUCCEEDED(hr))
        hr = rule->put_Enabled(VARIANT_TRUE);
    if (SUCCEEDED(hr))
        hr = rules->Add(rule);

    if (rule)
        rule->Release();
    if (rules)
        rules->Release();
    SysFreeString(name);
    SysFreeString(program);
    return hr;
}

static void
AppNetworkToggle(PageBuilder &page, const FirewallRulePtr &rule, UINT title, LONG mask, LONG profiles, bool enabled)
{
    SettingsHost *host = page.Host;

    page.Toggle(Str(title), std::wstring(), NULL, enabled && (profiles & mask),
                [host, rule, mask](int on)
                {
                    VARIANT_BOOL wasEnabled = VARIANT_FALSE;
                    LONG selected = 0;
                    HRESULT hr = rule->get_Profiles(&selected);

                    if (SUCCEEDED(hr))
                        hr = rule->get_Enabled(&wasEnabled);
                    if (SUCCEEDED(hr))
                    {
                        if (!wasEnabled)
                            selected = 0;
                        selected = on ? selected | mask : selected & ~mask;
                        if (selected)
                            hr = rule->put_Profiles(selected);
                    }
                    if (SUCCEEDED(hr))
                        hr = rule->put_Enabled(selected ? VARIANT_TRUE : VARIANT_FALSE);
                    ReportRule(host, hr);
                });
}

static void
RemoveButton(PageBuilder &page, const FirewallRulePtr &rule, const std::wstring &detail)
{
    SettingsHost *host = page.Host;

    page.Button(Str(IDS_FIREWALL_REMOVE_RULE), detail, NULL, Str(IDS_FIREWALL_REMOVE),
                [host, rule](int) { RemoveRule(host, rule.get()); });
}

void
BuildFirewallApps(PageBuilder &page)
{
    SettingsHost *host = page.Host;

    page.Group();
    page.Button(Str(IDS_FIREWALL_ADD_APP), Str(IDS_FIREWALL_APPS_DESC), L"globe_shield_20_regular",
                Str(IDS_BROWSE_APP),
                [host](int)
                {
                    WCHAR file[MAX_PATH] = L"";
                    std::wstring filter = Str(IDS_FIREWALL_APP_FILTER);
                    OPENFILENAMEW ofn = { sizeof(ofn) };

                    std::replace(filter.begin(), filter.end(), L'|', L'\0');
                    filter.push_back(L'\0');
                    ofn.hwndOwner = host->Window();
                    ofn.lpstrFilter = filter.c_str();
                    ofn.lpstrFile = file;
                    ofn.nMaxFile = _countof(file);
                    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
                    if (GetOpenFileNameW(&ofn))
                        ReportRule(host, AllowApp(file));
                });

    if (page.Indexing)
        return;

    for (const FirewallRulePtr &rule : ListRules())
    {
        std::wstring program = RuleString(rule.get(), &INetFwRule::get_ApplicationName);
        NET_FW_RULE_DIRECTION direction;
        NET_FW_ACTION action;
        VARIANT_BOOL enabled;
        LONG profiles;

        if (program.empty() || FAILED(rule->get_Direction(&direction)) || FAILED(rule->get_Action(&action)) ||
            FAILED(rule->get_Enabled(&enabled)) || FAILED(rule->get_Profiles(&profiles)) ||
            direction != NET_FW_RULE_DIR_IN || action != NET_FW_ACTION_ALLOW)
        {
            continue;
        }

        page.Group(RuleString(rule.get(), &INetFwRule::get_Name));
        AppNetworkToggle(page, rule, IDS_FIREWALL_PRIVATE_NETWORKS,
                         NET_FW_PROFILE2_DOMAIN | NET_FW_PROFILE2_PRIVATE, profiles, enabled != VARIANT_FALSE);
        AppNetworkToggle(page, rule, IDS_FIREWALL_PUBLIC_NETWORKS, NET_FW_PROFILE2_PUBLIC, profiles,
                         enabled != VARIANT_FALSE);
        RemoveButton(page, rule, program);
    }
}

static HRESULT
AddCustomRule(const std::vector<std::wstring> &fields, NET_FW_RULE_DIRECTION direction, NET_FW_ACTION action)
{
    INetFwRules *rules = FirewallRules();
    INetFwRule *rule = NULL;
    BSTR name = SysAllocString(fields[0].c_str());
    BSTR program = SysAllocString(fields[1].c_str());
    BSTR port = SysAllocString(fields[3].c_str());
    LONG protocol = NET_FW_IP_PROTOCOL_ANY;
    HRESULT hr = rules && name && program && port
                     ? CoCreateInstance(CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(INetFwRule, &rule))
                     : E_FAIL;

    if (!lstrcmpiW(fields[2].c_str(), L"TCP"))
        protocol = NET_FW_IP_PROTOCOL_TCP;
    else if (!lstrcmpiW(fields[2].c_str(), L"UDP"))
        protocol = NET_FW_IP_PROTOCOL_UDP;
    else if (!fields[2].empty())
        hr = E_INVALIDARG;
    if (fields[0].empty() || (!fields[3].empty() && protocol == NET_FW_IP_PROTOCOL_ANY))
        hr = E_INVALIDARG;

    if (SUCCEEDED(hr))
        hr = rule->put_Name(name);
    if (SUCCEEDED(hr) && !fields[1].empty())
        hr = rule->put_ApplicationName(program);
    if (SUCCEEDED(hr) && protocol != NET_FW_IP_PROTOCOL_ANY)
        hr = rule->put_Protocol(protocol);
    if (SUCCEEDED(hr) && !fields[3].empty())
        hr = direction == NET_FW_RULE_DIR_IN ? rule->put_LocalPorts(port) : rule->put_RemotePorts(port);
    if (SUCCEEDED(hr))
        hr = rule->put_Direction(direction);
    if (SUCCEEDED(hr))
        hr = rule->put_Action(action);
    if (SUCCEEDED(hr))
        hr = rule->put_Profiles(NET_FW_PROFILE2_ALL);
    if (SUCCEEDED(hr))
        hr = rule->put_Enabled(VARIANT_TRUE);
    if (SUCCEEDED(hr))
        hr = rules->Add(rule);

    if (rule)
        rule->Release();
    if (rules)
        rules->Release();
    SysFreeString(name);
    SysFreeString(program);
    SysFreeString(port);
    return hr;
}

static void
NewRuleButton(PageBuilder &page, UINT title, NET_FW_RULE_DIRECTION direction)
{
    SettingsHost *host = page.Host;

    page.Button(Str(title), Str(IDS_FIREWALL_NEW_RULE_DESC), L"globe_shield_20_regular", Str(IDS_FIREWALL_NEW),
                [host, title, direction](int)
                {
                    std::vector<std::wstring> labels, values;

                    labels.push_back(Str(IDS_FIREWALL_RULE_NAME));
                    labels.push_back(Str(IDS_FIREWALL_RULE_PROGRAM));
                    labels.push_back(Str(IDS_FIREWALL_RULE_PROTOCOL));
                    labels.push_back(Str(IDS_FIREWALL_RULE_PORT));
                    if (!InputFields(host->Window(), Str(title), labels, values, std::vector<bool>()))
                        return;
                    int answer = MessageBoxW(host->Window(), Str(IDS_FIREWALL_RULE_ACTION).c_str(), Str(title).c_str(),
                                             MB_YESNOCANCEL | MB_ICONQUESTION);
                    if (answer != IDYES && answer != IDNO)
                        return;
                    HRESULT hr = AddCustomRule(values, direction,
                                               answer == IDYES ? NET_FW_ACTION_ALLOW : NET_FW_ACTION_BLOCK);
                    if (hr == E_INVALIDARG)
                        ShowError(host->Window(), ERROR_INVALID_PARAMETER);
                    else
                        ReportRule(host, hr);
                    host->Refresh();
                });
}

void
BuildFirewallRules(PageBuilder &page)
{
    SettingsHost *host = page.Host;

    if (page.Indexing)
        return;

    page.Group();
    NewRuleButton(page, IDS_FIREWALL_NEW_INBOUND, NET_FW_RULE_DIR_IN);
    NewRuleButton(page, IDS_FIREWALL_NEW_OUTBOUND, NET_FW_RULE_DIR_OUT);

    std::vector<FirewallRulePtr> rules = ListRules();

    if (rules.empty())
    {
        page.Group();
        page.Text(Str(IDS_FIREWALL_NO_RULES));
    }

    for (const FirewallRulePtr &rule : rules)
    {
        NET_FW_RULE_DIRECTION direction;
        NET_FW_ACTION action;
        VARIANT_BOOL enabled;
        LONG protocol;

        if (FAILED(rule->get_Direction(&direction)) || FAILED(rule->get_Action(&action)) ||
            FAILED(rule->get_Enabled(&enabled)) || FAILED(rule->get_Protocol(&protocol)))
        {
            continue;
        }

        std::wstring detail = Str(direction == NET_FW_RULE_DIR_OUT ? IDS_FIREWALL_OUTBOUND : IDS_FIREWALL_INBOUND);
        std::wstring ports = RuleString(rule.get(), &INetFwRule::get_LocalPorts);
        std::wstring remote = RuleString(rule.get(), &INetFwRule::get_RemotePorts);
        std::wstring program = RuleString(rule.get(), &INetFwRule::get_ApplicationName);

        detail += L" \x00b7 ";
        detail += Str(action == NET_FW_ACTION_BLOCK ? IDS_FIREWALL_BLOCK : IDS_FIREWALL_ALLOW);
        if (protocol == NET_FW_IP_PROTOCOL_TCP)
            detail += L" \x00b7 TCP";
        else if (protocol == NET_FW_IP_PROTOCOL_UDP)
            detail += L" \x00b7 UDP";
        if (!ports.empty() && ports != L"*")
            detail += L" " + ports;
        if (!remote.empty() && remote != L"*")
            detail += L" \x2192 " + remote;

        page.Group(RuleString(rule.get(), &INetFwRule::get_Name));
        page.Toggle(Str(IDS_FIREWALL_RULE_ENABLED), detail, NULL, enabled != VARIANT_FALSE,
                    [host, rule](int on)
                    {
                        ReportRule(host, rule->put_Enabled(on ? VARIANT_TRUE : VARIANT_FALSE));
                    });
        RemoveButton(page, rule, program);
    }
}
