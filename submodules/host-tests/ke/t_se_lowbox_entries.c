/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Low box numbers and shared handles: who shares an entry, when it goes, and what a failed allocation leaves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

static LONG Held, Regions;

static VOID TakeLock(PEX_PUSH_LOCK Lock);
static VOID DropLock(PEX_PUSH_LOCK Lock);

#undef KeEnterCriticalRegion
#undef KeLeaveCriticalRegion
#define KeEnterCriticalRegion() Regions++
#define KeLeaveCriticalRegion() Regions--
#define ExAcquirePushLockExclusive TakeLock
#define ExReleasePushLockExclusive DropLock

#include "ntos/se/selowbox.c"
#include <hostrt.h>
#include <stdlib.h>

static LONG Blocks, FailAt = -1, OpenHandles;

static PVOID Take(SIZE_T Size)
{
    if (FailAt == 0) return NULL;
    if (FailAt > 0) FailAt--;
    Blocks++;
    return malloc(Size);
}

static VOID Give(PVOID P) { HOST_CHECK(P != NULL); Blocks--; free(P); }

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag) { return Take(NumberOfBytes); }
VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag) { Give(P); }
VOID FASTCALL CHECK_PAGED_CODE_RTL(char *File, int Line) { }
PVOID NTAPI RtlpAllocateMemory(ULONG Bytes, ULONG Tag) { return Take(Bytes); }
VOID NTAPI RtlpFreeMemory(PVOID Mem, ULONG Tag) { Give(Mem); }

static VOID TakeLock(PEX_PUSH_LOCK Lock) { HOST_CHECK(Regions == 1); HOST_CHECK(Held == 0); Held++; }
static VOID DropLock(PEX_PUSH_LOCK Lock) { HOST_CHECK(Regions == 1); HOST_CHECK(Held == 1); Held--; }

static WCHAR Lower(WCHAR Char) { return Char >= 'A' && Char <= 'Z' ? Char + 32 : Char; }

VOID NTAPI RtlInitUnicodeString(PUNICODE_STRING String, PCWSTR Source)
{
    String->Buffer = (PWSTR)Source;
    for (String->Length = 0; Source[String->Length / sizeof(WCHAR)]; String->Length += sizeof(WCHAR));
    String->MaximumLength = String->Length + sizeof(WCHAR);
}

BOOLEAN NTAPI RtlEqualUnicodeString(PCUNICODE_STRING A, PCUNICODE_STRING B, BOOLEAN IgnoreCase)
{
    ULONG i;

    HOST_CHECK(IgnoreCase);
    for (i = 0; i < A->Length / sizeof(WCHAR) && A->Length == B->Length; i++)
        if (Lower(A->Buffer[i]) != Lower(B->Buffer[i])) return FALSE;
    return A->Length == B->Length;
}

