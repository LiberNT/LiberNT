/*
 * PROJECT:     LiberNT Wireless LAN API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     The calls that the wireless LAN service answers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wlansvc_c.h>
#include "wlanapi_local.h"

#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(wlanapi);

/* Sets Result to what the service answers, or to the reason why the call did not reach it */
#define ASK_SERVICE(Result, Call)                                   \
    RpcTryExcept                                                    \
    {                                                               \
        (Result) = (Call);                                          \
    }                                                               \
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)                            \
    {                                                               \
        (Result) = WlanRpcStatusToWinError(RpcExceptionCode());     \
    }                                                               \
    RpcEndExcept

static const struct
{
    RPC_STATUS Status;
    DWORD Error;
} RpcErrors[] =
{
    /* The client handle is a context handle of the service */
    { RPC_X_SS_IN_NULL_CONTEXT, ERROR_INVALID_HANDLE },
    { RPC_S_INVALID_BINDING, ERROR_INVALID_HANDLE },
    { RPC_X_NULL_REF_POINTER, ERROR_INVALID_ADDRESS },
    { RPC_X_BYTE_COUNT_TOO_SMALL, ERROR_INVALID_PARAMETER },
    { RPC_X_ENUM_VALUE_OUT_OF_RANGE, ERROR_INVALID_PARAMETER },
};

DWORD
WlanRpcStatusToWinError(RPC_STATUS Status)
{
    UINT i;

    for (i = 0; i < ARRAYSIZE(RpcErrors); i++)
    {
        if (RpcErrors[i].Status == Status)
            return RpcErrors[i].Error;
    }
    return Status;
}

/* The RPC runtime calls the next four routines, whose names it takes from the interface definition */

handle_t __RPC_USER
WLANSVC_HANDLE_bind(WLANSVC_HANDLE Machine)
{
    RPC_WSTR Text = NULL;
    handle_t Service = NULL;
    RPC_STATUS Status;

    Status = RpcStringBindingComposeW(NULL, L"ncalrpc", Machine, L"wlansvc", NULL, &Text);
    if (Status == RPC_S_OK)
    {
        Status = RpcBindingFromStringBindingW(Text, &Service);
        RpcStringFreeW(&Text);
    }

    if (Status != RPC_S_OK)
        ERR("No binding to the wireless LAN service, error %lu\n", (ULONG)Status);
    return Service;
}

void __RPC_USER
WLANSVC_HANDLE_unbind(WLANSVC_HANDLE Machine, handle_t Service)
{
    RpcBindingFree(&Service);
}

void __RPC_FAR * __RPC_USER
midl_user_allocate(SIZE_T Size)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
}

void __RPC_USER
midl_user_free(void __RPC_FAR *Memory)
{
    HeapFree(GetProcessHeap(), 0, Memory);
}

/* Answers of the service go to the caller as they are, so both come from the same heap as the routines above */

PVOID WINAPI
WlanAllocateMemory(_In_ DWORD Size)
{
    return HeapAlloc(GetProcessHeap(), 0, Size);
}

VOID WINAPI
WlanFreeMemory(_In_ PVOID Memory)
{
    HeapFree(GetProcessHeap(), 0, Memory);
}

DWORD WINAPI
WlanOpenHandle(_In_ DWORD ClientVersion, PVOID Reserved, _Out_ DWORD *Version, _Out_ HANDLE *Client)
{
    WCHAR Machine[] = L"localhost";
    DWORD Error;

    if (Reserved || !Version || !Client)
        return ERROR_INVALID_PARAMETER;

    ASK_SERVICE(Error, _RpcOpenHandle(Machine, ClientVersion, Version, (WLANSVC_RPC_HANDLE)Client));
    return Error;
}

DWORD WINAPI
WlanCloseHandle(_In_ HANDLE Client, PVOID Reserved)
{
    DWORD Error;

    if (Reserved || !Client)
        return ERROR_INVALID_PARAMETER;

    /* The thread waits in a call that uses the handle */
    WlanStopNotificationThread(Client);

    ASK_SERVICE(Error, _RpcCloseHandle(&Client));
    return Error;
}

