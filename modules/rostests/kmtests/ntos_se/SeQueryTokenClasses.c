/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What SeQueryInformationToken answers for each token information class
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define SE_QUERY_SENTINEL 0xA5A5A5A5A5A5A5A5ULL
#define SE_QUERY_GUARD 0x5A5A5A5AUL

typedef enum _SE_QUERY_KIND
{
    SeQueryRefused,
    SeQueryPointer,
    SeQueryByte,
    SeQueryUlong
} SE_QUERY_KIND;

typedef struct _SE_QUERY_OUT
{
    ULONGLONG Slot;
    ULONG Guard;
} SE_QUERY_OUT;

static
SE_QUERY_KIND
ExpectedKind(
    _In_ ULONG Class)
{
    switch (Class)
    {
        case TokenImpersonationLevel:
        case TokenRestrictedSids:
        case TokenSessionReference:
        case TokenSandBoxInert:
        case TokenAuditPolicy:
        case TokenOrigin:
        case TokenLinkedToken:
        case TokenMandatoryPolicy:
        case TokenLogonSid:
        case TokenRestrictedUserClaimAttributes:
        case TokenRestrictedDeviceClaimAttributes:
        case TokenRestrictedDeviceGroups:
        case TokenSecurityAttributes:
        case TokenIsRestricted:
        case TokenSingletonAttributes:
        case TokenChildProcessFlags:
            return SeQueryRefused;

        case TokenHasRestrictions:
        case TokenIsSandboxed:
            return SeQueryByte;

        case TokenSessionId:
        case TokenVirtualizationAllowed:
        case TokenVirtualizationEnabled:
        case TokenIntegrityLevel:
        case TokenUIAccess:
        case TokenIsAppContainer:
        case TokenAppContainerNumber:
        case TokenPrivateNameSpace:
        case TokenIsLessPrivilegedAppContainer:
        case TokenIsAppSilo:
        case TokenLearningMode:
            return SeQueryUlong;

        default:
            return SeQueryPointer;
    }
}

static
NTSTATUS
QueryThroughHandle(
    _In_ HANDLE Handle,
    _In_ ULONG Class,
    _Out_ PULONG Value)
{
    UCHAR Buffer[64];
    ULONG Length = 0;
    NTSTATUS Status;
    PSID Label;

    RtlFillMemory(Buffer, sizeof(Buffer), 0xA5);
    Status = ZwQueryInformationToken(Handle, (TOKEN_INFORMATION_CLASS)Class, Buffer, sizeof(Buffer), &Length);
    if (!NT_SUCCESS(Status))
    {
        *Value = 0;
        return Status;
    }

    if (Class == TokenIntegrityLevel)
    {
        Label = ((PTOKEN_MANDATORY_LABEL)Buffer)->Label.Sid;
        *Value = *RtlSubAuthoritySid(Label, *RtlSubAuthorityCountSid(Label) - 1);
        return Status;
    }

    *Value = *(PULONG)Buffer;
    return Status;
}

