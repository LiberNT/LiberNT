/*
 * PROJECT:     Local Security Authority Server DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Conversion of the MSV1_0 buffers of 32-bit clients
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho
 */

#include "lsasrv.h"

#include <ntmsv1_0.h>

typedef struct _TOKEN_GROUPS32
{
    ULONG GroupCount;
    struct
    {
        ULONG Sid;
        ULONG Attributes;
    } Groups[ANYSIZE_ARRAY];
} TOKEN_GROUPS32, *PTOKEN_GROUPS32;

typedef struct _INTERACTIVE_LOGON32
{
    ULONG MessageType;
    UNICODE_STRING32 LogonDomainName;
    UNICODE_STRING32 UserName;
    UNICODE_STRING32 Password;
} INTERACTIVE_LOGON32, *PINTERACTIVE_LOGON32;

typedef struct _LM20_LOGON32
{
    ULONG MessageType;
    UNICODE_STRING32 LogonDomainName;
    UNICODE_STRING32 UserName;
    UNICODE_STRING32 Workstation;
    UCHAR ChallengeToClient[MSV1_0_CHALLENGE_LENGTH];
    UNICODE_STRING32 CaseSensitiveChallengeResponse;
    UNICODE_STRING32 CaseInsensitiveChallengeResponse;
    ULONG ParameterControl;
} LM20_LOGON32, *PLM20_LOGON32;

typedef struct _S4U_LOGON32
{
    ULONG MessageType;
    ULONG Flags;
    UNICODE_STRING32 UserPrincipalName;
    UNICODE_STRING32 DomainName;
} S4U_LOGON32, *PS4U_LOGON32;

typedef struct _CHANGEPASSWORD_REQUEST32
{
    ULONG MessageType;
    UNICODE_STRING32 DomainName;
    UNICODE_STRING32 AccountName;
    UNICODE_STRING32 OldPassword;
    UNICODE_STRING32 NewPassword;
    BOOLEAN Impersonating;
} CHANGEPASSWORD_REQUEST32, *PCHANGEPASSWORD_REQUEST32;

typedef struct _INTERACTIVE_PROFILE32
{
    ULONG MessageType;
    USHORT LogonCount;
    USHORT BadPasswordCount;
    LARGE_INTEGER LogonTime;
    LARGE_INTEGER LogoffTime;
    LARGE_INTEGER KickOffTime;
    LARGE_INTEGER PasswordLastSet;
    LARGE_INTEGER PasswordCanChange;
    LARGE_INTEGER PasswordMustChange;
    UNICODE_STRING32 LogonScript;
    UNICODE_STRING32 HomeDirectory;
    UNICODE_STRING32 FullName;
    UNICODE_STRING32 ProfilePath;
    UNICODE_STRING32 HomeDirectoryDrive;
    UNICODE_STRING32 LogonServer;
    ULONG UserFlags;
} INTERACTIVE_PROFILE32;

typedef struct _LM20_LOGON_PROFILE32
{
    ULONG MessageType;
    LARGE_INTEGER KickOffTime;
    LARGE_INTEGER LogoffTime;
    ULONG UserFlags;
    UCHAR UserSessionKey[MSV1_0_USER_SESSION_KEY_LENGTH];
    UNICODE_STRING32 LogonDomainName;
    UCHAR LanmanSessionKey[MSV1_0_LANMAN_SESSION_KEY_LENGTH];
    UNICODE_STRING32 LogonServer;
    UNICODE_STRING32 UserParameters;
} LM20_LOGON_PROFILE32;

typedef struct _ENUMUSERS_RESPONSE32
{
    ULONG MessageType;
    ULONG NumberOfLoggedOnUsers;
    ULONG LogonIds;
    ULONG EnumHandles;
} ENUMUSERS_RESPONSE32;

typedef struct _GETUSERINFO_RESPONSE32
{
    ULONG MessageType;
    ULONG UserSid;
    UNICODE_STRING32 UserName;
    UNICODE_STRING32 LogonDomainName;
    UNICODE_STRING32 LogonServer;
    ULONG LogonType;
} GETUSERINFO_RESPONSE32;

/* The addresses of the client buffer and of its copy behind the native structure */
typedef struct _WIDEN_CONTEXT
{
    ULONG_PTR ClientBase;
    ULONG ClientLength;
    ULONG HeaderLength;
} WIDEN_CONTEXT, *PWIDEN_CONTEXT;

