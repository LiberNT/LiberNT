/*
 * ReactOS MARTA provider
 * Copyright (C) 2005 - 2006 ReactOS Team
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */
/*
 * PROJECT:     LiberNT MARTA provider
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Inherited and protected DACLs of files
 * COPYRIGHT:   Copyright 2005-2006 ReactOS Team
 *              Copyright 2026 LiberNT
 */

#include "ntmarta.h"

#define NDEBUG
#include <debug.h>

static BOOLEAN
AccpIsSameAce(PACE_HEADER First, PACE_HEADER Second)
{
    return First->AceType == Second->AceType &&
           ((First->AceFlags ^ Second->AceFlags) & ~INHERITED_ACE) == 0 &&
           First->AceSize == Second->AceSize &&
           !memcmp(First + 1, Second + 1, First->AceSize - sizeof(*First));
}

static BOOLEAN
AccpHoldsAce(PACL Acl, PACE_HEADER Ace)
{
    PACE_HEADER Other;
    ULONG Index;

    for (Index = 0; Index < Acl->AceCount; ++Index)
    {
        if (NT_SUCCESS(RtlGetAce(Acl, Index, (PVOID *)&Other)) && AccpIsSameAce(Other, Ace))
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN
AccpHoldsInheritedAce(PACL Acl)
{
    PACE_HEADER Ace;
    ULONG Index;

    for (Index = 0; Index < Acl->AceCount; ++Index)
    {
        if (NT_SUCCESS(RtlGetAce(Acl, Index, (PVOID *)&Ace)) && (Ace->AceFlags & INHERITED_ACE))
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN
AccpChangesOrder(PACL Acl, PACL Expected)
{
    BOOLEAN Allowed = FALSE, InheritedDenied = FALSE, Inherited;
    ACCESS_MODE Mode;
    PACE_HEADER Ace;
    ULONG Index;

    for (Index = 0; Index < Acl->AceCount; ++Index)
    {
        if (!NT_SUCCESS(RtlGetAce(Acl, Index, (PVOID *)&Ace)))
            continue;
        Mode = AccpGetAceAccessMode(Ace);
        Inherited = AccpHoldsAce(Expected, Ace);
        if (Mode == DENY_ACCESS)
        {
            if (Allowed)
                return TRUE;
            InheritedDenied |= Inherited;
        }
        else if (Mode == GRANT_ACCESS)
        {
            if (InheritedDenied && !Inherited)
                return TRUE;
            Allowed = TRUE;
        }
    }
    return FALSE;
}

static NTSTATUS
AccpRemoveCoveredAces(PACL Acl)
{
    const ULONG Fixed = FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart);
    PACCESS_ALLOWED_ACE Ace, Other;
    ULONG Index, Earlier;
    BOOLEAN Effective;
    UCHAR Propagated;
    NTSTATUS Status;

    for (Index = 0; Index < Acl->AceCount;)
    {
        Status = RtlGetAce(Acl, Index, (PVOID *)&Ace);
        if (!NT_SUCCESS(Status)) return Status;
        ASSERT(Ace->Header.AceSize >= Fixed);
        Effective = !(Ace->Header.AceFlags & INHERIT_ONLY_ACE);
        Propagated = Ace->Header.AceFlags & (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE);
        for (Earlier = 0; Earlier < Index; ++Earlier)
        {
            Status = RtlGetAce(Acl, Earlier, (PVOID *)&Other);
            if (!NT_SUCCESS(Status)) return Status;
            if (Other->Header.AceType != Ace->Header.AceType ||
                Other->Header.AceSize != Ace->Header.AceSize ||
                (Ace->Mask & ~Other->Mask) ||
                memcmp(&Other->SidStart, &Ace->SidStart, Ace->Header.AceSize - Fixed)) continue;
            if (!(Other->Header.AceFlags & INHERIT_ONLY_ACE)) Effective = FALSE;
            if (!(Other->Header.AceFlags & NO_PROPAGATE_INHERIT_ACE) ||
                (Ace->Header.AceFlags & NO_PROPAGATE_INHERIT_ACE))
                Propagated &= ~Other->Header.AceFlags;
        }
        if (!Effective && !Propagated)
        {
            Status = RtlDeleteAce(Acl, Index);
            if (!NT_SUCCESS(Status)) return Status;
            continue;
        }
        if (!Effective) Ace->Header.AceFlags |= INHERIT_ONLY_ACE;
        ++Index;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
AccpMarkInheritedAces(PACL Acl, PACL Expected, PACL *Marked, PBOOLEAN Protected)
{
    PACE_HEADER Ace;
    ULONG Index, Pass;
    NTSTATUS Status;
    PACL Result;

    *Marked = NULL;
    Status = AccpRemoveCoveredAces(Expected);
    if (!NT_SUCCESS(Status)) return Status;
    *Protected = AccpChangesOrder(Acl, Expected);
    for (Index = 0; Index < Expected->AceCount && !*Protected; ++Index)
    {
        Status = RtlGetAce(Expected, Index, (PVOID *)&Ace);
        if (!NT_SUCCESS(Status)) return Status;
        *Protected = !AccpHoldsAce(Acl, Ace);
    }
    if (*Protected) return STATUS_SUCCESS;

    Result = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Acl->AclSize);
    if (!Result) return STATUS_INSUFFICIENT_RESOURCES;
    Status = RtlCreateAcl(Result, Acl->AclSize, Acl->AclRevision);
    for (Pass = 0; Pass < 2 && NT_SUCCESS(Status); ++Pass)
    {
        for (Index = 0; Index < Acl->AceCount && NT_SUCCESS(Status); ++Index)
        {
            Status = RtlGetAce(Acl, Index, (PVOID *)&Ace);
            if (!NT_SUCCESS(Status)) break;
            ASSERT(!(Ace->AceFlags & INHERITED_ACE));
            if (AccpHoldsAce(Expected, Ace) != (Pass != 0)) continue;
            if (Pass && AccpHoldsAce(Result, Ace)) continue;
            Status = RtlAddAce(Result, Acl->AclRevision, MAXULONG, Ace, Ace->AceSize);
            if (!NT_SUCCESS(Status) || !Pass) continue;
            Status = RtlGetAce(Result, Result->AceCount - 1, (PVOID *)&Ace);
            if (NT_SUCCESS(Status)) Ace->AceFlags |= INHERITED_ACE;
        }
    }
    if (!NT_SUCCESS(Status))
    {
        HeapFree(GetProcessHeap(), 0, Result);
        return Status;
    }
    ASSERT(Result->AceCount <= Acl->AceCount);
    *Marked = Result;
    return STATUS_SUCCESS;
}

static BOOLEAN
AccpHasParentDirectory(HANDLE Handle)
{
    struct
    {
        ULONG Length;
        WCHAR Name[2];
    } FileName;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    Status = NtQueryInformationFile(Handle, &IoStatus, &FileName,
                                    sizeof(FileName), FileNameInformation);
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_OVERFLOW)
        return FALSE;
    return FileName.Length > sizeof(WCHAR) && !(FileName.Length % sizeof(WCHAR)) &&
           FileName.Name[0] == L'\\' && FileName.Name[1] != L':';
}

static BOOLEAN
AccpIsObjectNameValid(POBJECT_NAME_INFORMATION Name, ULONG Capacity)
{
    ULONG_PTR Offset = (ULONG_PTR)Name->Name.Buffer - (ULONG_PTR)Name;
    ULONG Index;

    if (!Name->Name.Length || (Name->Name.Length % sizeof(WCHAR)) ||
        (ULONG_PTR)Name->Name.Buffer < (ULONG_PTR)Name + sizeof(*Name) ||
        Offset > Capacity || Name->Name.Length > Capacity - Offset ||
        Name->Name.Buffer[0] != L'\\')
        return FALSE;
    for (Index = 0; Index < Name->Name.Length / sizeof(WCHAR); ++Index)
    {
        if (Name->Name.Buffer[Index] == L':')
            return FALSE;
    }
    return TRUE;
}

static NTSTATUS
AccpQueryObjectName(HANDLE Handle, POBJECT_NAME_INFORMATION *Name)
{
    ULONG Length = 0, Capacity, Attempt;
    NTSTATUS Status;

    *Name = NULL;
    Status = NtQueryObject(Handle, ObjectNameInformation, NULL, 0, &Length);
    for (Attempt = 0; Attempt < 3 &&
         (Status == STATUS_INFO_LENGTH_MISMATCH || Status == STATUS_BUFFER_TOO_SMALL ||
          Status == STATUS_BUFFER_OVERFLOW); ++Attempt)
    {
        if (Length < sizeof(**Name)) return STATUS_OBJECT_NAME_INVALID;
        Capacity = Length;
        *Name = HeapAlloc(GetProcessHeap(), 0, Capacity);
        if (!*Name) return STATUS_NO_MEMORY;
        Status = NtQueryObject(Handle, ObjectNameInformation, *Name, Capacity, &Length);
        if (NT_SUCCESS(Status) && AccpIsObjectNameValid(*Name, Capacity)) return Status;
        HeapFree(GetProcessHeap(), 0, *Name);
        *Name = NULL;
    }
    return NT_SUCCESS(Status) ? STATUS_OBJECT_NAME_INVALID : Status;
}

static NTSTATUS
AccpQueryDirectorySecurity(PUNICODE_STRING Name, PSECURITY_DESCRIPTOR *Descriptor)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Directory;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Directory, READ_CONTROL, &Attributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_DIRECTORY_FILE);
    if (!NT_SUCCESS(Status)) return Status;
    Status = AccpQueryFileSecurity(Directory, DACL_SECURITY_INFORMATION, Descriptor);
    NtClose(Directory);
    return Status;
}

static NTSTATUS
AccpQueryParentSecurity(HANDLE Handle, PSECURITY_DESCRIPTOR *Parent)
{
    POBJECT_NAME_INFORMATION Name;
    UNICODE_STRING ParentName;
    NTSTATUS Status;

    *Parent = NULL;
    Status = AccpQueryObjectName(Handle, &Name);
    if (Status == STATUS_NO_MEMORY) return Status;
    if (!NT_SUCCESS(Status)) return STATUS_SUCCESS;

    ParentName = Name->Name;
    while (ParentName.Length && ParentName.Buffer[ParentName.Length / sizeof(WCHAR) - 1] == L'\\')
        ParentName.Length -= sizeof(WCHAR);
    while (ParentName.Length && ParentName.Buffer[ParentName.Length / sizeof(WCHAR) - 1] != L'\\')
        ParentName.Length -= sizeof(WCHAR);
    if (ParentName.Length && !NT_SUCCESS(AccpQueryDirectorySecurity(&ParentName, Parent)))
        *Parent = NULL;
    HeapFree(GetProcessHeap(), 0, Name);
    return STATUS_SUCCESS;
}

static NTSTATUS
AccpPublishDescriptor(PSECURITY_DESCRIPTOR Absolute, PSECURITY_DESCRIPTOR *Descriptor)
{
    PSECURITY_DESCRIPTOR Published;
    ULONG Length = 0;
    NTSTATUS Status;

    Status = RtlAbsoluteToSelfRelativeSD(Absolute, NULL, &Length);
    if (Status != STATUS_BUFFER_TOO_SMALL) return Status;
    Published = LocalAlloc(LMEM_FIXED, Length);
    if (!Published) return STATUS_NO_MEMORY;
    Status = RtlAbsoluteToSelfRelativeSD(Absolute, Published, &Length);
    if (!NT_SUCCESS(Status))
    {
        LocalFree(Published);
        return Status;
    }
    LocalFree(*Descriptor);
    *Descriptor = Published;
    return Status;
}

static NTSTATUS
AccpPublishInheritance(PSECURITY_DESCRIPTOR Inherited,
                       PISECURITY_DESCRIPTOR Result,
                       PSECURITY_DESCRIPTOR *Descriptor)
{
    BOOLEAN Present, Defaulted, Protected;
    PACL Expected, Marked;
    NTSTATUS Status;

    Status = RtlGetDaclSecurityDescriptor(Inherited, &Present, &Expected, &Defaulted);
    if (!NT_SUCCESS(Status)) return Status;
    if (!Present || !Expected) return STATUS_SUCCESS;
    Status = AccpMarkInheritedAces(Result->Dacl, Expected, &Marked, &Protected);
    if (!NT_SUCCESS(Status)) return Status;
    ASSERT(Protected == (Marked == NULL));
    if (Protected)
        Result->Control |= SE_DACL_PROTECTED;
    else
        Result->Dacl = Marked;
    Status = AccpPublishDescriptor(Result, Descriptor);
    HeapFree(GetProcessHeap(), 0, Marked);
    return Status;
}

static NTSTATUS
AccpProjectInheritance(PSECURITY_DESCRIPTOR Parent,
                       PACL Dacl,
                       BOOLEAN Directory,
                       PSECURITY_DESCRIPTOR *Descriptor)
{
    GENERIC_MAPPING Mapping = {FILE_GENERIC_READ, FILE_GENERIC_WRITE,
                               FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
    PSECURITY_DESCRIPTOR Inherited = NULL;
    SECURITY_DESCRIPTOR Creator, Result;
    SECURITY_DESCRIPTOR_CONTROL Control;
    BOOLEAN Present, Defaulted;
    ULONG Revision;
    NTSTATUS Status;

    Status = RtlGetControlSecurityDescriptor(*Descriptor, &Control, &Revision);
    if (!NT_SUCCESS(Status)) return Status;
    ASSERT(!(Control & (SE_DACL_AUTO_INHERITED | SE_DACL_PROTECTED)));
    RtlCreateSecurityDescriptor(&Result, SECURITY_DESCRIPTOR_REVISION);
    Result.Control = Control & ~SE_SELF_RELATIVE;
    Result.Sbz1 = ((PISECURITY_DESCRIPTOR)*Descriptor)->Sbz1;
    Result.Dacl = Dacl;
    Status = RtlGetOwnerSecurityDescriptor(*Descriptor, &Result.Owner, &Defaulted);
    if (!NT_SUCCESS(Status)) return Status;
    Status = RtlGetGroupSecurityDescriptor(*Descriptor, &Result.Group, &Defaulted);
    if (!NT_SUCCESS(Status)) return Status;
    Status = RtlGetSaclSecurityDescriptor(*Descriptor, &Present, &Result.Sacl, &Defaulted);
    if (!NT_SUCCESS(Status)) return Status;

    RtlCreateSecurityDescriptor(&Creator, SECURITY_DESCRIPTOR_REVISION);
    Creator.Owner = Result.Owner;
    Creator.Group = Result.Group;
    Creator.Control |= SE_SACL_PRESENT | SE_SACL_PROTECTED;
    Status = RtlNewSecurityObjectEx(Parent, &Creator, &Inherited, NULL, Directory,
                                    SEF_DACL_AUTO_INHERIT | SEF_AVOID_OWNER_CHECK |
                                    SEF_AVOID_PRIVILEGE_CHECK | SEF_AVOID_OWNER_RESTRICTION,
                                    NULL, &Mapping);
    if (Status == STATUS_NOT_IMPLEMENTED) return STATUS_SUCCESS;
    if (!NT_SUCCESS(Status)) return Status;
    Status = AccpPublishInheritance(Inherited, &Result, Descriptor);
    RtlDeleteSecurityObject(&Inherited);
    return Status;
}

DWORD
AccpProjectFileSecurity(HANDLE Handle, PSECURITY_DESCRIPTOR *Descriptor)
{
    PSECURITY_DESCRIPTOR Parent;
    SECURITY_DESCRIPTOR_CONTROL Control;
    FILE_BASIC_INFORMATION Basic;
    IO_STATUS_BLOCK IoStatus;
    BOOLEAN Present, Defaulted;
    ULONG Revision;
    NTSTATUS Status;
    PACL Dacl;

    Status = RtlGetControlSecurityDescriptor(*Descriptor, &Control, &Revision);
    if (!NT_SUCCESS(Status)) return RtlNtStatusToDosError(Status);
    if (Control & (SE_DACL_AUTO_INHERITED | SE_DACL_PROTECTED))
        return ERROR_SUCCESS;
    Status = RtlGetDaclSecurityDescriptor(*Descriptor, &Present, &Dacl, &Defaulted);
    if (!NT_SUCCESS(Status)) return RtlNtStatusToDosError(Status);
    if (!Present || !Dacl || AccpHoldsInheritedAce(Dacl)) return ERROR_SUCCESS;

    Status = NtQueryInformationFile(Handle, &IoStatus, &Basic,
                                    sizeof(Basic), FileBasicInformation);
    if (Status == STATUS_ACCESS_DENIED)
        return RtlNtStatusToDosError(RtlSetControlSecurityDescriptor(*Descriptor,
                                      SE_DACL_PROTECTED, SE_DACL_PROTECTED));
    if (!NT_SUCCESS(Status) || !AccpHasParentDirectory(Handle)) return ERROR_SUCCESS;

    Status = AccpQueryParentSecurity(Handle, &Parent);
    if (!NT_SUCCESS(Status)) return RtlNtStatusToDosError(Status);
    if (!Parent) return ERROR_SUCCESS;
    Status = AccpProjectInheritance(Parent, Dacl,
                                    !!(Basic.FileAttributes & FILE_ATTRIBUTE_DIRECTORY),
                                    Descriptor);
    HeapFree(GetProcessHeap(), 0, Parent);
    return RtlNtStatusToDosError(Status);
}

static NTSTATUS
AccpBuildProtectedFileDacl(HANDLE Handle,
                           PSECURITY_DESCRIPTOR Descriptor,
                           PACL Dacl,
                           PSECURITY_DESCRIPTOR *Built)
{
    GENERIC_MAPPING Mapping = {FILE_GENERIC_READ, FILE_GENERIC_WRITE,
                               FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
    PSECURITY_DESCRIPTOR Current;
    SECURITY_DESCRIPTOR Creator;
    FILE_STANDARD_INFORMATION Standard;
    IO_STATUS_BLOCK IoStatus;
    BOOLEAN Defaulted;
    NTSTATUS Status;

    *Built = NULL;
    Status = NtQueryInformationFile(Handle, &IoStatus, &Standard,
                                    sizeof(Standard), FileStandardInformation);
    if (!NT_SUCCESS(Status)) return Status;
    Status = AccpQueryFileSecurity(Handle, OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION,
                                  &Current);
    if (!NT_SUCCESS(Status)) return Status;
    RtlCreateSecurityDescriptor(&Creator, SECURITY_DESCRIPTOR_REVISION);
    Status = RtlGetOwnerSecurityDescriptor(Descriptor, &Creator.Owner, &Defaulted);
    if (NT_SUCCESS(Status) && !Creator.Owner)
        Status = RtlGetOwnerSecurityDescriptor(Current, &Creator.Owner, &Defaulted);
    if (NT_SUCCESS(Status))
        Status = RtlGetGroupSecurityDescriptor(Descriptor, &Creator.Group, &Defaulted);
    if (NT_SUCCESS(Status) && !Creator.Group)
        Status = RtlGetGroupSecurityDescriptor(Current, &Creator.Group, &Defaulted);
    if (NT_SUCCESS(Status))
    {
        Creator.Dacl = Dacl;
        Creator.Control |= SE_DACL_PRESENT | SE_DACL_PROTECTED | SE_SACL_PRESENT | SE_SACL_PROTECTED;
        Status = RtlNewSecurityObjectEx(NULL, &Creator, Built, NULL, Standard.Directory,
                                        SEF_DACL_AUTO_INHERIT | SEF_AVOID_OWNER_CHECK |
                                        SEF_AVOID_PRIVILEGE_CHECK | SEF_AVOID_OWNER_RESTRICTION,
                                        NULL, &Mapping);
    }
    HeapFree(GetProcessHeap(), 0, Current);
    return Status;
}

NTSTATUS
AccpSetProtectedFileDacl(HANDLE Handle,
                         SECURITY_INFORMATION Information,
                         PSECURITY_DESCRIPTOR Descriptor)
{
    PSECURITY_DESCRIPTOR Built = NULL;
    SECURITY_DESCRIPTOR Result;
    SECURITY_DESCRIPTOR_CONTROL Control;
    BOOLEAN Present, Defaulted;
    ULONG Revision;
    NTSTATUS Status;

    ASSERT(Information & DACL_SECURITY_INFORMATION);
    ASSERT(!(Information & UNPROTECTED_DACL_SECURITY_INFORMATION));
    Status = RtlCreateSecurityDescriptor(&Result, SECURITY_DESCRIPTOR_REVISION);
    if (!NT_SUCCESS(Status)) return Status;
    Status = RtlGetControlSecurityDescriptor(Descriptor, &Control, &Revision);
    if (!NT_SUCCESS(Status)) return Status;
    Result.Control = (Control & ~SE_SELF_RELATIVE) |
                     SE_DACL_AUTO_INHERIT_REQ | SE_DACL_AUTO_INHERITED | SE_DACL_PROTECTED;
    Result.Sbz1 = ((PISECURITY_DESCRIPTOR)Descriptor)->Sbz1;
    Status = RtlGetOwnerSecurityDescriptor(Descriptor, &Result.Owner, &Defaulted);
    if (!NT_SUCCESS(Status)) return Status;
    Status = RtlGetGroupSecurityDescriptor(Descriptor, &Result.Group, &Defaulted);
    if (!NT_SUCCESS(Status)) return Status;
    Status = RtlGetDaclSecurityDescriptor(Descriptor, &Present, &Result.Dacl, &Defaulted);
    if (!NT_SUCCESS(Status)) return Status;
    Status = RtlGetSaclSecurityDescriptor(Descriptor, &Present, &Result.Sacl, &Defaulted);
    if (!NT_SUCCESS(Status)) return Status;
    ASSERT(Result.Control & SE_DACL_PRESENT);
    if (Result.Dacl)
    {
        Status = AccpBuildProtectedFileDacl(Handle, Descriptor, Result.Dacl, &Built);
        if (NT_SUCCESS(Status))
            Status = RtlGetDaclSecurityDescriptor(Built, &Present, &Result.Dacl, &Defaulted);
        else if (Status == STATUS_ACCESS_DENIED || Status == STATUS_NOT_IMPLEMENTED)
            Status = STATUS_SUCCESS;
        if (!NT_SUCCESS(Status))
        {
            if (Built) RtlDeleteSecurityObject(&Built);
            return Status;
        }
    }
    Status = NtSetSecurityObject(Handle, Information, &Result);
    if (Built) RtlDeleteSecurityObject(&Built);
    return Status;
}
