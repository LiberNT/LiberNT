/*
 * PROJECT:     LiberNT Local Security Authority Server
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Hands the token of a client to a server on the same machine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "lsasrv.h"

#include <ndk/lpcfuncs.h>

typedef struct _LSAP_LOCAL_CALL
{
    LIST_ENTRY Entry;
    PLSAP_LOGON_CONTEXT Server;
    ULONGLONG ContextId;
    HANDLE Token;
    BOOLEAN Answered;
    UCHAR SessionKey[LSA_LOCAL_CALL_KEY_LENGTH];
} LSAP_LOCAL_CALL, *PLSAP_LOCAL_CALL;

static LIST_ENTRY LsapLocalCallList = { &LsapLocalCallList, &LsapLocalCallList };

BOOLEAN WINAPI SystemFunction036(PVOID Buffer, ULONG Length);

static PLSAP_LOCAL_CALL
LsapFindLocalCall(
    _In_ ULONGLONG ContextId)
{
    PLIST_ENTRY Link;

    for (Link = LsapLocalCallList.Flink; Link != &LsapLocalCallList; Link = Link->Flink)
    {
        PLSAP_LOCAL_CALL Call = CONTAINING_RECORD(Link, LSAP_LOCAL_CALL, Entry);

        if (Call->ContextId == ContextId)
            return Call;
    }

    return NULL;
}

static VOID
LsapFreeLocalCall(
    _In_ PLSAP_LOCAL_CALL Call)
{
    RemoveEntryList(&Call->Entry);
    if (Call->Token != NULL)
        NtClose(Call->Token);
    RtlSecureZeroMemory(Call, sizeof(*Call));
    RtlFreeHeap(RtlGetProcessHeap(), 0, Call);
}

static NTSTATUS
LsapCreateLocalCall(
    _Inout_ PLSA_LOCAL_CALL_MSG Message,
    _In_ PLSAP_LOGON_CONTEXT Server)
{
    PLSAP_LOCAL_CALL Call;
    PLIST_ENTRY Link;

    for (Link = LsapLocalCallList.Flink; Link != &LsapLocalCallList; Link = Link->Flink)
    {
        if (CONTAINING_RECORD(Link, LSAP_LOCAL_CALL, Entry)->Server == Server)
            return STATUS_INVALID_DEVICE_STATE;
    }

    Call = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Call));
    if (Call == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    do
    {
        if (!SystemFunction036(&Call->ContextId, sizeof(Call->ContextId)) ||
            !SystemFunction036(Call->SessionKey, sizeof(Call->SessionKey)))
        {
            RtlFreeHeap(RtlGetProcessHeap(), 0, Call);
            return STATUS_UNSUCCESSFUL;
        }
    } while (Call->ContextId == 0 || LsapFindLocalCall(Call->ContextId) != NULL);

    Call->Server = Server;
    InsertTailList(&LsapLocalCallList, &Call->Entry);
    Message->ContextId = Call->ContextId;
    return STATUS_SUCCESS;
}

static NTSTATUS
LsapCaptureClientToken(
    _In_ HANDLE PortHandle,
    _In_ PPORT_MESSAGE RequestHeader,
    _In_ SECURITY_IMPERSONATION_LEVEL Level,
    _Out_ PHANDLE Token)
{
    SECURITY_QUALITY_OF_SERVICE Qos;
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE ThreadToken = NULL, NoToken = NULL;
    NTSTATUS Status;

    Status = NtAlpcImpersonateClientOfPort(PortHandle, RequestHeader, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NtOpenThreadToken(NtCurrentThread(), TOKEN_QUERY | TOKEN_DUPLICATE, TRUE, &ThreadToken);
    NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &NoToken, sizeof(NoToken));
    if (!NT_SUCCESS(Status))
        return Status;

    Qos.Length = sizeof(Qos);
    Qos.ImpersonationLevel = Level;
    Qos.ContextTrackingMode = SECURITY_STATIC_TRACKING;
    Qos.EffectiveOnly = FALSE;
    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    ObjectAttributes.SecurityQualityOfService = &Qos;
    Status = NtDuplicateToken(ThreadToken,
                              TOKEN_ALL_ACCESS,
                              &ObjectAttributes,
                              FALSE,
                              TokenImpersonation,
                              Token);
    NtClose(ThreadToken);
    return Status;
}

static NTSTATUS
LsapAnswerLocalCall(
    _Inout_ PLSA_LOCAL_CALL_MSG Message,
    _In_ PLSAP_LOGON_CONTEXT Client,
    _In_ PPORT_MESSAGE RequestHeader)
{
    PLSAP_LOCAL_CALL Call;
    NTSTATUS Status;

    if (Message->ImpersonationLevel != SecurityIdentification &&
        Message->ImpersonationLevel != SecurityImpersonation)
        return STATUS_INVALID_PARAMETER;

    Call = LsapFindLocalCall(Message->ContextId);
    if (Call == NULL || Call->Answered)
        return STATUS_NOT_FOUND;

    if (!Message->Refuse)
    {
        Status = LsapCaptureClientToken(Client->ConnectionHandle,
                                        RequestHeader,
                                        Message->ImpersonationLevel,
                                        &Call->Token);
        if (!NT_SUCCESS(Status))
        {
            Call->Token = NULL;
            return Status;
        }
    }

    Call->Answered = TRUE;
    RtlCopyMemory(Message->SessionKey, Call->SessionKey, sizeof(Message->SessionKey));
    return STATUS_SUCCESS;
}

static NTSTATUS
LsapCompleteLocalCall(
    _Inout_ PLSA_LOCAL_CALL_MSG Message,
    _In_ PLSAP_LOGON_CONTEXT Server)
{
    PLSAP_LOCAL_CALL Call;
    HANDLE Token = NULL;
    NTSTATUS Status = STATUS_LOGON_FAILURE;

    Call = LsapFindLocalCall(Message->ContextId);
    if (Call == NULL || Call->Server != Server)
        return STATUS_NOT_FOUND;

    if (Call->Token != NULL)
    {
        Status = NtDuplicateObject(NtCurrentProcess(),
                                   Call->Token,
                                   Server->ClientProcessHandle,
                                   &Token,
                                   0,
                                   0,
                                   DUPLICATE_SAME_ACCESS);
        if (NT_SUCCESS(Status))
        {
            Message->Token = (ULONG_PTR)Token;
            RtlCopyMemory(Message->SessionKey, Call->SessionKey, sizeof(Message->SessionKey));
        }
    }

    LsapFreeLocalCall(Call);
    return Status;
}

NTSTATUS
LsapLocalCall(
    _Inout_ PLSA_API_MSG RequestMsg,
    _In_ PLSAP_LOGON_CONTEXT LogonContext)
{
    switch (RequestMsg->LocalCall.Operation)
    {
        case LsaLocalCallCreate:
            return LsapCreateLocalCall(&RequestMsg->LocalCall, LogonContext);

        case LsaLocalCallAnswer:
            return LsapAnswerLocalCall(&RequestMsg->LocalCall, LogonContext, &RequestMsg->h);

        case LsaLocalCallComplete:
            return LsapCompleteLocalCall(&RequestMsg->LocalCall, LogonContext);

        default:
            return STATUS_INVALID_PARAMETER;
    }
}

VOID
LsapDeleteLocalCalls(
    _In_ PLSAP_LOGON_CONTEXT Server)
{
    PLIST_ENTRY Link, Next;

    LsapLockLogonSessions();
    for (Link = LsapLocalCallList.Flink; Link != &LsapLocalCallList; Link = Next)
    {
        PLSAP_LOCAL_CALL Call = CONTAINING_RECORD(Link, LSAP_LOCAL_CALL, Entry);

        Next = Link->Flink;
        if (Call->Server == Server)
            LsapFreeLocalCall(Call);
    }
    LsapUnlockLogonSessions();
}