NTSTATUS NTAPI RtlHashUnicodeString(PCUNICODE_STRING String, BOOLEAN IgnoreCase, ULONG Algorithm, PULONG Hash)
{
    ULONG i;

    HOST_CHECK(IgnoreCase);
    for (*Hash = 0, i = 0; i < String->Length / sizeof(WCHAR); i++) *Hash = *Hash * 65599 + Lower(String->Buffer[i]);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object, POBJECT_HANDLE_INFORMATION Info)
{
    *Object = Handle;
    return Handle == (HANDLE)0xBAD ? STATUS_INVALID_HANDLE : STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { return 1; }

NTSTATUS NTAPI ObOpenObjectByPointer(PVOID Object, ULONG Attributes, PACCESS_STATE State, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PHANDLE Handle)
{
    HOST_CHECK(Held == 0);
    HOST_CHECK(Attributes == OBJ_KERNEL_HANDLE);
    OpenHandles++;
    *Handle = Object;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObCloseHandle(HANDLE Handle, KPROCESSOR_MODE Mode)
{
    HOST_CHECK(Held == 0);
    HOST_CHECK(Mode == KernelMode);
    OpenHandles--;
    return STATUS_SUCCESS;
}

static SID First = {1, 1, SECURITY_APP_PACKAGE_AUTHORITY, {7}}, Second = {1, 1, SECURITY_APP_PACKAGE_AUTHORITY, {8}};
static SEP_LOGON_SESSION_REFERENCES Logon, Other;

static NTSTATUS Get(PSEP_LOGON_SESSION_REFERENCES Session, PSID Sid, ULONG Count, PSEP_CACHED_HANDLES_ENTRY *Entry)
{
    HANDLE Handles[2] = {(HANDLE)0x10, (HANDLE)0x14};
    SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR Descriptor = {SepCachedHandlesEntryLowbox};

    Descriptor.PackageSid = Sid;
    return SepReferenceCachedHandles(Session, &Descriptor, Count, Handles, UserMode, Entry);
}

static NTSTATUS GetPrefix(PWSTR Prefix, PSEP_CACHED_HANDLES_ENTRY *Entry)
{
    SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR Descriptor = {SepCachedHandlesEntryBnoIsolation};

    RtlInitUnicodeString(&Descriptor.IsolationPrefix, Prefix);
    return SepReferenceCachedHandles(&Logon, &Descriptor, 0, NULL, KernelMode, Entry);
}

static VOID TestNumbers(VOID)
{
    PSEP_LOWBOX_NUMBER_ENTRY A, B, C, D;

    HOST_CHECK(SepReferenceLowboxNumber(1, &First, &A) == STATUS_SUCCESS);
    HOST_CHECK(SepReferenceLowboxNumber(1, &Second, &B) == STATUS_SUCCESS);
    HOST_CHECK(SepReferenceLowboxNumber(2, &Second, &C) == STATUS_SUCCESS);
    HOST_CHECK(A->LowboxNumber == 1);
    HOST_CHECK(B->LowboxNumber == 2);
    HOST_CHECK(C->LowboxNumber == 1);
    HOST_CHECK(SepReferenceLowboxNumber(1, &First, &D) == STATUS_SUCCESS);
    HOST_CHECK(D == A);
    SepShareLowboxNumber(A);
    HOST_CHECK(A->ReferenceCount == 3);
    SepDereferenceLowboxNumber(A);
    SepDereferenceLowboxNumber(A);
    HOST_CHECK(A->LowboxNumber == 1);
    SepDereferenceLowboxNumber(A);
    HOST_CHECK(SepReferenceLowboxNumber(1, &First, &A) == STATUS_SUCCESS);
    HOST_CHECK(A->LowboxNumber == 1);
    SepDereferenceLowboxNumber(A);
    SepDereferenceLowboxNumber(B);
    SepDereferenceLowboxNumber(C);
    HOST_CHECK(Blocks == 0);

    FailAt = 0;
    HOST_CHECK(SepReferenceLowboxNumber(1, &First, &A) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(A == NULL);
    FailAt = -1;
    HOST_CHECK(IsListEmpty(&SepLowboxNumbers));
}

static VOID TestHandles(VOID)
{
    SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR Descriptor = {SepCachedHandlesEntryLowbox};
    HANDLE Bad[2] = {(HANDLE)0x10, (HANDLE)0xBAD};
    PSEP_CACHED_HANDLES_ENTRY A, B, C;
    LONG Fail;

    HOST_CHECK(Get(&Logon, &First, 0, &A) == STATUS_SUCCESS);
    HOST_CHECK(OpenHandles == 0);
    HOST_CHECK(Get(&Logon, &First, 1, &B) == STATUS_SUCCESS);
    HOST_CHECK(B == A);
    HOST_CHECK(OpenHandles == 1);
    HOST_CHECK(Get(&Logon, &First, 2, &C) == STATUS_SUCCESS);
    HOST_CHECK(C == A);
    HOST_CHECK(OpenHandles == 1);
    HOST_CHECK(A->ReferenceCount == 3);

    HOST_CHECK(Get(&Logon, &Second, 1, &B) == STATUS_SUCCESS);
    HOST_CHECK(B != A);
    HOST_CHECK(Get(&Other, &First, 2, &C) == STATUS_SUCCESS);
    HOST_CHECK(C != A);
    HOST_CHECK(OpenHandles == 4);

    Descriptor.PackageSid = &First;
    HOST_CHECK(SepReferenceCachedHandles(&Logon, &Descriptor, 2, Bad, UserMode, &(PSEP_CACHED_HANDLES_ENTRY){NULL}) == STATUS_INVALID_HANDLE);
    HOST_CHECK(OpenHandles == 4);
    HOST_CHECK(A->ReferenceCount == 3);

    SepShareCachedHandles(&Logon, A);
    SepDereferenceCachedHandles(&Logon, A);
    SepDereferenceCachedHandles(&Logon, A);
    SepDereferenceCachedHandles(&Logon, A);
    HOST_CHECK(OpenHandles == 4);
    SepDereferenceCachedHandles(&Logon, A);
    HOST_CHECK(OpenHandles == 3);
    SepDereferenceCachedHandles(&Logon, B);
    SepDereferenceCachedHandles(&Other, C);
    HOST_CHECK(OpenHandles == 0);
    HOST_CHECK(Logon.CachedHandlesTable.HashTable->NumEntries == 0);
    SepDeleteCachedHandlesTable(&Logon.CachedHandlesTable);
    SepDeleteCachedHandlesTable(&Other.CachedHandlesTable);
    SepDeleteCachedHandlesTable(&Other.CachedHandlesTable);
    HOST_CHECK(Blocks == 0);

    for (Fail = 0; Fail < 5; Fail++)
    {
        FailAt = Fail;
        HOST_CHECK(Get(&Logon, &First, 1, &A) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(A == NULL);
        HOST_CHECK(OpenHandles == 0);
        FailAt = -1;
        SepDeleteCachedHandlesTable(&Logon.CachedHandlesTable);
        HOST_CHECK(Blocks == 0);
    }
    FailAt = 5;
    HOST_CHECK(Get(&Logon, &First, 1, &A) == STATUS_SUCCESS);
    FailAt = -1;
    SepDereferenceCachedHandles(&Logon, A);
}

static VOID TestPrefixes(VOID)
{
    PSEP_CACHED_HANDLES_ENTRY A, B, C, D;

    HOST_CHECK(GetPrefix(L"pfxA", &A) == STATUS_SUCCESS);
    HOST_CHECK(GetPrefix(L"pfxa", &B) == STATUS_SUCCESS);
    HOST_CHECK(GetPrefix(L"pfxB", &C) == STATUS_SUCCESS);
    HOST_CHECK(Get(&Logon, &First, 0, &D) == STATUS_SUCCESS);
    HOST_CHECK(A == B);
    HOST_CHECK(A != C);
    HOST_CHECK(D != A);
    HOST_CHECK(A->EntryDescriptor.IsolationPrefix.Length == 8);
    HOST_CHECK(A->EntryDescriptor.IsolationPrefix.Buffer[3] == 'A');
    HOST_CHECK(A->EntryDescriptor.IsolationPrefix.Buffer[4] == 0);
    SepDereferenceCachedHandles(&Logon, A);
    SepDereferenceCachedHandles(&Logon, B);
    SepDereferenceCachedHandles(&Logon, C);
    SepDereferenceCachedHandles(&Logon, D);
    SepDeleteCachedHandlesTable(&Logon.CachedHandlesTable);
    HOST_CHECK(Blocks == 0);
}

int main(void)
{
    TestNumbers();
    TestHandles();
    TestPrefixes();
    HOST_CHECK(Held == 0);
    HOST_CHECK(Regions == 0);
    return HOST_CHECK_DONE();
}