DWORD WINAPI
WlanEnumInterfaces(_In_ HANDLE Client, PVOID Reserved, _Out_ PWLAN_INTERFACE_INFO_LIST *List)
{
    DWORD Error;

    if (Reserved || !Client || !List)
        return ERROR_INVALID_PARAMETER;

    *List = NULL;
    ASK_SERVICE(Error, _RpcEnumInterfaces(Client, List));
    return Error;
}

DWORD WINAPI
WlanGetInterfaceCapability(_In_ HANDLE Client, _In_ const GUID *Interface, PVOID Reserved,
                           _Out_ PWLAN_INTERFACE_CAPABILITY *Capability)
{
    DWORD Error;

    if (Reserved || !Client || !Interface || !Capability)
        return ERROR_INVALID_PARAMETER;

    *Capability = NULL;
    ASK_SERVICE(Error, _RpcGetInterfaceCapability(Client, Interface, Capability));
    return Error;
}

DWORD WINAPI
WlanQueryInterface(_In_ HANDLE Client, _In_ const GUID *Interface, _In_ WLAN_INTF_OPCODE What, PVOID Reserved,
                   _Out_ PDWORD Size, _Out_ PVOID *Data, _Out_opt_ WLAN_OPCODE_VALUE_TYPE *Origin)
{
    LPBYTE Answer = NULL;
    DWORD AnswerSize = 0, AnswerOrigin = 0, Error;

    if (Reserved || !Client || !Interface || !Size || !Data)
        return ERROR_INVALID_PARAMETER;

    *Size = 0;
    *Data = NULL;
    ASK_SERVICE(Error, _RpcQueryInterface(Client, Interface, What, &AnswerSize, &Answer, &AnswerOrigin));
    if (Error != ERROR_SUCCESS)
    {
        WlanFreeMemory(Answer);
        return Error;
    }

    *Size = AnswerSize;
    *Data = Answer;
    if (Origin)
        *Origin = AnswerOrigin;
    return ERROR_SUCCESS;
}

DWORD WINAPI
WlanSetInterface(_In_ HANDLE Client, _In_ const GUID *Interface, _In_ WLAN_INTF_OPCODE What, _In_ DWORD Size,
                 _In_ const VOID *Data, PVOID Reserved)
{
    DWORD Error;

    if (Reserved || !Client || !Interface || !Data || !Size)
        return ERROR_INVALID_PARAMETER;

    ASK_SERVICE(Error, _RpcSetInterface(Client, Interface, What, Size, (LPBYTE)Data));
    return Error;
}

DWORD WINAPI
WlanScan(_In_ HANDLE Client, _In_ const GUID *Interface, _In_opt_ PDOT11_SSID Ssid, _In_opt_ PWLAN_RAW_DATA Elements,
         PVOID Reserved)
{
    DWORD Error;

    if (Reserved || !Client || !Interface)
        return ERROR_INVALID_PARAMETER;

    ASK_SERVICE(Error, _RpcScan(Client, Interface, Ssid, Elements));
    return Error;
}

DWORD WINAPI
WlanGetNetworkBssList(_In_ HANDLE Client, _In_ const GUID *Interface, _In_opt_ const PDOT11_SSID Ssid,
                      _In_ DOT11_BSS_TYPE Type, _In_ BOOL Secured, PVOID Reserved, _Out_ PWLAN_BSS_LIST *List)
{
    LPBYTE Answer = NULL;
    DWORD Size = 0, Error;

    if (Reserved || !Client || !Interface || !List)
        return ERROR_INVALID_PARAMETER;

    *List = NULL;
    ASK_SERVICE(Error, _RpcGetNetworkBssList(Client, Interface, Ssid, (short)Type, !!Secured, &Size, &Answer));
    if (Error == ERROR_SUCCESS)
        *List = (PWLAN_BSS_LIST)Answer;
    else
        WlanFreeMemory(Answer);
    return Error;
}

