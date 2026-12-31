/*
 * PROJECT:     LiberNT Windows Firewall console
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Show and edit the firewall rules and profiles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <initguid.h>
#include <objbase.h>
#include <oleauto.h>
#include <stdio.h>
#include <wchar.h>

#include "model.h"
#include "resource.h"

#define POLICY_KEY L"SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\FirewallPolicy\\"
#define ALL_PROFILES (NET_FW_PROFILE2_DOMAIN | NET_FW_PROFILE2_PRIVATE | NET_FW_PROFILE2_PUBLIC)
#define ID_LIST 1
#define ID_SCOPE 2

static HINSTANCE Instance;
static HWND Scope, List;
static INetFwPolicy2 *Policy;
static INetFwRules *Rules;
static NET_FW_RULE_DIRECTION Direction = NET_FW_RULE_DIR_IN;

static PCWSTR
Text(
    _In_ UINT Id)
{
    static WCHAR Buffers[8][128];
    static UINT Next;
    PWSTR Buffer = Buffers[Next++ % ARRAYSIZE(Buffers)];

    Buffer[0] = UNICODE_NULL;
    LoadStringW(Instance, Id, Buffer, ARRAYSIZE(Buffers[0]));
    return Buffer;
}

static void
ReportFailure(
    _In_ HWND Window,
    _In_ HRESULT Result)
{
    WCHAR Message[160];

    _snwprintf(Message, ARRAYSIZE(Message), Text(IDS_FAILED), Result);
    Message[ARRAYSIZE(Message) - 1] = UNICODE_NULL;
    MessageBoxW(Window, Message, Text(IDS_TITLE), MB_ICONERROR);
}

static INetFwRule *
ItemRule(
    _In_ int Item)
{
    LVITEMW Entry = { LVIF_PARAM, Item };

    if (Item < 0 || !ListView_GetItem(List, &Entry))
        return NULL;
    return (INetFwRule *)Entry.lParam;
}

static void
ClearList(void)
{
    int Index, Count = ListView_GetItemCount(List);

    for (Index = 0; Index < Count; Index++)
    {
        INetFwRule *Rule = ItemRule(Index);

        if (Rule != NULL)
            INetFwRule_Release(Rule);
    }
    ListView_DeleteAllItems(List);
}

static void
ProfileText(
    _In_ LONG Profiles,
    _Out_writes_z_(Capacity) PWSTR Value,
    _In_ size_t Capacity)
{
    if ((Profiles & ALL_PROFILES) == ALL_PROFILES)
    {
        lstrcpynW(Value, Text(IDS_ALL), (int)Capacity);
        return;
    }
    _snwprintf(Value, Capacity, L"%s%s%s%s%s",
               (Profiles & NET_FW_PROFILE2_DOMAIN) ? Text(IDS_DOMAIN) : L"",
               (Profiles & NET_FW_PROFILE2_DOMAIN) && (Profiles & (ALL_PROFILES & ~NET_FW_PROFILE2_DOMAIN)) ? L", " : L"",
               (Profiles & NET_FW_PROFILE2_PRIVATE) ? Text(IDS_PRIVATE) : L"",
               (Profiles & NET_FW_PROFILE2_PRIVATE) && (Profiles & NET_FW_PROFILE2_PUBLIC) ? L", " : L"",
               (Profiles & NET_FW_PROFILE2_PUBLIC) ? Text(IDS_PUBLIC) : L"");
    Value[Capacity - 1] = UNICODE_NULL;
}

static PCWSTR
ProtocolName(
    _In_ LONG Protocol,
    _Out_writes_z_(Capacity) PWSTR Value,
    _In_ size_t Capacity)
{
    if (Protocol == NET_FW_IP_PROTOCOL_ANY)
        return Text(IDS_ANY);
    if (Protocol == NET_FW_IP_PROTOCOL_TCP)
        return L"TCP";
    if (Protocol == NET_FW_IP_PROTOCOL_UDP)
        return L"UDP";
    if (Protocol == 1)
        return L"ICMPv4";
    if (Protocol == 58)
        return L"ICMPv6";
    _snwprintf(Value, Capacity, L"%ld", Protocol);
    Value[Capacity - 1] = UNICODE_NULL;
    return Value;
}

static LONG
ProtocolNumber(
    _In_ PCWSTR Value)
{
    PWSTR End;
    ULONG Number;

    if (!_wcsicmp(Value, Text(IDS_ANY)))
        return NET_FW_IP_PROTOCOL_ANY;
    if (!_wcsicmp(Value, L"TCP"))
        return NET_FW_IP_PROTOCOL_TCP;
    if (!_wcsicmp(Value, L"UDP"))
        return NET_FW_IP_PROTOCOL_UDP;
    if (!_wcsicmp(Value, L"ICMPv4"))
        return 1;
    if (!_wcsicmp(Value, L"ICMPv6"))
        return 58;
    Number = wcstoul(Value, &End, 10);
    return End != Value && *End == UNICODE_NULL && Number <= NET_FW_IP_PROTOCOL_ANY ? (LONG)Number : -1;
}

static PCWSTR
OrAny(
    _In_ PCWSTR Value)
{
    return Value[0] == UNICODE_NULL || !wcscmp(Value, L"*") ? Text(IDS_ANY) : Value;
}

static void
SetCell(
    _In_ int Item,
    _In_ int Column,
    _In_ PCWSTR Value)
{
    ListView_SetItemText(List, Item, Column, (PWSTR)Value);
}

static void
ShowRule(
    _In_ int Item,
    _In_ const WF_RULE *Rule)
{
    WCHAR Value[64];

    SetCell(Item, 0, Rule->Name);
    ProfileText(Rule->Profiles, Value, ARRAYSIZE(Value));
    SetCell(Item, 1, Value);
    SetCell(Item, 2, Text(Rule->Enabled ? IDS_YES : IDS_NO));
    SetCell(Item, 3, Text(Rule->Action == NET_FW_ACTION_ALLOW ? IDS_ALLOW : IDS_BLOCK));
    SetCell(Item, 4, OrAny(Rule->Program));
    SetCell(Item, 5, ProtocolName(Rule->Protocol, Value, ARRAYSIZE(Value)));
    SetCell(Item, 6, OrAny(Rule->LocalPorts));
    SetCell(Item, 7, OrAny(Rule->RemotePorts));
    SetCell(Item, 8, OrAny(Rule->RemoteAddresses));
}

static void
Refresh(void)
{
    static WF_RULE Data;
    IUnknown *Unknown;
    IEnumVARIANT *Enum;
    VARIANT Item;
    ULONG Fetched;
    int Index = 0;

    ClearList();
    if (Rules == NULL || FAILED(INetFwRules_get__NewEnum(Rules, &Unknown)))
        return;
    if (SUCCEEDED(IUnknown_QueryInterface(Unknown, &IID_IEnumVARIANT, (void **)&Enum)))
    {
        SendMessageW(List, WM_SETREDRAW, FALSE, 0);
        VariantInit(&Item);
        while (IEnumVARIANT_Next(Enum, 1, &Item, &Fetched) == S_OK)
        {
            INetFwRule *Rule;

            if (V_VT(&Item) == VT_DISPATCH &&
                SUCCEEDED(IDispatch_QueryInterface(V_DISPATCH(&Item), &IID_INetFwRule, (void **)&Rule)))
            {
                LVITEMW Entry = { LVIF_PARAM | LVIF_TEXT };
                int Row = -1;

                if (SUCCEEDED(WfReadRule(Rule, &Data)) && Data.Direction == Direction)
                {
                    Entry.iItem = Index;
                    Entry.pszText = Data.Name;
                    Entry.lParam = (LPARAM)Rule;
                    Row = ListView_InsertItem(List, &Entry);
                }
                if (Row >= 0)
                {
                    ShowRule(Row, &Data);
                    Index++;
                }
                else
                {
                    INetFwRule_Release(Rule);
                }
            }
            VariantClear(&Item);
        }
        SendMessageW(List, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(List, NULL, TRUE);
        IEnumVARIANT_Release(Enum);
    }
    IUnknown_Release(Unknown);
}

static void
ReadDialog(
    _In_ HWND Dialog,
    _Inout_ WF_RULE *Rule)
{
    WCHAR Protocol[32];
    LONG Profiles = 0;

    GetDlgItemTextW(Dialog, IDC_NAME, Rule->Name, ARRAYSIZE(Rule->Name));
    GetDlgItemTextW(Dialog, IDC_DESCRIPTION, Rule->Description, ARRAYSIZE(Rule->Description));
    GetDlgItemTextW(Dialog, IDC_PROGRAM, Rule->Program, ARRAYSIZE(Rule->Program));
    GetDlgItemTextW(Dialog, IDC_LPORTS, Rule->LocalPorts, ARRAYSIZE(Rule->LocalPorts));
    GetDlgItemTextW(Dialog, IDC_RPORTS, Rule->RemotePorts, ARRAYSIZE(Rule->RemotePorts));
    GetDlgItemTextW(Dialog, IDC_LADDRESSES, Rule->LocalAddresses, ARRAYSIZE(Rule->LocalAddresses));
    GetDlgItemTextW(Dialog, IDC_RADDRESSES, Rule->RemoteAddresses, ARRAYSIZE(Rule->RemoteAddresses));
    GetDlgItemTextW(Dialog, IDC_PROTOCOL, Protocol, ARRAYSIZE(Protocol));
    Rule->Protocol = ProtocolNumber(Protocol);
    Rule->Enabled = IsDlgButtonChecked(Dialog, IDC_ENABLED) == BST_CHECKED;
    Rule->Action = IsDlgButtonChecked(Dialog, IDC_BLOCK) == BST_CHECKED ? NET_FW_ACTION_BLOCK : NET_FW_ACTION_ALLOW;
    if (IsDlgButtonChecked(Dialog, IDC_DOMAIN))
        Profiles |= NET_FW_PROFILE2_DOMAIN;
    if (IsDlgButtonChecked(Dialog, IDC_PRIVATE))
        Profiles |= NET_FW_PROFILE2_PRIVATE;
    if (IsDlgButtonChecked(Dialog, IDC_PUBLIC))
        Profiles |= NET_FW_PROFILE2_PUBLIC;
    if (Profiles == ALL_PROFILES)
        Profiles = NET_FW_PROFILE2_ALL;
    if (Profiles != (Rule->Profiles & ALL_PROFILES) || Profiles == 0)
        Rule->Profiles = Profiles;
}

static void
FillDialog(
    _In_ HWND Dialog,
    _In_ const WF_RULE *Rule)
{
    static const LONG Protocols[] = { NET_FW_IP_PROTOCOL_ANY, NET_FW_IP_PROTOCOL_TCP, NET_FW_IP_PROTOCOL_UDP, 1, 58 };
    WCHAR Value[32];
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Protocols); Index++)
        SendDlgItemMessageW(Dialog, IDC_PROTOCOL, CB_ADDSTRING, 0,
                            (LPARAM)ProtocolName(Protocols[Index], Value, ARRAYSIZE(Value)));
    SetDlgItemTextW(Dialog, IDC_PROTOCOL, ProtocolName(Rule->Protocol, Value, ARRAYSIZE(Value)));
    SetDlgItemTextW(Dialog, IDC_NAME, Rule->Name);
    SetDlgItemTextW(Dialog, IDC_DESCRIPTION, Rule->Description);
    SetDlgItemTextW(Dialog, IDC_PROGRAM, Rule->Program);
    SetDlgItemTextW(Dialog, IDC_LPORTS, Rule->LocalPorts);
    SetDlgItemTextW(Dialog, IDC_RPORTS, Rule->RemotePorts);
    SetDlgItemTextW(Dialog, IDC_LADDRESSES, Rule->LocalAddresses);
    SetDlgItemTextW(Dialog, IDC_RADDRESSES, Rule->RemoteAddresses);
    CheckDlgButton(Dialog, IDC_ENABLED, Rule->Enabled);
    CheckRadioButton(Dialog, IDC_ALLOW, IDC_BLOCK, Rule->Action == NET_FW_ACTION_BLOCK ? IDC_BLOCK : IDC_ALLOW);
    CheckDlgButton(Dialog, IDC_DOMAIN, (Rule->Profiles & NET_FW_PROFILE2_DOMAIN) != 0);
    CheckDlgButton(Dialog, IDC_PRIVATE, (Rule->Profiles & NET_FW_PROFILE2_PRIVATE) != 0);
    CheckDlgButton(Dialog, IDC_PUBLIC, (Rule->Profiles & NET_FW_PROFILE2_PUBLIC) != 0);
}

static HRESULT
SaveRule(
    _In_opt_ INetFwRule *Existing,
    _In_ const WF_RULE *Old,
    _In_ const WF_RULE *New)
{
    INetFwRule *Rule;
    HRESULT Result;

    if (Existing != NULL)
        return WfChangeRule(Existing, Old, New);
    Result = CoCreateInstance(&CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwRule, (void **)&Rule);
    if (FAILED(Result))
        return Result;
    Result = WfWriteRule(Rule, Old, New);
    if (SUCCEEDED(Result))
        Result = INetFwRules_Add(Rules, Rule);
    INetFwRule_Release(Rule);
    return Result;
}

static INT_PTR CALLBACK
RuleProc(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    static INetFwRule *Existing;
    static WF_RULE Old, New;
    HRESULT Result;

    switch (Message)
    {
        case WM_INITDIALOG:
            Existing = (INetFwRule *)LParam;
            if (Existing != NULL)
            {
                WfReadRule(Existing, &Old);
                FillDialog(Dialog, &Old);
            }
            else
            {
                INetFwRule *Fresh;

                ZeroMemory(&Old, sizeof(Old));
                if (SUCCEEDED(CoCreateInstance(&CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwRule,
                                               (void **)&Fresh)))
                {
                    WfReadRule(Fresh, &Old);
                    INetFwRule_Release(Fresh);
                }
                New = Old;
                New.Enabled = TRUE;
                New.Action = NET_FW_ACTION_ALLOW;
                New.Profiles = NET_FW_PROFILE2_ALL;
                FillDialog(Dialog, &New);
            }
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(WParam) == IDCANCEL)
            {
                EndDialog(Dialog, IDCANCEL);
                return TRUE;
            }
            if (LOWORD(WParam) != IDOK)
                break;
            New = Old;
            if (Existing == NULL)
                New.Direction = Direction;
            ReadDialog(Dialog, &New);
            if (New.Name[0] == UNICODE_NULL)
            {
                MessageBoxW(Dialog, Text(IDS_NEEDNAME), Text(IDS_TITLE), MB_ICONWARNING);
                return TRUE;
            }
            Result = New.Protocol < 0 || New.Profiles == 0 ? E_INVALIDARG : SaveRule(Existing, &Old, &New);
            if (FAILED(Result))
            {
                ReportFailure(Dialog, Result);
                return TRUE;
            }
            EndDialog(Dialog, IDOK);
            return TRUE;
    }
    return FALSE;
}

static const PCWSTR ProfileKeys[] = { L"DomainProfile", L"StandardProfile", L"PublicProfile" };
static const NET_FW_PROFILE_TYPE2 ProfileTypes[] =
{
    NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC
};

typedef struct _WF_PROFILE
{
    BOOL State;
    BOOL Inbound;
    BOOL BlockAll;
    BOOL Outbound;
    BOOL Notify;
    BOOL LogDropped;
    BOOL LogAllowed;
    DWORD LogSize;
    WCHAR LogPath[MAX_PATH];
} WF_PROFILE;

static DWORD
ReadLogNumber(
    _In_ PCWSTR Key,
    _In_ PCWSTR Name,
    _In_ DWORD Default)
{
    DWORD Value, Size = sizeof(Value);

    return RegGetValueW(HKEY_LOCAL_MACHINE, Key, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size) == ERROR_SUCCESS
               ? Value : Default;
}

static void
LogKey(
    _In_ int Profile,
    _Out_writes_z_(MAX_PATH) PWSTR Key)
{
    _snwprintf(Key, MAX_PATH, POLICY_KEY L"%s\\Logging", ProfileKeys[Profile]);
    Key[MAX_PATH - 1] = UNICODE_NULL;
}

static void
LoadProfile(
    _In_ int Profile,
    _Out_ WF_PROFILE *Data)
{
    VARIANT_BOOL State = VARIANT_FALSE, BlockAll = VARIANT_FALSE, NoNotify = VARIANT_FALSE;
    NET_FW_ACTION Inbound = NET_FW_ACTION_BLOCK, Outbound = NET_FW_ACTION_ALLOW;
    WCHAR Key[MAX_PATH];
    DWORD Size = sizeof(Data->LogPath);

    INetFwPolicy2_get_FirewallEnabled(Policy, ProfileTypes[Profile], &State);
    INetFwPolicy2_get_DefaultInboundAction(Policy, ProfileTypes[Profile], &Inbound);
    INetFwPolicy2_get_DefaultOutboundAction(Policy, ProfileTypes[Profile], &Outbound);
    INetFwPolicy2_get_BlockAllInboundTraffic(Policy, ProfileTypes[Profile], &BlockAll);
    INetFwPolicy2_get_NotificationsDisabled(Policy, ProfileTypes[Profile], &NoNotify);
    Data->State = State != VARIANT_FALSE;
    Data->Inbound = Inbound == NET_FW_ACTION_BLOCK;
    Data->Outbound = Outbound == NET_FW_ACTION_BLOCK;
    Data->BlockAll = BlockAll != VARIANT_FALSE;
    Data->Notify = NoNotify == VARIANT_FALSE;

    LogKey(Profile, Key);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"LogFilePath", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                     NULL, Data->LogPath, &Size) != ERROR_SUCCESS)
        lstrcpyW(Data->LogPath, L"%systemroot%\\system32\\LogFiles\\Firewall\\pfirewall.log");
    Data->LogDropped = ReadLogNumber(Key, L"LogDroppedPackets", 0) != 0;
    Data->LogAllowed = ReadLogNumber(Key, L"LogSuccessfulConnections", 0) != 0;
    Data->LogSize = ReadLogNumber(Key, L"LogFileSize", 4096);
}

static void
ShowProfile(
    _In_ HWND Dialog,
    _In_ const WF_PROFILE *Data)
{
    CheckDlgButton(Dialog, IDC_STATE, Data->State);
    CheckDlgButton(Dialog, IDC_INBOUND, Data->Inbound);
    CheckDlgButton(Dialog, IDC_OUTBOUND, Data->Outbound);
    CheckDlgButton(Dialog, IDC_BLOCKALL, Data->BlockAll);
    CheckDlgButton(Dialog, IDC_NOTIFY, Data->Notify);
    CheckDlgButton(Dialog, IDC_LOGDROPPED, Data->LogDropped);
    CheckDlgButton(Dialog, IDC_LOGALLOWED, Data->LogAllowed);
    SetDlgItemTextW(Dialog, IDC_LOGPATH, Data->LogPath);
    SetDlgItemInt(Dialog, IDC_LOGSIZE, Data->LogSize, FALSE);
}

static void
StoreProfile(
    _In_ HWND Dialog,
    _Out_ WF_PROFILE *Data)
{
    BOOL Valid;

    Data->State = IsDlgButtonChecked(Dialog, IDC_STATE) == BST_CHECKED;
    Data->Inbound = IsDlgButtonChecked(Dialog, IDC_INBOUND) == BST_CHECKED;
    Data->Outbound = IsDlgButtonChecked(Dialog, IDC_OUTBOUND) == BST_CHECKED;
    Data->BlockAll = IsDlgButtonChecked(Dialog, IDC_BLOCKALL) == BST_CHECKED;
    Data->Notify = IsDlgButtonChecked(Dialog, IDC_NOTIFY) == BST_CHECKED;
    Data->LogDropped = IsDlgButtonChecked(Dialog, IDC_LOGDROPPED) == BST_CHECKED;
    Data->LogAllowed = IsDlgButtonChecked(Dialog, IDC_LOGALLOWED) == BST_CHECKED;
    Data->LogSize = GetDlgItemInt(Dialog, IDC_LOGSIZE, &Valid, FALSE);
    if (!Valid)
        Data->LogSize = 0;
    GetDlgItemTextW(Dialog, IDC_LOGPATH, Data->LogPath, ARRAYSIZE(Data->LogPath));
}

static HRESULT
SaveProfile(
    _In_ int Profile,
    _In_ const WF_PROFILE *Old,
    _In_ const WF_PROFILE *New)
{
    NET_FW_PROFILE_TYPE2 Type = ProfileTypes[Profile];
    HRESULT Result = S_OK;
    DWORD Dropped = New->LogDropped, Allowed = New->LogAllowed;
    WCHAR Key[MAX_PATH];
    LONG Error = ERROR_SUCCESS;

    if (Old->State != New->State)
        Result = INetFwPolicy2_put_FirewallEnabled(Policy, Type, New->State ? VARIANT_TRUE : VARIANT_FALSE);
    if (SUCCEEDED(Result) && Old->Inbound != New->Inbound)
        Result = INetFwPolicy2_put_DefaultInboundAction(Policy, Type, New->Inbound ? NET_FW_ACTION_BLOCK
                                                                                   : NET_FW_ACTION_ALLOW);
    if (SUCCEEDED(Result) && Old->Outbound != New->Outbound)
        Result = INetFwPolicy2_put_DefaultOutboundAction(Policy, Type, New->Outbound ? NET_FW_ACTION_BLOCK
                                                                                     : NET_FW_ACTION_ALLOW);
    if (SUCCEEDED(Result) && Old->BlockAll != New->BlockAll)
        Result = INetFwPolicy2_put_BlockAllInboundTraffic(Policy, Type, New->BlockAll ? VARIANT_TRUE : VARIANT_FALSE);
    if (SUCCEEDED(Result) && Old->Notify != New->Notify)
        Result = INetFwPolicy2_put_NotificationsDisabled(Policy, Type, New->Notify ? VARIANT_FALSE : VARIANT_TRUE);
    if (FAILED(Result))
        return Result;

    LogKey(Profile, Key);
    if (Old->LogDropped != New->LogDropped)
        Error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, L"LogDroppedPackets", REG_DWORD, &Dropped, sizeof(Dropped));
    if (Error == ERROR_SUCCESS && Old->LogAllowed != New->LogAllowed)
        Error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, L"LogSuccessfulConnections", REG_DWORD, &Allowed,
                                sizeof(Allowed));
    if (Error == ERROR_SUCCESS && Old->LogSize != New->LogSize)
        Error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, L"LogFileSize", REG_DWORD, &New->LogSize,
                                sizeof(New->LogSize));
    if (Error == ERROR_SUCCESS && wcscmp(Old->LogPath, New->LogPath) != 0)
        Error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, L"LogFilePath", REG_EXPAND_SZ, New->LogPath,
                                (DWORD)(wcslen(New->LogPath) + 1) * sizeof(WCHAR));
    return HRESULT_FROM_WIN32(Error);
}

static INT_PTR CALLBACK
ProfilesProc(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    static WF_PROFILE Old[ARRAYSIZE(ProfileTypes)], New[ARRAYSIZE(ProfileTypes)];
    static int Profile;
    HRESULT Result = S_OK;
    int Index;

    UNREFERENCED_PARAMETER(LParam);

    switch (Message)
    {
        case WM_INITDIALOG:
            for (Index = 0; Index < ARRAYSIZE(ProfileTypes); Index++)
            {
                SendDlgItemMessageW(Dialog, IDC_PROFILE, CB_ADDSTRING, 0, (LPARAM)Text(IDS_DOMAIN + Index));
                LoadProfile(Index, &Old[Index]);
                New[Index] = Old[Index];
            }
            Profile = 1;
            SendDlgItemMessageW(Dialog, IDC_PROFILE, CB_SETCURSEL, Profile, 0);
            ShowProfile(Dialog, &New[Profile]);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(WParam) == IDC_PROFILE && HIWORD(WParam) == CBN_SELCHANGE)
            {
                StoreProfile(Dialog, &New[Profile]);
                Profile = (int)SendDlgItemMessageW(Dialog, IDC_PROFILE, CB_GETCURSEL, 0, 0);
                ShowProfile(Dialog, &New[Profile]);
                return TRUE;
            }
            if (LOWORD(WParam) == IDCANCEL)
            {
                EndDialog(Dialog, IDCANCEL);
                return TRUE;
            }
            if (LOWORD(WParam) == IDOK)
            {
                StoreProfile(Dialog, &New[Profile]);
                for (Index = 0; Index < ARRAYSIZE(ProfileTypes); Index++)
                {
                    if (New[Index].LogSize < 1 || New[Index].LogSize > 32767 || New[Index].LogPath[0] == UNICODE_NULL)
                        Result = E_INVALIDARG;
                }
                for (Index = 0; Index < ARRAYSIZE(ProfileTypes) && SUCCEEDED(Result); Index++)
                    Result = SaveProfile(Index, &Old[Index], &New[Index]);
                if (FAILED(Result))
                    ReportFailure(Dialog, Result);
                else
                    EndDialog(Dialog, IDOK);
                return TRUE;
            }
            break;
    }
    return FALSE;
}

static void
DeleteRule(
    _In_ HWND Window,
    _In_ INetFwRule *Rule)
{
    WCHAR Message[400];
    BSTR Name = NULL;
    HRESULT Result;

    Result = INetFwRule_get_Name(Rule, &Name);
    if (FAILED(Result) || Name == NULL)
        return;
    _snwprintf(Message, ARRAYSIZE(Message), Text(IDS_CONFIRM), Name);
    Message[ARRAYSIZE(Message) - 1] = UNICODE_NULL;
    SysFreeString(Name);
    if (MessageBoxW(Window, Message, Text(IDS_TITLE), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    Result = WfRemoveRule(Rules, Rule);
    if (FAILED(Result))
        ReportFailure(Window, Result);
}

static void
Command(
    _In_ HWND Window,
    _In_ UINT Id)
{
    int Item = ListView_GetNextItem(List, -1, LVNI_SELECTED);
    INetFwRule *Rule = ItemRule(Item);
    HRESULT Result;

    switch (Id)
    {
        case ID_NEW:
            if (DialogBoxParamW(Instance, MAKEINTRESOURCEW(IDD_RULE), Window, RuleProc, 0) == IDOK)
                Refresh();
            break;
        case ID_PROPERTIES:
            if (Rule != NULL &&
                DialogBoxParamW(Instance, MAKEINTRESOURCEW(IDD_RULE), Window, RuleProc, (LPARAM)Rule) == IDOK)
                Refresh();
            break;
        case ID_ENABLE:
        case ID_DISABLE:
            if (Rule == NULL)
                break;
            Result = INetFwRule_put_Enabled(Rule, Id == ID_ENABLE ? VARIANT_TRUE : VARIANT_FALSE);
            if (FAILED(Result))
                ReportFailure(Window, Result);
            Refresh();
            break;
        case ID_DELETE:
            if (Rule != NULL)
            {
                DeleteRule(Window, Rule);
                Refresh();
            }
            break;
        case ID_PROFILES:
            DialogBoxParamW(Instance, MAKEINTRESOURCEW(IDD_PROFILES), Window, ProfilesProc, 0);
            break;
        case ID_REFRESH:
            Refresh();
            break;
        case ID_EXIT:
            DestroyWindow(Window);
            break;
    }
}

static void
CreateViews(
    _In_ HWND Window)
{
    static const int Widths[] = { 210, 100, 60, 60, 150, 70, 75, 80, 120 };
    TVINSERTSTRUCTW Node = { TVI_ROOT, TVI_LAST };
    HTREEITEM Inbound;
    HFONT Font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    UINT Index;

    Scope = CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, NULL,
                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_SHOWSELALWAYS | TVS_FULLROWSELECT,
                            0, 0, 0, 0, Window, (HMENU)ID_SCOPE, Instance, NULL);
    List = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, NULL,
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                           0, 0, 0, 0, Window, (HMENU)ID_LIST, Instance, NULL);
    ListView_SetExtendedListViewStyle(List, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SendMessageW(Scope, WM_SETFONT, (WPARAM)Font, FALSE);
    SendMessageW(List, WM_SETFONT, (WPARAM)Font, FALSE);

    for (Index = 0; Index < ARRAYSIZE(Widths); Index++)
    {
        LVCOLUMNW Column = { LVCF_TEXT | LVCF_WIDTH };

        Column.cx = Widths[Index];
        Column.pszText = (PWSTR)Text(IDS_COL_NAME + Index);
        ListView_InsertColumn(List, Index, &Column);
    }

    Node.item.mask = TVIF_TEXT | TVIF_PARAM;
    Node.item.pszText = (PWSTR)Text(IDS_INBOUND);
    Node.item.lParam = NET_FW_RULE_DIR_IN;
    Inbound = TreeView_InsertItem(Scope, &Node);
    Node.item.pszText = (PWSTR)Text(IDS_OUTBOUND);
    Node.item.lParam = NET_FW_RULE_DIR_OUT;
    TreeView_InsertItem(Scope, &Node);
    TreeView_SelectItem(Scope, Inbound);
}

static LRESULT CALLBACK
WindowProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    switch (Message)
    {
        case WM_CREATE:
            CreateViews(Window);
            return 0;

        case WM_SIZE:
            MoveWindow(Scope, 0, 0, 170, HIWORD(LParam), TRUE);
            MoveWindow(List, 172, 0, max((int)LOWORD(LParam) - 172, 0), HIWORD(LParam), TRUE);
            return 0;

        case WM_SETFOCUS:
            SetFocus(List);
            return 0;

        case WM_COMMAND:
            Command(Window, LOWORD(WParam));
            return 0;

        case WM_NOTIFY:
        {
            const NMHDR *Header = (const NMHDR *)LParam;

            if (Header->idFrom == ID_SCOPE && Header->code == TVN_SELCHANGEDW)
            {
                Direction = (NET_FW_RULE_DIRECTION)((const NMTREEVIEWW *)LParam)->itemNew.lParam;
                Refresh();
            }
            else if (Header->idFrom == ID_LIST && Header->code == NM_DBLCLK)
            {
                Command(Window, ID_PROPERTIES);
            }
            return 0;
        }

        case WM_DESTROY:
            ClearList();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

int WINAPI
wWinMain(
    _In_ HINSTANCE Current,
    _In_opt_ HINSTANCE Previous,
    _In_ PWSTR CommandLine,
    _In_ int Show)
{
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES };
    WNDCLASSEXW Class = { sizeof(Class) };
    HACCEL Accelerators;
    HRESULT Result;
    HWND Window;
    MSG Message;

    UNREFERENCED_PARAMETER(Previous);
    UNREFERENCED_PARAMETER(CommandLine);

    Instance = Current;
    InitCommonControlsEx(&Controls);
    Result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (FAILED(Result))
        return 1;
    Result = CoCreateInstance(&CLSID_NetFwPolicy2, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwPolicy2, (void **)&Policy);
    if (SUCCEEDED(Result))
        Result = INetFwPolicy2_get_Rules(Policy, &Rules);
    if (FAILED(Result))
    {
        ReportFailure(NULL, Result);
        return 1;
    }

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = Instance;
    Class.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_ARROW);
    Class.hIcon = LoadIconW(NULL, (PCWSTR)IDI_SHIELD);
    Class.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    Class.lpszMenuName = MAKEINTRESOURCEW(IDM_MAIN);
    Class.lpszClassName = L"LiberNTFirewallConsole";
    RegisterClassExW(&Class);
    Window = CreateWindowExW(0, Class.lpszClassName, Text(IDS_TITLE), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, 1100, 650, NULL, NULL, Instance, NULL);
    if (Window == NULL)
        return 1;
    ShowWindow(Window, Show);
    Accelerators = LoadAcceleratorsW(Instance, MAKEINTRESOURCEW(IDM_MAIN));
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
    {
        if (!TranslateAcceleratorW(Window, Accelerators, &Message) && !IsDialogMessageW(Window, &Message))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }

    INetFwRules_Release(Rules);
    INetFwPolicy2_Release(Policy);
    CoUninitialize();
    return 0;
}