/* FUNCTIONS ***************************************************************/

BOOL
LsapIsWow64Client(
    _In_ PLSAP_LOGON_CONTEXT LogonContext)
{
    ULONG_PTR Peb32 = 0;
    NTSTATUS Status;

    Status = NtQueryInformationProcess(LogonContext->ClientProcessHandle,
                                       ProcessWow64Information,
                                       &Peb32,
                                       sizeof(Peb32),
                                       NULL);
    return NT_SUCCESS(Status) && Peb32 != 0;
}


NTSTATUS
LsapReadClientGroups32(
    _In_ PLSAP_LOGON_CONTEXT LogonContext,
    _In_ PVOID ClientGroups,
    _In_ ULONG GroupCount,
    _Out_ PTOKEN_GROUPS Groups)
{
    PTOKEN_GROUPS32 Groups32;
    ULONG Length, i;
    NTSTATUS Status;

    /* The caller checked that the larger native array does not overflow */
    Length = FIELD_OFFSET(TOKEN_GROUPS32, Groups) + GroupCount * sizeof(Groups32->Groups[0]);
    Groups32 = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Length);
    if (Groups32 == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = NtReadVirtualMemory(LogonContext->ClientProcessHandle,
                                 ClientGroups,
                                 Groups32,
                                 Length,
                                 NULL);
    if (NT_SUCCESS(Status))
    {
        Groups->GroupCount = Groups32->GroupCount;
        for (i = 0; i < GroupCount; i++)
        {
            Groups->Groups[i].Sid = (PSID)(ULONG_PTR)Groups32->Groups[i].Sid;
            Groups->Groups[i].Attributes = Groups32->Groups[i].Attributes;
        }
    }

    RtlFreeHeap(RtlGetProcessHeap(), 0, Groups32);
    return Status;
}


/*
 * The package turns the client address of a string into an offset from the client buffer.
 * The data moved up by the size of the native structure, so its address does as well.
 * A string outside of the buffer gets no address, and the package refuses it.
 */
static
VOID
LsapWidenString(
    _In_ PWIDEN_CONTEXT Context,
    _Out_ PUNICODE_STRING String,
    _In_ const UNICODE_STRING32 *String32)
{
    ULONG Offset = String32->Buffer - (ULONG)Context->ClientBase;

    String->Length = String32->Length;
    String->MaximumLength = String32->MaximumLength;
    String->Buffer = NULL;
    if (String32->Buffer != 0 && Offset <= Context->ClientLength)
        String->Buffer = (PWSTR)(Context->ClientBase + Context->HeaderLength + Offset);
}


static
VOID
LsapNarrowString(
    _Out_ PUNICODE_STRING32 String32,
    _In_ const UNICODE_STRING *String)
{
    String32->Length = String->Length;
    String32->MaximumLength = String->MaximumLength;
    String32->Buffer = (ULONG)(ULONG_PTR)String->Buffer;
}


/* Puts room for a native structure of HeaderLength bytes in front of the submit buffer */
static
NTSTATUS
LsapPrependHeader(
    _Out_ PWIDEN_CONTEXT Context,
    _In_ PVOID ClientBase,
    _In_ ULONG HeaderLength,
    _In_ ULONG Header32Length,
    _In_ PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PVOID *NewBuffer)
{
    if (Length < Header32Length || Length > MAXULONG - HeaderLength)
        return STATUS_INVALID_PARAMETER;

    *NewBuffer = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, HeaderLength + Length);
    if (*NewBuffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlCopyMemory((PUCHAR)*NewBuffer + HeaderLength, Buffer, Length);

    Context->ClientBase = (ULONG_PTR)ClientBase;
    Context->ClientLength = Length;
    Context->HeaderLength = HeaderLength;
    return STATUS_SUCCESS;
}


static
VOID
LsapReplaceBuffer(
    _Inout_ PVOID *Buffer,
    _Inout_ PULONG Length,
    _In_ PVOID NewBuffer,
    _In_ ULONG HeaderLength)
{
    /* The old buffer can hold a password */
    RtlSecureZeroMemory(*Buffer, *Length);
    RtlFreeHeap(RtlGetProcessHeap(), 0, *Buffer);

    *Buffer = NewBuffer;
    *Length += HeaderLength;
}