DWORD WINAPI
WlanGetAvailableNetworkList(_In_ HANDLE Client, _In_ const GUID *Interface, _In_ DWORD Flags, PVOID Reserved,
                            _Out_ PWLAN_AVAILABLE_NETWORK_LIST *List)
{
    DWORD Error;

    if (Reserved || !Client || !Interface || !List)
        return ERROR_INVALID_PARAMETER;

    *List = NULL;
    ASK_SERVICE(Error, _RpcGetAvailableNetworkList(Client, Interface, Flags, List));
    return Error;
}

/* The second version adds fields to the end of each network, which stay zero here */
C_ASSERT(FIELD_OFFSET(WLAN_AVAILABLE_NETWORK, dwReserved) <= sizeof(WLAN_AVAILABLE_NETWORK_V2));

DWORD WINAPI
WlanGetAvailableNetworkList2(_In_ HANDLE Client, _In_ const GUID *Interface, _In_ DWORD Flags, PVOID Reserved,
                             _Out_ PWLAN_AVAILABLE_NETWORK_LIST_V2 *List)
{
    PWLAN_AVAILABLE_NETWORK_LIST First;
    PWLAN_AVAILABLE_NETWORK_LIST_V2 Second = NULL;
    ULONGLONG Size;
    DWORD Error, i;

    if (Reserved || !Client || !Interface || !List)
        return ERROR_INVALID_PARAMETER;

    *List = NULL;
    Error = WlanGetAvailableNetworkList(Client, Interface, Flags, NULL, &First);
    if (Error != ERROR_SUCCESS)
        return Error;

    Size = FIELD_OFFSET(WLAN_AVAILABLE_NETWORK_LIST_V2, Network) +
           (ULONGLONG)max(First->dwNumberOfItems, 1) * sizeof(Second->Network[0]);
    if (Size > MAXDWORD)
        Error = ERROR_ARITHMETIC_OVERFLOW;
    else if (!(Second = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)Size)))
        Error = ERROR_NOT_ENOUGH_MEMORY;

    if (Second)
    {
        Second->dwIndex = First->dwIndex;
        Second->dwNumberOfItems = First->dwNumberOfItems;
        for (i = 0; i < First->dwNumberOfItems; i++)
            CopyMemory(&Second->Network[i], &First->Network[i], FIELD_OFFSET(WLAN_AVAILABLE_NETWORK, dwReserved));
        *List = Second;
    }

    WlanFreeMemory(First);
    return Error;
}

DWORD WINAPI
WlanConnect(_In_ HANDLE Client, _In_ const GUID *Interface, _In_ const PWLAN_CONNECTION_PARAMETERS Parameters,
            PVOID Reserved)
{
    DWORD Error;

    if (Reserved || !Client || !Interface || !Parameters)
        return ERROR_INVALID_PARAMETER;

    ASK_SERVICE(Error, _RpcConnect(Client, Interface, &Parameters));
    return Error;
}

DWORD WINAPI
WlanConnect2(_In_ HANDLE Client, _In_ const GUID *Interface, _In_ const PWLAN_CONNECTION_PARAMETERS_V2 Parameters,
             PVOID Reserved)
{
    WLAN_CONNECTION_PARAMETERS First;

    if (Reserved || !Client || !Interface || !Parameters)
        return ERROR_INVALID_PARAMETER;

    /* TODO: Hotspot 2.0 networks, which the service knows nothing of */
    if (Parameters->pDot11Hessid || Parameters->pDot11AccessNetworkOptions)
        return ERROR_NOT_SUPPORTED;

    First.wlanConnectionMode = Parameters->wlanConnectionMode;
    First.strProfile = Parameters->strProfile;
    First.pDot11Ssid = Parameters->pDot11Ssid;
    First.pDesiredBssidList = Parameters->pDesiredBssidList;
    First.dot11BssType = Parameters->dot11BssType;
    First.dwFlags = Parameters->dwFlags;
    return WlanConnect(Client, Interface, &First, NULL);
}

