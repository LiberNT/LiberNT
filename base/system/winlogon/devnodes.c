/*
 * PROJECT:     LiberNT Winlogon
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Delivery of the device tree changes of the Plug and Play manager to the windows of the session
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winlogon.h"
#include <dbt.h>
#include <plugplay_c.h>

static
plugplay_rpc_handle
ConnectDeviceEvents(VOID)
{
    WCHAR Endpoint[] = L"\\pipe\\wine_plugplay";
    WCHAR Protseq[] = L"ncacn_np";
    plugplay_rpc_handle Listener = NULL;
    RPC_WSTR Binding;

    if (RpcStringBindingComposeW(NULL, Protseq, NULL, Endpoint, NULL, &Binding) != RPC_S_OK)
        return NULL;
    if (RpcBindingFromStringBindingW(Binding, &plugplay_binding_handle) != RPC_S_OK)
    {
        RpcStringFreeW(&Binding);
        return NULL;
    }
    RpcStringFreeW(&Binding);

    RpcTryExcept
    {
        Listener = plugplay_register_listener();
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Listener = NULL;
    }
    RpcEndExcept;

    if (Listener == NULL)
        RpcBindingFree(&plugplay_binding_handle);
    return Listener;
}

static
VOID
AnswerDeviceQuery(
    _In_ plugplay_rpc_handle Listener)
{
    RpcTryExcept
    {
        plugplay_answer_event(Listener, TRUE);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    RpcEndExcept;
}

static
DWORD
WINAPI
DeviceEventThread(
    _In_ LPVOID Parameter)
{
    HANDLE AutoStart = OpenEventW(SYNCHRONIZE, FALSE, L"SC_AutoStartComplete");
    plugplay_rpc_handle Listener;
    BOOL Connected = TRUE;

    UNREFERENCED_PARAMETER(Parameter);

    if (AutoStart != NULL)
    {
        WaitForSingleObject(AutoStart, INFINITE);
        CloseHandle(AutoStart);
    }
    Listener = ConnectDeviceEvents();
    if (Listener == NULL)
    {
        ERR("WL: No device events from the Plug and Play manager\n");
        return 0;
    }

    while (Connected)
    {
        WCHAR *Path = NULL;
        BYTE *Data = NULL;
        unsigned int Size = 0;
        DWORD Code = 0;

        RpcTryExcept
        {
            Code = plugplay_get_event(Listener, &Path, &Data, &Size);
        }
        RpcExcept(EXCEPTION_EXECUTE_HANDLER)
        {
            Connected = FALSE;
        }
        RpcEndExcept;

        if (Connected && Code == DBT_DEVICEQUERYREMOVE)
        {
            AnswerDeviceQuery(Listener);
        }
        else if (Connected && Code == DBT_DEVNODES_CHANGED)
        {
            DWORD Recipients = BSM_ALLDESKTOPS | BSM_APPLICATIONS;

            BroadcastSystemMessageExW(BSF_SENDNOTIFYMESSAGE | BSF_FORCEIFHUNG | BSF_NOHANG, &Recipients, WM_DEVICECHANGE,
                                      DBT_DEVNODES_CHANGED, 0, NULL);
        }
        MIDL_user_free(Path);
        MIDL_user_free(Data);
    }

    RpcBindingFree(&plugplay_binding_handle);
    return 0;
}

VOID
StartDeviceEventDelivery(VOID)
{
    HANDLE Thread = CreateThread(NULL, 0, DeviceEventThread, NULL, 0, NULL);

    if (Thread == NULL)
        ERR("WL: Cannot start the device event thread (%lu)\n", GetLastError());
    else
        CloseHandle(Thread);
}