NTSTATUS
LsapWidenLogonBuffer(
    _In_ PVOID ClientBase,
    _Inout_ PVOID *Buffer,
    _Inout_ PULONG Length)
{
    WIDEN_CONTEXT Context;
    PVOID NewBuffer;
    ULONG HeaderLength;
    NTSTATUS Status;

    if (*Length < sizeof(ULONG))
        return STATUS_INVALID_PARAMETER;

    switch (*(PULONG)*Buffer)
    {
        case MsV1_0InteractiveLogon:
        case MsV1_0WorkstationUnlockLogon:
        {
            PINTERACTIVE_LOGON32 Logon32 = *Buffer;
            PMSV1_0_INTERACTIVE_LOGON Logon;

            HeaderLength = sizeof(*Logon);
            Status = LsapPrependHeader(&Context, ClientBase, HeaderLength, sizeof(*Logon32),
                                       *Buffer, *Length, &NewBuffer);
            if (!NT_SUCCESS(Status))
                return Status;

            Logon = NewBuffer;
            Logon->MessageType = Logon32->MessageType;
            LsapWidenString(&Context, &Logon->LogonDomainName, &Logon32->LogonDomainName);
            LsapWidenString(&Context, &Logon->UserName, &Logon32->UserName);
            LsapWidenString(&Context, &Logon->Password, &Logon32->Password);
            break;
        }

        case MsV1_0Lm20Logon:
        case MsV1_0NetworkLogon:
        {
            PLM20_LOGON32 Logon32 = *Buffer;
            PMSV1_0_LM20_LOGON Logon;

            HeaderLength = sizeof(*Logon);
            Status = LsapPrependHeader(&Context, ClientBase, HeaderLength, sizeof(*Logon32),
                                       *Buffer, *Length, &NewBuffer);
            if (!NT_SUCCESS(Status))
                return Status;

            Logon = NewBuffer;
            Logon->MessageType = Logon32->MessageType;
            LsapWidenString(&Context, &Logon->LogonDomainName, &Logon32->LogonDomainName);
            LsapWidenString(&Context, &Logon->UserName, &Logon32->UserName);
            LsapWidenString(&Context, &Logon->Workstation, &Logon32->Workstation);
            RtlCopyMemory(Logon->ChallengeToClient,
                          Logon32->ChallengeToClient,
                          sizeof(Logon->ChallengeToClient));
            LsapWidenString(&Context,
                            (PUNICODE_STRING)&Logon->CaseSensitiveChallengeResponse,
                            &Logon32->CaseSensitiveChallengeResponse);
            LsapWidenString(&Context,
                            (PUNICODE_STRING)&Logon->CaseInsensitiveChallengeResponse,
                            &Logon32->CaseInsensitiveChallengeResponse);
            Logon->ParameterControl = Logon32->ParameterControl;
            break;
        }

        case MsV1_0S4ULogon:
        {
            PS4U_LOGON32 Logon32 = *Buffer;
            PMSV1_0_S4U_LOGON Logon;

            HeaderLength = sizeof(*Logon);
            Status = LsapPrependHeader(&Context, ClientBase, HeaderLength, sizeof(*Logon32),
                                       *Buffer, *Length, &NewBuffer);
            if (!NT_SUCCESS(Status))
                return Status;

            Logon = NewBuffer;
            Logon->MessageType = Logon32->MessageType;
            Logon->Flags = Logon32->Flags;
            LsapWidenString(&Context, &Logon->UserPrincipalName, &Logon32->UserPrincipalName);
            LsapWidenString(&Context, &Logon->DomainName, &Logon32->DomainName);
            break;
        }

        default:
            return STATUS_BAD_VALIDATION_CLASS;
    }

    LsapReplaceBuffer(Buffer, Length, NewBuffer, HeaderLength);
    return STATUS_SUCCESS;
}