DWORD WINAPI
WlanDisconnect(_In_ HANDLE Client, _In_ const GUID *Interface, PVOID Reserved)
{
    DWORD Error;

    if (Reserved || !Client || !Interface)
        return ERROR_INVALID_PARAMETER;

    ASK_SERVICE(Error, _RpcDisconnect(Client, Interface));
    return Error;
}

DWORD WINAPI
WlanIhvControl(_In_ HANDLE Client, _In_ const GUID *Interface, _In_ WLAN_IHV_CONTROL_TYPE Type, _In_ DWORD InputSize,
               _In_opt_ PVOID Input, _In_ DWORD OutputSize, _Out_opt_ PVOID Output, _Out_ PDWORD Returned)
{
    /* A buffer of no bytes still needs an address */
    BYTE Nothing = 0;
    DWORD Error;

    if (!Client || !Interface || !Returned || (InputSize && !Input) || (OutputSize && !Output))
        return ERROR_INVALID_PARAMETER;

    *Returned = 0;
    ASK_SERVICE(Error, _RpcIhvControl(Client, Interface, Type, InputSize, Input ? Input : &Nothing, OutputSize,
                                      Output ? Output : &Nothing, Returned));
    return Error;
}

DWORD WINAPI
WlanSetSecuritySettings(_In_ HANDLE Client, _In_ WLAN_SECURABLE_OBJECT Object, _In_ LPCWSTR Sddl)
{
    DWORD Error;

    if (!Client || !Sddl || Object >= WLAN_SECURABLE_OBJECT_COUNT)
        return ERROR_INVALID_PARAMETER;

    ASK_SERVICE(Error, _RpcSetSecuritySettings(Client, Object, Sddl));
    return Error;
}

DWORD WINAPI
WlanGetSecuritySettings(_In_ HANDLE Client, _In_ WLAN_SECURABLE_OBJECT Object,
                        _Out_opt_ WLAN_OPCODE_VALUE_TYPE *Origin, _Out_ LPWSTR *Sddl, _Out_ PDWORD Access)
{
    WLAN_OPCODE_VALUE_TYPE AnswerOrigin = wlan_opcode_value_type_invalid;
    LPWSTR Answer = NULL;
    DWORD Granted = 0, Error;

    if (!Client || !Sddl || !Access || Object >= WLAN_SECURABLE_OBJECT_COUNT)
        return ERROR_INVALID_PARAMETER;

    *Sddl = NULL;
    ASK_SERVICE(Error, _RpcGetSecuritySettings(Client, Object, &AnswerOrigin, &Answer, &Granted));
    if (Error != ERROR_SUCCESS)
    {
        WlanFreeMemory(Answer);
        return Error;
    }

    *Sddl = Answer;
    *Access = Granted;
    if (Origin)
        *Origin = AnswerOrigin;
    return ERROR_SUCCESS;
}

DWORD WINAPI
WlanRegisterNotification(_In_ HANDLE Client, _In_ DWORD Sources, _In_ BOOL IgnoreDuplicates,
                         _In_opt_ WLAN_NOTIFICATION_CALLBACK Callback, _In_opt_ PVOID Context, PVOID Reserved,
                         _Out_opt_ PDWORD PreviousSources)
{
    if (Reserved || !Client)
        return ERROR_INVALID_PARAMETER;

    return WlanRegisterNotificationImpl(Client, Sources, IgnoreDuplicates, Callback, Context, PreviousSources);
}

DWORD WINAPI
WlanReasonCodeToString(_In_ DWORD Reason, _In_ DWORD Length, _Out_ PWCHAR Text, PVOID Reserved)
{
    if (Reserved || !Text || !Length)
        return ERROR_INVALID_PARAMETER;

    /* TODO: Texts for the reason codes; the text is empty until then */
    FIXME("reason %#lx\n", Reason);
    *Text = UNICODE_NULL;
    return ERROR_SUCCESS;
}
