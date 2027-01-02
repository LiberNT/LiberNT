/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A name at an unreadable user address fails ObReferenceObjectByName and leaves nothing allocated
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/ob/oblifetime.c"
#include "ntos/ob/obreference.c"
#include <hostrt.h>
#include <sys/mman.h>
#include <unistd.h>

static GENERAL_LOOKASIDE NameBuffers;
static PVOID UserBase;
static ULONG Lookups;

NTSTATUS NTAPI SeCreateAccessState(PACCESS_STATE AccessState, PAUX_ACCESS_DATA AuxData, ACCESS_MASK Access, PGENERIC_MAPPING GenericMapping)
{
    (void)AccessState; (void)AuxData; (void)Access; (void)GenericMapping;
    return STATUS_SUCCESS;
}

VOID NTAPI SeDeleteAccessState(PACCESS_STATE AccessState) { (void)AccessState; }

NTSTATUS NTAPI ObpLookupObjectName(HANDLE RootHandle, PUNICODE_STRING ObjectName, ULONG Attributes, POBJECT_TYPE ObjectType,
                                   KPROCESSOR_MODE AccessMode, PVOID ParseContext, PSECURITY_QUALITY_OF_SERVICE Qos,
                                   PVOID InsertObject, PACCESS_STATE AccessState, POBP_LOOKUP_CONTEXT Context, PVOID *FoundObject,
                                   PBOOLEAN AccessChecked)
{
    (void)RootHandle; (void)Attributes; (void)ObjectType; (void)AccessMode; (void)ParseContext; (void)Qos;
    (void)InsertObject; (void)AccessState; (void)Context;
    HOST_CHECK(ObjectName->Length == 4 && ObjectName->Buffer[0] == L'\\' && ObjectName->Buffer[1] == L'P');
    HOST_CHECK_MSG(ObjectName->Buffer[2] == UNICODE_NULL, "the captured name is not terminated");
    Lookups++;
    *FoundObject = ObjectName;
    *AccessChecked = FALSE;
    return STATUS_SUCCESS;
}

static NTSTATUS Reference(PUNICODE_STRING Name)
{
    static OBJECT_TYPE Type;
    PVOID Object;

    return ObReferenceObjectByName(Name, 0, NULL, 1, &Type, UserMode, NULL, &Object);
}

static LONG Outstanding(VOID)
{
    return (LONG)(HostPoolAllocations - HostPoolFrees);
}

int main(void)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\P"), Empty = { 0 }, Unreadable = { 4, 6, NULL };
    PKPRCB Prcb = KeGetCurrentPrcb();
    SIZE_T PageSize = (SIZE_T)sysconf(_SC_PAGESIZE);

    /* The name lists as ObpBindLookasideLists leaves them, keeping nothing so every buffer is a pool allocation */
    InitializeSListHead(&NameBuffers.ListHead);
    NameBuffers.Type = PagedPool;
    NameBuffers.Size = OBP_NAME_LOOKASIDE_MAX_SIZE;
    NameBuffers.Tag = 'mNbO';
    NameBuffers.Allocate = ExAllocatePoolWithTag;
    NameBuffers.Free = ExFreePool;
    Prcb->PPLookasideList[LookasideNameBufferList].L = &NameBuffers;
    Prcb->PPLookasideList[LookasideNameBufferList].P = &NameBuffers;

    UserBase = mmap(NULL, 2 * PageSize, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(UserBase != MAP_FAILED);
    Unreadable.Buffer = UserBase;

    HOST_CHECK(Reference(&Name) == STATUS_SUCCESS && Lookups == 1);
    HOST_CHECK(Reference(NULL) == STATUS_OBJECT_NAME_INVALID);
    HOST_CHECK(Reference(&Empty) == STATUS_OBJECT_NAME_INVALID);
    HOST_CHECK_MSG(Reference(&Unreadable) == STATUS_ACCESS_VIOLATION, "a name in an unreadable buffer did not fail");
    HOST_CHECK_MSG(Reference(UserBase) == STATUS_ACCESS_VIOLATION, "an unreadable name descriptor did not fail");
    HOST_CHECK(Lookups == 1);
    HOST_CHECK_MSG(Outstanding() == 0, "%d name buffers left allocated", (int)Outstanding());
    return HOST_CHECK_DONE();
}