/* The other requests that MSV1_0 implements have the same layout for all clients */
NTSTATUS
LsapWidenCallBuffer(
    _In_ PVOID ClientBase,
    _Inout_ PVOID *Buffer,
    _Inout_ PULONG Length)
{
    PCHANGEPASSWORD_REQUEST32 Request32 = *Buffer;
    PMSV1_0_CHANGEPASSWORD_REQUEST Request;
    WIDEN_CONTEXT Context;
    PVOID NewBuffer;
    NTSTATUS Status;

    if (*Length < sizeof(ULONG) || Request32->MessageType != MsV1_0ChangePassword)
        return STATUS_SUCCESS;

    Status = LsapPrependHeader(&Context, ClientBase, sizeof(*Request), sizeof(*Request32),
                               *Buffer, *Length, &NewBuffer);
    if (!NT_SUCCESS(Status))
        return Status;

    Request = NewBuffer;
    Request->MessageType = Request32->MessageType;
    LsapWidenString(&Context, &Request->DomainName, &Request32->DomainName);
    LsapWidenString(&Context, &Request->AccountName, &Request32->AccountName);
    LsapWidenString(&Context, &Request->OldPassword, &Request32->OldPassword);
    LsapWidenString(&Context, &Request->NewPassword, &Request32->NewPassword);
    Request->Impersonating = Request32->Impersonating;

    LsapReplaceBuffer(Buffer, Length, NewBuffer, sizeof(*Request));
    return STATUS_SUCCESS;
}


/*
 * Replaces the native structure at the start of a buffer that MSV1_0 returned to the client.
 * The data behind it keeps its place, so the addresses in the structure stay valid.
 */
static
NTSTATUS
LsapReplaceClientHeader(
    _In_ PLSAP_LOGON_CONTEXT LogonContext,
    _In_ PVOID ClientBuffer,
    _In_ PVOID Header,
    _In_ ULONG HeaderLength)
{
    return NtWriteVirtualMemory(LogonContext->ClientProcessHandle,
                                ClientBuffer,
                                Header,
                                HeaderLength,
                                NULL);
}


NTSTATUS
LsapNarrowProfileBuffer(
    _In_ PLSAP_LOGON_CONTEXT LogonContext,
    _In_opt_ PVOID ClientBuffer,
    _In_ ULONG Length)
{
    union
    {
        ULONG MessageType;
        MSV1_0_INTERACTIVE_PROFILE Interactive;
        MSV1_0_LM20_LOGON_PROFILE Lm20;
    } Profile;
    union
    {
        MSV1_0_INTERACTIVE_PROFILE Room;
        INTERACTIVE_PROFILE32 Interactive;
        LM20_LOGON_PROFILE32 Lm20;
    } Profile32;
    NTSTATUS Status;

    if (ClientBuffer == NULL)
        return STATUS_SUCCESS;

    RtlZeroMemory(&Profile, sizeof(Profile));
    RtlZeroMemory(&Profile32, sizeof(Profile32));
    Status = NtReadVirtualMemory(LogonContext->ClientProcessHandle,
                                 ClientBuffer,
                                 &Profile,
                                 min(Length, sizeof(Profile)),
                                 NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Profile.MessageType == MsV1_0InteractiveProfile && Length >= sizeof(Profile.Interactive))
    {
        Profile32.Interactive.MessageType = Profile.Interactive.MessageType;
        Profile32.Interactive.LogonCount = Profile.Interactive.LogonCount;
        Profile32.Interactive.BadPasswordCount = Profile.Interactive.BadPasswordCount;
        Profile32.Interactive.LogonTime = Profile.Interactive.LogonTime;
        Profile32.Interactive.LogoffTime = Profile.Interactive.LogoffTime;
        Profile32.Interactive.KickOffTime = Profile.Interactive.KickOffTime;
        Profile32.Interactive.PasswordLastSet = Profile.Interactive.PasswordLastSet;
        Profile32.Interactive.PasswordCanChange = Profile.Interactive.PasswordCanChange;
        Profile32.Interactive.PasswordMustChange = Profile.Interactive.PasswordMustChange;
        LsapNarrowString(&Profile32.Interactive.LogonScript, &Profile.Interactive.LogonScript);
        LsapNarrowString(&Profile32.Interactive.HomeDirectory, &Profile.Interactive.HomeDirectory);
        LsapNarrowString(&Profile32.Interactive.FullName, &Profile.Interactive.FullName);
        LsapNarrowString(&Profile32.Interactive.ProfilePath, &Profile.Interactive.ProfilePath);
        LsapNarrowString(&Profile32.Interactive.HomeDirectoryDrive, &Profile.Interactive.HomeDirectoryDrive);
        LsapNarrowString(&Profile32.Interactive.LogonServer, &Profile.Interactive.LogonServer);
        Profile32.Interactive.UserFlags = Profile.Interactive.UserFlags;
        return LsapReplaceClientHeader(LogonContext, ClientBuffer, &Profile32, sizeof(Profile.Interactive));
    }

    if (Profile.MessageType == MsV1_0Lm20LogonProfile && Length >= sizeof(Profile.Lm20))
    {
        Profile32.Lm20.MessageType = Profile.Lm20.MessageType;
        Profile32.Lm20.KickOffTime = Profile.Lm20.KickOffTime;
        Profile32.Lm20.LogoffTime = Profile.Lm20.LogoffTime;
        Profile32.Lm20.UserFlags = Profile.Lm20.UserFlags;
        RtlCopyMemory(Profile32.Lm20.UserSessionKey,
                      Profile.Lm20.UserSessionKey,
                      sizeof(Profile32.Lm20.UserSessionKey));
        LsapNarrowString(&Profile32.Lm20.LogonDomainName, &Profile.Lm20.LogonDomainName);
        RtlCopyMemory(Profile32.Lm20.LanmanSessionKey,
                      Profile.Lm20.LanmanSessionKey,
                      sizeof(Profile32.Lm20.LanmanSessionKey));
        LsapNarrowString(&Profile32.Lm20.LogonServer, &Profile.Lm20.LogonServer);
        LsapNarrowString(&Profile32.Lm20.UserParameters, &Profile.Lm20.UserParameters);
        return LsapReplaceClientHeader(LogonContext, ClientBuffer, &Profile32, sizeof(Profile.Lm20));
    }

    return STATUS_INTERNAL_ERROR;
}


