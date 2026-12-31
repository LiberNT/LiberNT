/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native process and private environment updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static VOID
CheckPrivateBlock(VOID)
{
    static const WCHAR Expected[] = L"=Q:=drive\0alpha=new\0Beta=two\0";
    PWSTR Block = NULL;
    UNICODE_STRING Key, Value;
    NTSTATUS Status;

    Status = RtlCreateEnvironment(FALSE, &Block);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    ok_eq_int(Block[0], 0);
    RtlInitUnicodeString(&Key, L"Beta");
    RtlInitUnicodeString(&Value, L"two");
    Status = RtlSetEnvironmentVariable(&Block, &Key, &Value);
    ok_ntstatus(Status, STATUS_SUCCESS);
    RtlInitUnicodeString(&Key, L"alpha");
    RtlInitUnicodeString(&Value, L"one");
    Status = RtlSetEnvironmentVariable(&Block, &Key, &Value);
    ok_ntstatus(Status, STATUS_SUCCESS);
    RtlInitUnicodeString(&Key, L"ALPHA");
    RtlInitUnicodeString(&Value, L"new");
    Status = RtlSetEnvironmentVariable(&Block, &Key, &Value);
    ok_ntstatus(Status, STATUS_SUCCESS);
    RtlInitUnicodeString(&Key, L"=Q:");
    RtlInitUnicodeString(&Value, L"drive");
    Status = RtlSetEnvironmentVariable(&Block, &Key, &Value);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(!memcmp(Block, Expected, sizeof(Expected)), "Wrong key spelling, order or drive entry\n");
    RtlInitUnicodeString(&Key, L"bad=name");
    Status = RtlSetEnvironmentVariable(&Block, &Key, &Value);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
    RtlInitUnicodeString(&Key, L"absent");
    Status = RtlSetEnvironmentVariable(&Block, &Key, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(!memcmp(Block, Expected, sizeof(Expected)), "Missing deletion changed the block\n");
    Status = RtlDestroyEnvironment(Block);
    ok_ntstatus(Status, STATUS_SUCCESS);
}

static VOID
CheckExpansion(VOID)
{
    WCHAR Block[] = L"X=12345\0S=xy\0";
    WCHAR Buffer[32];
    UNICODE_STRING Source, Target;
    SIZE_T Required;
    ULONG Bytes;
    NTSTATUS Status;

    Status = RtlExpandEnvironmentStrings(Block, L"%%X%", 4, Buffer, ARRAYSIZE(Buffer), &Required);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_eq_size(Required, 7);
    ok_wstr(Buffer, L"%12345");

    RtlInitUnicodeString(&Source, L"%X%abc%S%");
    memset(Buffer, '!', sizeof(Buffer));
    RtlInitEmptyUnicodeString(&Target, Buffer, 3 * sizeof(WCHAR));
    Target.Length = sizeof(WCHAR);
    Status = RtlExpandEnvironmentStrings_U(Block, &Source, &Target, &Bytes);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);
    ok_eq_ulong(Bytes, 11 * sizeof(WCHAR));
    ok_eq_ulong(Target.Length, sizeof(WCHAR));
    ok(!memcmp(Buffer, L"xy", sizeof(L"xy")), "Short expansion lost the later substitution\n");
    ok_eq_int(Buffer[3], 0x2121);
}

START_TEST(RtlEnvironmentBlock)
{
    static const WCHAR Block[] = L"B=two\0a=one\0B=second\0";
    PRTL_USER_PROCESS_PARAMETERS Params = NtCurrentPeb()->ProcessParameters;
    PWSTR Saved = NULL, Larger;
    SIZE_T Version;
    NTSTATUS Status;
    UNICODE_STRING Key, Value;
    WCHAR Buffer[32];

    CheckPrivateBlock();
    CheckExpansion();
    Status = RtlCreateEnvironment(TRUE, &Saved);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Version = Params->EnvironmentVersion;
    Status = RtlSetEnvironmentStrings(Block, sizeof(Block));
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_size(Params->EnvironmentVersion, Version + 1);
        ok_eq_size(Params->EnvironmentSize, sizeof(Block));
        ok(Params->Environment != Block, "Installed caller-owned storage\n");
        ok(!memcmp(Params->Environment, Block, sizeof(Block)), "Lost entry order or duplicate keys\n");
        RtlInitUnicodeString(&Key, L"b");
        RtlInitEmptyUnicodeString(&Value, Buffer, sizeof(Buffer));
        Status = RtlQueryEnvironmentVariable_U(NULL, &Key, &Value);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
            ok_wstr(Buffer, L"two");

        Larger = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, 10 * sizeof(Block));
        ok(Larger != NULL, "Cannot allocate the block\n");
        if (Larger)
        {
            memcpy(Larger, Block, sizeof(Block));
            RtlSetCurrentEnvironment(Larger, NULL);
            ok(Params->Environment == Larger, "Copied the block\n");
            ok_eq_size(Params->EnvironmentSize, 10 * sizeof(Block));
        }
        RtlSetCurrentEnvironment(Saved, NULL);
    }
    else
    {
        RtlDestroyEnvironment(Saved);
    }
}