START_TEST(SeQueryTokenClasses)
{
    SE_QUERY_OUT Out;
    SE_QUERY_KIND Kind;
    PACCESS_TOKEN Token;
    HANDLE Handle = NULL;
    NTSTATUS Status, Direct;
    ULONG Class, Value;

    Token = PsReferencePrimaryToken(PsGetCurrentProcess());
    ok(Token != NULL, "no primary token\n");
    if (Token == NULL)
        return;

    Status = ObOpenObjectByPointer(Token, OBJ_KERNEL_HANDLE, NULL, TOKEN_QUERY | TOKEN_QUERY_SOURCE, *SeTokenObjectType,
                                   KernelMode, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);

    for (Class = TokenUser; Class < MaxTokenInfoClass; Class++)
    {
        Kind = ExpectedKind(Class);
        Out.Slot = SE_QUERY_SENTINEL;
        Out.Guard = SE_QUERY_GUARD;
        Status = SeQueryInformationToken(Token, (TOKEN_INFORMATION_CLASS)Class, (PVOID *)&Out.Slot);
        ok(Out.Guard == SE_QUERY_GUARD, "class %lu: the ULONG after the answer became 0x%lx\n", Class, Out.Guard);

        if (Kind == SeQueryRefused)
        {
            ok(Status == STATUS_INVALID_INFO_CLASS, "class %lu: status 0x%lx\n", Class, Status);
            ok(Out.Slot == SE_QUERY_SENTINEL, "class %lu: refused with 0x%I64x in the answer\n", Class, Out.Slot);
            if (NT_SUCCESS(Status) && Out.Slot >= (ULONG_PTR)MmSystemRangeStart)
                ExFreePool((PVOID)(ULONG_PTR)Out.Slot);
            continue;
        }

        ok(Status == STATUS_SUCCESS, "class %lu: status 0x%lx\n", Class, Status);
        if (!NT_SUCCESS(Status))
            continue;

        if (Kind == SeQueryPointer)
        {
            ok(Out.Slot >= (ULONG_PTR)MmSystemRangeStart && Out.Slot != SE_QUERY_SENTINEL,
               "class %lu: answer 0x%I64x is not pool\n", Class, Out.Slot);
            if (Out.Slot >= (ULONG_PTR)MmSystemRangeStart && Out.Slot != SE_QUERY_SENTINEL)
                ExFreePool((PVOID)(ULONG_PTR)Out.Slot);
            if (Class == TokenAccessInformation)
            {
                ULONG Needed = 0;

                Status = ZwQueryInformationToken(Handle, (TOKEN_INFORMATION_CLASS)Class, NULL, 0, &Needed);
                ok(Status == STATUS_BUFFER_TOO_SMALL, "class %lu: the system call answers 0x%lx\n", Class, Status);
                ok(Needed != 0, "class %lu: the system call needs %lu bytes\n", Class, Needed);
            }
            if (Class == TokenLoggingInformation)
            {
                ULONG Needed = 0;

                Status = ZwQueryInformationToken(Handle, (TOKEN_INFORMATION_CLASS)Class, NULL, 0, &Needed);
                ok(Status == STATUS_INVALID_INFO_CLASS, "class %lu: the system call answers 0x%lx\n", Class, Status);
            }
            continue;
        }

        if (Kind == SeQueryByte)
            ok((Out.Slot >> 8) == (SE_QUERY_SENTINEL >> 8), "class %lu: answer 0x%I64x is wider than a byte\n", Class,
               Out.Slot);
        else
            ok((Out.Slot >> 32) == (SE_QUERY_SENTINEL >> 32), "class %lu: answer 0x%I64x is wider than a ULONG\n",
               Class, Out.Slot);

        if (Class == TokenIsLessPrivilegedAppContainer || Class == TokenLearningMode)
        {
            ok((ULONG)Out.Slot == 0, "class %lu: a token outside any app container answered 0x%lx\n", Class,
               (ULONG)Out.Slot);
            if (Handle != NULL)
                ok(QueryThroughHandle(Handle, Class, &Value) == STATUS_INVALID_INFO_CLASS,
                   "class %lu: the system call answered\n", Class);
            continue;
        }

        if (Handle == NULL)
            continue;
        Direct = QueryThroughHandle(Handle, Class, &Value);
        ok(Direct == STATUS_SUCCESS, "class %lu: the system call gave 0x%lx\n", Class, Direct);
        if (!NT_SUCCESS(Direct))
            continue;
        if (Kind == SeQueryByte)
            ok((UCHAR)Out.Slot == (UCHAR)Value, "class %lu: answer 0x%x, the system call says 0x%x\n", Class,
               (UCHAR)Out.Slot, (UCHAR)Value);
        else
            ok((ULONG)Out.Slot == Value, "class %lu: answer 0x%lx, the system call says 0x%lx\n", Class,
               (ULONG)Out.Slot, Value);
    }

    if (Handle != NULL)
        ObCloseHandle(Handle, KernelMode);
    PsDereferencePrimaryToken(Token);
}