NTSTATUS
LsapNarrowCallBuffer(
    _In_ PLSAP_LOGON_CONTEXT LogonContext,
    _In_opt_ PVOID ClientBuffer,
    _In_ ULONG Length)
{
    union
    {
        ULONG MessageType;
        MSV1_0_ENUMUSERS_RESPONSE EnumUsers;
        MSV1_0_GETUSERINFO_RESPONSE UserInfo;
    } Response;
    union
    {
        MSV1_0_GETUSERINFO_RESPONSE Room;
        ENUMUSERS_RESPONSE32 EnumUsers;
        GETUSERINFO_RESPONSE32 UserInfo;
    } Response32;
    NTSTATUS Status;

    if (ClientBuffer == NULL)
        return STATUS_SUCCESS;

    RtlZeroMemory(&Response, sizeof(Response));
    RtlZeroMemory(&Response32, sizeof(Response32));
    Status = NtReadVirtualMemory(LogonContext->ClientProcessHandle,
                                 ClientBuffer,
                                 &Response,
                                 min(Length, sizeof(Response)),
                                 NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Response.MessageType == MsV1_0EnumerateUsers && Length >= sizeof(Response.EnumUsers))
    {
        Response32.EnumUsers.MessageType = Response.EnumUsers.MessageType;
        Response32.EnumUsers.NumberOfLoggedOnUsers = Response.EnumUsers.NumberOfLoggedOnUsers;
        Response32.EnumUsers.LogonIds = (ULONG)(ULONG_PTR)Response.EnumUsers.LogonIds;
        Response32.EnumUsers.EnumHandles = (ULONG)(ULONG_PTR)Response.EnumUsers.EnumHandles;
        return LsapReplaceClientHeader(LogonContext, ClientBuffer, &Response32, sizeof(Response.EnumUsers));
    }

    if (Response.MessageType == MsV1_0GetUserInfo && Length >= sizeof(Response.UserInfo))
    {
        Response32.UserInfo.MessageType = Response.UserInfo.MessageType;
        Response32.UserInfo.UserSid = (ULONG)(ULONG_PTR)Response.UserInfo.UserSid;
        LsapNarrowString(&Response32.UserInfo.UserName, &Response.UserInfo.UserName);
        LsapNarrowString(&Response32.UserInfo.LogonDomainName, &Response.UserInfo.LogonDomainName);
        LsapNarrowString(&Response32.UserInfo.LogonServer, &Response.UserInfo.LogonServer);
        Response32.UserInfo.LogonType = Response.UserInfo.LogonType;
        return LsapReplaceClientHeader(LogonContext, ClientBuffer, &Response32, sizeof(Response.UserInfo));
    }

    /* The other responses have the same layout for all clients */
    return STATUS_SUCCESS;
}
