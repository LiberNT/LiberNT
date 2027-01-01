/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check RPC buffer ownership when retrieving LSA private data
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "dll/win32/lsasrv/lsarpc.c"
#include <hostwine.h>

static LSA_DB_OBJECT Policy, Secret;
static const BYTE Value[] = {0x41, 0, 0, 0, 0x42, 0};
static PVOID Blocks[2];
static ULONG Allocations, FailAllocation, Closes, ValueSize;
static BOOLEAN FailRead, InvalidFree;

void *__RPC_USER midl_user_allocate(SIZE_T Size)
{
    if (++Allocations == FailAllocation)
        return NULL;

    HOST_CHECK(Allocations <= 2);
    if (Allocations > 2)
        return NULL;

    Blocks[Allocations - 1] = malloc(Size ? Size : 1);
    return Blocks[Allocations - 1];
}

void __RPC_USER midl_user_free(void *Block)
{
    ULONG i;

    if (!Block)
        return;

    for (i = 0; i < 2; ++i)
    {
        if (Block == Blocks[i])
            break;
    }

    if (i < 2)
    {
        Blocks[i] = NULL;
        free(Block);
    }
    else
    {
        InvalidFree = TRUE;
    }
}

NTSTATUS
LsapValidateDbObject(LSAPR_HANDLE Handle, LSA_DB_OBJECT_TYPE Type, ACCESS_MASK Access,
                     PLSA_DB_OBJECT *Object)
{
    HOST_CHECK(Access == POLICY_GET_PRIVATE_INFORMATION);
    *Object = &Policy;
    return STATUS_SUCCESS;
}

NTSTATUS
LsapOpenDbObject(PLSA_DB_OBJECT Parent, LPWSTR Container, LPWSTR Name, LSA_DB_OBJECT_TYPE Type,
                 ACCESS_MASK Access, BOOLEAN Trusted, PLSA_DB_OBJECT *Object)
{
    *Object = &Secret;
    return STATUS_SUCCESS;
}

NTSTATUS
LsapGetObjectAttribute(PLSA_DB_OBJECT Object, LPWSTR Name, LPVOID Data, PULONG Size)
{
    if (Data)
    {
        if (FailRead)
            return STATUS_UNSUCCESSFUL;
        if (*Size < ValueSize)
            return STATUS_BUFFER_TOO_SMALL;
        memcpy(Data, Value, ValueSize);
    }
    *Size = ValueSize;
    return STATUS_SUCCESS;
}

NTSTATUS
LsapCloseDbObject(PLSA_DB_OBJECT Object)
{
    HOST_CHECK(Object == &Secret);
    ++Closes;
    return STATUS_SUCCESS;
}

static void
Retrieve(ULONG Size, ULONG FailAt, BOOLEAN ReadError, NTSTATUS Expected)
{
    WCHAR Name[] = L"Test";
    RPC_UNICODE_STRING Key = {sizeof(Name) - sizeof(WCHAR), sizeof(Name), Name};
    PLSAPR_CR_CIPHER_VALUE Result = NULL;
    NTSTATUS Status;
    ULONG i;

    Allocations = Closes = 0;
    ValueSize = Size;
    FailAllocation = FailAt;
    FailRead = ReadError;
    InvalidFree = FALSE;
    Status = LsarRetrievePrivateData(&Policy, &Key, &Result);
    HOST_CHECK(Status == Expected);
    HOST_CHECK(Closes == 1);
    HOST_CHECK((Result != NULL) == NT_SUCCESS(Expected));
    if (Result)
    {
        HOST_CHECK(Result->Length == Size);
        HOST_CHECK(Result->MaximumLength == Size);
        HOST_CHECK(!Size || (Result->Buffer && Result->Length == Size &&
                             !memcmp(Result->Buffer, Value, Size)));

        /* The IDL describes Buffer as a separate pointer. Free both nodes as RPC does. */
        midl_user_free(Result->Buffer);
        midl_user_free(Result);
    }

    HOST_CHECK_MSG(!InvalidFree, "RPC can only free the base of a live allocation");
    for (i = 0; i < 2; ++i)
    {
        HOST_CHECK(Blocks[i] == NULL);
        free(Blocks[i]);
        Blocks[i] = NULL;
    }
}

int main(void)
{
    Retrieve(sizeof(Value), 0, FALSE, STATUS_SUCCESS);
    Retrieve(0, 0, FALSE, STATUS_SUCCESS);
    Retrieve(sizeof(Value), 1, FALSE, STATUS_INSUFFICIENT_RESOURCES);
    Retrieve(sizeof(Value), 0, TRUE, STATUS_UNSUCCESSFUL);
    Retrieve(sizeof(Value), 2, FALSE, STATUS_INSUFFICIENT_RESOURCES);
    return HOST_CHECK_DONE();
}
