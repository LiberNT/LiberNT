/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the notifications of a background transfer and its cancellation while data is still coming in
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#define COBJMACROS
#include <windef.h>
#include <winbase.h>
#include <winsock2.h>
#include <objbase.h>
#include <stdio.h>
#include <initguid.h>
#include <bits.h>

#define TIMEOUT 30000
#define FILE_SIZE 65536
#define FIRST_PART 16

typedef struct _CALLBACK
{
    IBackgroundCopyCallback IBackgroundCopyCallback_iface;
    LONG References;
    HANDLE Transferred, Error, Modification;
    LONG TransferredCount, ErrorCount;
    HRESULT ErrorCode;
    BG_ERROR_CONTEXT ErrorContext;
} CALLBACK_OBJECT;

static SOCKET ListenSocket = INVALID_SOCKET;
static USHORT Port;
static HANDLE Held, Release, HeldDone;
static IBackgroundCopyManager *Manager;
static WCHAR LocalName[MAX_PATH];

static CALLBACK_OBJECT *FromInterface(IBackgroundCopyCallback *Interface)
{
    return CONTAINING_RECORD(Interface, CALLBACK_OBJECT, IBackgroundCopyCallback_iface);
}

static HRESULT WINAPI Callback_QueryInterface(IBackgroundCopyCallback *Interface, REFIID Iid, void **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IBackgroundCopyCallback))
    {
        *Object = Interface;
        IBackgroundCopyCallback_AddRef(Interface);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Callback_AddRef(IBackgroundCopyCallback *Interface)
{
    return InterlockedIncrement(&FromInterface(Interface)->References);
}

static ULONG WINAPI Callback_Release(IBackgroundCopyCallback *Interface)
{
    return InterlockedDecrement(&FromInterface(Interface)->References);
}

static HRESULT WINAPI Callback_JobTransferred(IBackgroundCopyCallback *Interface, IBackgroundCopyJob *Job)
{
    CALLBACK_OBJECT *Callback = FromInterface(Interface);

    InterlockedIncrement(&Callback->TransferredCount);
    SetEvent(Callback->Transferred);
    return S_OK;
}

static HRESULT WINAPI Callback_JobError(IBackgroundCopyCallback *Interface, IBackgroundCopyJob *Job,
                                        IBackgroundCopyError *Error)
{
    CALLBACK_OBJECT *Callback = FromInterface(Interface);

    IBackgroundCopyError_GetError(Error, &Callback->ErrorContext, &Callback->ErrorCode);
    InterlockedIncrement(&Callback->ErrorCount);
    SetEvent(Callback->Error);
    return S_OK;
}

static HRESULT WINAPI Callback_JobModification(IBackgroundCopyCallback *Interface, IBackgroundCopyJob *Job,
                                               DWORD Reserved)
{
    SetEvent(FromInterface(Interface)->Modification);
    return S_OK;
}

static IBackgroundCopyCallbackVtbl CallbackVtbl =
{
    Callback_QueryInterface,
    Callback_AddRef,
    Callback_Release,
    Callback_JobTransferred,
    Callback_JobError,
    Callback_JobModification
};

static void InitCallback(CALLBACK_OBJECT *Callback)
{
    memset(Callback, 0, sizeof(*Callback));
    Callback->IBackgroundCopyCallback_iface.lpVtbl = &CallbackVtbl;
    Callback->References = 1;
    Callback->Transferred = CreateEventW(NULL, FALSE, FALSE, NULL);
    Callback->Error = CreateEventW(NULL, FALSE, FALSE, NULL);
    Callback->Modification = CreateEventW(NULL, FALSE, FALSE, NULL);
}

static void SetCallback(IBackgroundCopyJob *Job, CALLBACK_OBJECT *Callback, ULONG Flags)
{
    HRESULT Result;

    Result = IBackgroundCopyJob_SetNotifyFlags(Job, Flags);
    ok_hex(Result, S_OK);
    Result = IBackgroundCopyJob_SetNotifyInterface(Job, (IUnknown *)&Callback->IBackgroundCopyCallback_iface);
    ok_hex(Result, S_OK);
}

static void FreeCallback(CALLBACK_OBJECT *Callback)
{
    CoDisconnectObject((IUnknown *)&Callback->IBackgroundCopyCallback_iface, 0);
    CloseHandle(Callback->Transferred);
    CloseHandle(Callback->Error);
    CloseHandle(Callback->Modification);
}

#define WaitCall(Event) WaitCall_(__LINE__, Event, #Event)
static BOOL WaitCall_(int Line, HANDLE Event, const char *Name)
{
    DWORD Index;
    HRESULT Result = CoWaitForMultipleHandles(0, TIMEOUT, 1, &Event, &Index);

    ok_(__FILE__, Line)(Result == S_OK, "%s was not called: 0x%08lx\n", Name, Result);
    return Result == S_OK;
}

static BOOL SendAll(SOCKET Socket, const char *Data, int Size)
{
    int Count;

    for (; Size; Data += Count, Size -= Count)
    {
        if ((Count = send(Socket, Data, Size, 0)) <= 0)
            return FALSE;
    }
    return TRUE;
}

static DWORD WINAPI ConnectionThread(void *Context)
{
    static const char Data[FILE_SIZE];
    SOCKET Socket = (SOCKET)Context;
    char Buffer[2048], Header[256], *Range;
    int Size = 0, Count;
    ULONG First = 0, Last = FILE_SIZE - 1;

    Buffer[0] = 0;
    while (!strstr(Buffer, "\r\n\r\n") && Size < (int)sizeof(Buffer) - 1 &&
           (Count = recv(Socket, Buffer + Size, sizeof(Buffer) - 1 - Size, 0)) > 0)
    {
        Size += Count;
        Buffer[Size] = 0;
    }

    if (strstr(Buffer, " /missing "))
    {
        strcpy(Header, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        SendAll(Socket, Header, strlen(Header));
    }
    else if (Size)
    {
        if ((Range = strstr(Buffer, "\r\nRange: bytes=")) && sscanf(Range + 15, "%lu-%lu", &First, &Last) >= 1)
            sprintf(Header, "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes %lu-%lu/%d\r\n", First, Last, FILE_SIZE);
        else
            strcpy(Header, "HTTP/1.1 200 OK\r\n");
        sprintf(Header + strlen(Header), "Content-Length: %lu\r\nAccept-Ranges: bytes\r\n"
                "Last-Modified: Thu, 01 Jan 2026 00:00:00 GMT\r\nConnection: close\r\n\r\n", Last - First + 1);
        if (SendAll(Socket, Header, strlen(Header)) && strncmp(Buffer, "HEAD ", 5))
        {
            if (strstr(Buffer, " /held "))
            {
                SendAll(Socket, Data, FIRST_PART);
                SetEvent(Held);
                WaitForSingleObject(Release, INFINITE);
                SendAll(Socket, Data, Last - First + 1 - FIRST_PART);
                shutdown(Socket, SD_SEND);
                while (recv(Socket, Buffer, sizeof(Buffer), 0) > 0)
                    ;
                SetEvent(HeldDone);
            }
            else
            {
                SendAll(Socket, Data, Last - First + 1);
            }
        }
    }
    shutdown(Socket, SD_SEND);
    closesocket(Socket);
    return 0;
}

static DWORD WINAPI ServerThread(void *Context)
{
    SOCKET Socket;

    while ((Socket = accept(ListenSocket, NULL, NULL)) != INVALID_SOCKET)
        CloseHandle(CreateThread(NULL, 0, ConnectionThread, (void *)Socket, 0, NULL));
    return 0;
}

static IBackgroundCopyJob *CreateTestJob(PCWSTR Name)
{
    IBackgroundCopyJob *Job = NULL;
    WCHAR Url[64];
    HRESULT Result;
    GUID Id;

    Result = IBackgroundCopyManager_CreateJob(Manager, Name, BG_JOB_TYPE_DOWNLOAD, &Id, &Job);
    ok_hex(Result, S_OK);
    Result = IBackgroundCopyJob_SetPriority(Job, BG_JOB_PRIORITY_FOREGROUND);
    ok_hex(Result, S_OK);
    _snwprintf(Url, ARRAYSIZE(Url), L"http://127.0.0.1:%u/%s", Port, Name);
    DeleteFileW(LocalName);
    Result = IBackgroundCopyJob_AddFile(Job, Url, LocalName);
    ok_hex(Result, S_OK);
    return Job;
}

static void TestModification(void)
{
    CALLBACK_OBJECT Callback, Disabled;
    IBackgroundCopyJob *Job, *DisabledJob;
    HRESULT Result;

    InitCallback(&Callback);
    InitCallback(&Disabled);
    Job = CreateTestJob(L"file");
    DisabledJob = CreateTestJob(L"file");
    SetCallback(DisabledJob, &Disabled, BG_NOTIFY_JOB_MODIFICATION | BG_NOTIFY_DISABLE);
    SetCallback(Job, &Callback, BG_NOTIFY_JOB_MODIFICATION);

    Result = IBackgroundCopyJob_SetDescription(DisabledJob, L"changed");
    ok_hex(Result, S_OK);
    Result = IBackgroundCopyJob_SetDescription(Job, L"changed");
    ok_hex(Result, S_OK);
    WaitCall(Callback.Modification);
    ok_dec(WaitForSingleObject(Disabled.Modification, 0), WAIT_TIMEOUT);

    IBackgroundCopyJob_Cancel(Job);
    IBackgroundCopyJob_Cancel(DisabledJob);
    IBackgroundCopyJob_Release(Job);
    IBackgroundCopyJob_Release(DisabledJob);
    FreeCallback(&Callback);
    FreeCallback(&Disabled);
}

static void TestError(void)
{
    CALLBACK_OBJECT Callback;
    IBackgroundCopyJob *Job;
    BG_JOB_STATE State;
    HRESULT Result;

    InitCallback(&Callback);
    Job = CreateTestJob(L"missing");
    SetCallback(Job, &Callback, BG_NOTIFY_JOB_TRANSFERRED | BG_NOTIFY_JOB_ERROR);
    Result = IBackgroundCopyJob_Resume(Job);
    ok_hex(Result, S_OK);
    if (WaitCall(Callback.Error))
    {
        Result = IBackgroundCopyJob_GetState(Job, &State);
        ok_hex(Result, S_OK);
        ok_dec(State, BG_JOB_STATE_ERROR);
        ok_hex(Callback.ErrorCode, BG_E_HTTP_ERROR_404);
        ok_dec(Callback.ErrorContext, BG_ERROR_CONTEXT_REMOTE_FILE);
        ok_dec(Callback.TransferredCount, 0);
        ok_dec(WaitForSingleObject(Callback.Modification, 0), WAIT_TIMEOUT);
    }

    IBackgroundCopyJob_Cancel(Job);
    IBackgroundCopyJob_Release(Job);
    FreeCallback(&Callback);
}

static void TestTransferred(void)
{
    CALLBACK_OBJECT Callback, Late;
    IBackgroundCopyJob *Job;
    BG_JOB_STATE State;
    HRESULT Result;

    InitCallback(&Callback);
    InitCallback(&Late);
    Job = CreateTestJob(L"file");
    SetCallback(Job, &Callback, BG_NOTIFY_JOB_TRANSFERRED | BG_NOTIFY_JOB_ERROR | BG_NOTIFY_JOB_MODIFICATION);
    Result = IBackgroundCopyJob_Resume(Job);
    ok_hex(Result, S_OK);
    if (WaitCall(Callback.Transferred))
    {
        Result = IBackgroundCopyJob_GetState(Job, &State);
        ok_hex(Result, S_OK);
        ok_dec(State, BG_JOB_STATE_TRANSFERRED);
        WaitCall(Callback.Modification);
        ok_dec(Callback.TransferredCount, 1);
        ok_dec(Callback.ErrorCount, 0);

        SetCallback(Job, &Late, BG_NOTIFY_JOB_TRANSFERRED | BG_NOTIFY_JOB_MODIFICATION);
        Result = IBackgroundCopyJob_SetDescription(Job, L"first");
        ok_hex(Result, S_OK);
        WaitCall(Late.Modification);
        Result = IBackgroundCopyJob_SetDescription(Job, L"second");
        ok_hex(Result, S_OK);
        WaitCall(Late.Modification);
        ok_dec(Late.TransferredCount, 0);
        ok_dec(Callback.TransferredCount, 1);
    }

    IBackgroundCopyJob_Cancel(Job);
    IBackgroundCopyJob_Release(Job);
    FreeCallback(&Callback);
    FreeCallback(&Late);
}

static void TestCancel(void)
{
    CALLBACK_OBJECT Callback;
    IBackgroundCopyJob *Job, *Next;
    BG_JOB_STATE State;
    HRESULT Result;
    DWORD Wait;

    InitCallback(&Callback);
    Job = CreateTestJob(L"held");
    Result = IBackgroundCopyJob_Resume(Job);
    ok_hex(Result, S_OK);
    Wait = WaitForSingleObject(Held, TIMEOUT);
    ok_dec(Wait, WAIT_OBJECT_0);

    Result = IBackgroundCopyJob_Cancel(Job);
    ok_hex(Result, S_OK);
    SetEvent(Release);
    if (Wait == WAIT_OBJECT_0)
        ok_dec(WaitForSingleObject(HeldDone, TIMEOUT), WAIT_OBJECT_0);
    Result = IBackgroundCopyJob_GetState(Job, &State);
    ok_hex(Result, S_OK);
    ok_dec(State, BG_JOB_STATE_CANCELLED);
    IBackgroundCopyJob_Release(Job);

    Next = CreateTestJob(L"file");
    if (Next)
    {
        SetCallback(Next, &Callback, BG_NOTIFY_JOB_TRANSFERRED | BG_NOTIFY_JOB_ERROR);
        Result = IBackgroundCopyJob_Resume(Next);
        ok_hex(Result, S_OK);
        WaitCall(Callback.Transferred);
        IBackgroundCopyJob_Cancel(Next);
        IBackgroundCopyJob_Release(Next);
    }
    FreeCallback(&Callback);
}

START_TEST(Transfer)
{
    struct sockaddr_in Address = { AF_INET };
    int AddressSize = sizeof(Address);
    WCHAR TempPath[MAX_PATH];
    WSADATA Data;
    HRESULT Result;
    BOOL Ret;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    ListenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Ret = !bind(ListenSocket, (struct sockaddr *)&Address, sizeof(Address)) && !listen(ListenSocket, 8) &&
          !getsockname(ListenSocket, (struct sockaddr *)&Address, &AddressSize);
    ok(Ret, "Cannot listen on the loopback address, error %d\n", WSAGetLastError());
    if (!Ret)
        return;
    Port = ntohs(Address.sin_port);
    Held = CreateEventW(NULL, FALSE, FALSE, NULL);
    HeldDone = CreateEventW(NULL, FALSE, FALSE, NULL);
    Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    CloseHandle(CreateThread(NULL, 0, ServerThread, NULL, 0, NULL));
    GetTempPathW(ARRAYSIZE(TempPath), TempPath);
    _snwprintf(LocalName, ARRAYSIZE(LocalName), L"%sTransfer%lu.tmp", TempPath, GetCurrentProcessId());

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Result = CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_CONNECT, RPC_C_IMP_LEVEL_IMPERSONATE,
                                  NULL, EOAC_NONE, NULL);
    ok_hex(Result, S_OK);
    Result = CoCreateInstance(&CLSID_BackgroundCopyManager, NULL, CLSCTX_LOCAL_SERVER,
                              &IID_IBackgroundCopyManager, (void **)&Manager);
    ok_hex(Result, S_OK);
    if (SUCCEEDED(Result))
    {
        TestModification();
        TestError();
        TestTransferred();
        TestCancel();
        IBackgroundCopyManager_Release(Manager);
    }

    CoUninitialize();
    closesocket(ListenSocket);
    DeleteFileW(LocalName);
    WSACleanup();
}
