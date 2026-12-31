/*
 * COPYRIGHT:         See COPYING in the top level directory
 * PROJECT:           ReactOS system libraries
 * PURPOSE:           Security descriptor functions
 * FILE:              lib/rtl/sd.c
 * PROGRAMER:         David Welch <welch@cwcom.net>
 * COPYRIGHT:         Copyright 2026 LiberNT
 */

#include <rtl.h>
#define NDEBUG
#include <debug.h>

#define RTLP_SETTABLE_CONTROL \
    (SE_DACL_UNTRUSTED | SE_SERVER_SECURITY | SE_DACL_AUTO_INHERIT_REQ | SE_SACL_AUTO_INHERIT_REQ | \
     SE_DACL_AUTO_INHERITED | SE_SACL_AUTO_INHERITED | SE_DACL_PROTECTED | SE_SACL_PROTECTED)

typedef struct _RTLP_SD_PARTS
{
    PSID Owner;
    PSID Group;
    PACL Sacl;
    PACL Dacl;
    ULONG OwnerSize;
    ULONG GroupSize;
    ULONG SaclSize;
    ULONG DaclSize;
} RTLP_SD_PARTS, *PRTLP_SD_PARTS;

C_ASSERT(RTLP_SETTABLE_CONTROL == 0x3FC0);
C_ASSERT(sizeof(SECURITY_DESCRIPTOR_RELATIVE) == 20);
C_ASSERT(FIELD_OFFSET(SECURITY_DESCRIPTOR_RELATIVE, Control) == FIELD_OFFSET(SECURITY_DESCRIPTOR, Control));

FORCEINLINE
BOOLEAN
RtlpIsSelfRelative(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor)
{
    return (((PISECURITY_DESCRIPTOR)SecurityDescriptor)->Control & SE_SELF_RELATIVE) != 0;
}

FORCEINLINE
PVOID
RtlpRelativePart(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ ULONG Offset)
{
    return Offset ? (PUCHAR)SecurityDescriptor + Offset : NULL;
}

static
VOID
RtlpGetParts(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Out_ PRTLP_SD_PARTS Parts)
{
    PISECURITY_DESCRIPTOR_RELATIVE Relative = SecurityDescriptor;
    PISECURITY_DESCRIPTOR Absolute = SecurityDescriptor;

    RtlZeroMemory(Parts, sizeof(*Parts));
    if (RtlpIsSelfRelative(SecurityDescriptor))
    {
        Parts->Owner = RtlpRelativePart(Relative, Relative->Owner);
        Parts->Group = RtlpRelativePart(Relative, Relative->Group);
        if (Relative->Control & SE_SACL_PRESENT)
            Parts->Sacl = RtlpRelativePart(Relative, Relative->Sacl);
        if (Relative->Control & SE_DACL_PRESENT)
            Parts->Dacl = RtlpRelativePart(Relative, Relative->Dacl);
    }
    else
    {
        Parts->Owner = Absolute->Owner;
        Parts->Group = Absolute->Group;
        if (Absolute->Control & SE_SACL_PRESENT)
            Parts->Sacl = Absolute->Sacl;
        if (Absolute->Control & SE_DACL_PRESENT)
            Parts->Dacl = Absolute->Dacl;
    }

    if (Parts->Owner)
        Parts->OwnerSize = (ULONG)ROUND_UP(RtlLengthSid(Parts->Owner), sizeof(ULONG));
    if (Parts->Group)
        Parts->GroupSize = (ULONG)ROUND_UP(RtlLengthSid(Parts->Group), sizeof(ULONG));
    if (Parts->Sacl)
        Parts->SaclSize = (ULONG)ROUND_UP(Parts->Sacl->AclSize, sizeof(ULONG));
    if (Parts->Dacl)
        Parts->DaclSize = (ULONG)ROUND_UP(Parts->Dacl->AclSize, sizeof(ULONG));
}

static
ULONG
RtlpPartsSize(
    _In_ const RTLP_SD_PARTS *Parts)
{
    return Parts->OwnerSize + Parts->GroupSize + Parts->SaclSize + Parts->DaclSize;
}

NTSTATUS
NTAPI
RtlCreateSecurityDescriptor(
    _Out_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ ULONG Revision)
{
    if (Revision != SECURITY_DESCRIPTOR_REVISION)
        return STATUS_UNKNOWN_REVISION;

    RtlZeroMemory(SecurityDescriptor, sizeof(SECURITY_DESCRIPTOR));
    ((PISECURITY_DESCRIPTOR)SecurityDescriptor)->Revision = SECURITY_DESCRIPTOR_REVISION;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlCreateSecurityDescriptorRelative(
    _Out_ PISECURITY_DESCRIPTOR_RELATIVE SecurityDescriptor,
    _In_ ULONG Revision)
{
    if (Revision != SECURITY_DESCRIPTOR_REVISION)
        return STATUS_UNKNOWN_REVISION;

    RtlZeroMemory(SecurityDescriptor, sizeof(*SecurityDescriptor));
    SecurityDescriptor->Revision = SECURITY_DESCRIPTOR_REVISION;
    SecurityDescriptor->Control = SE_SELF_RELATIVE;
    return STATUS_SUCCESS;
}

ULONG
NTAPI
RtlLengthSecurityDescriptor(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor)
{
    RTLP_SD_PARTS Parts;

    RtlpGetParts(SecurityDescriptor, &Parts);
    return RtlpPartsSize(&Parts) +
           (RtlpIsSelfRelative(SecurityDescriptor) ? sizeof(SECURITY_DESCRIPTOR_RELATIVE) : sizeof(SECURITY_DESCRIPTOR));
}

static
NTSTATUS
RtlpGetSid(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ BOOLEAN WantGroup,
    _Out_ PSID *Sid,
    _Out_ PBOOLEAN Defaulted)
{
    PISECURITY_DESCRIPTOR_RELATIVE Relative = SecurityDescriptor;
    PISECURITY_DESCRIPTOR Absolute = SecurityDescriptor;

    if (Absolute->Revision != SECURITY_DESCRIPTOR_REVISION)
        return STATUS_UNKNOWN_REVISION;

    if (RtlpIsSelfRelative(SecurityDescriptor))
        *Sid = RtlpRelativePart(Relative, WantGroup ? Relative->Group : Relative->Owner);
    else
        *Sid = WantGroup ? Absolute->Group : Absolute->Owner;
    *Defaulted = (Absolute->Control & (WantGroup ? SE_GROUP_DEFAULTED : SE_OWNER_DEFAULTED)) != 0;
    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpGetAcl(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ BOOLEAN WantSacl,
    _Out_ PBOOLEAN Present,
    _Out_ PACL *Acl,
    _Out_ PBOOLEAN Defaulted)
{
    PISECURITY_DESCRIPTOR_RELATIVE Relative = SecurityDescriptor;
    PISECURITY_DESCRIPTOR Absolute = SecurityDescriptor;

    if (Absolute->Revision != SECURITY_DESCRIPTOR_REVISION)
        return STATUS_UNKNOWN_REVISION;

    *Present = (Absolute->Control & (WantSacl ? SE_SACL_PRESENT : SE_DACL_PRESENT)) != 0;
    if (!*Present)
        return STATUS_SUCCESS;

    if (RtlpIsSelfRelative(SecurityDescriptor))
        *Acl = RtlpRelativePart(Relative, WantSacl ? Relative->Sacl : Relative->Dacl);
    else
        *Acl = WantSacl ? Absolute->Sacl : Absolute->Dacl;
    *Defaulted = (Absolute->Control & (WantSacl ? SE_SACL_DEFAULTED : SE_DACL_DEFAULTED)) != 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlGetOwnerSecurityDescriptor(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Out_ PSID *Owner,
    _Out_ PBOOLEAN OwnerDefaulted)
{
    return RtlpGetSid(SecurityDescriptor, FALSE, Owner, OwnerDefaulted);
}

NTSTATUS
NTAPI
RtlGetGroupSecurityDescriptor(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Out_ PSID *Group,
    _Out_ PBOOLEAN GroupDefaulted)
{
    return RtlpGetSid(SecurityDescriptor, TRUE, Group, GroupDefaulted);
}

NTSTATUS
NTAPI
RtlGetDaclSecurityDescriptor(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Out_ PBOOLEAN DaclPresent,
    _Out_ PACL *Dacl,
    _Out_ PBOOLEAN DaclDefaulted)
{
    return RtlpGetAcl(SecurityDescriptor, FALSE, DaclPresent, Dacl, DaclDefaulted);
}

NTSTATUS
NTAPI
RtlGetSaclSecurityDescriptor(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Out_ PBOOLEAN SaclPresent,
    _Out_ PACL *Sacl,
    _Out_ PBOOLEAN SaclDefaulted)
{
    return RtlpGetAcl(SecurityDescriptor, TRUE, SaclPresent, Sacl, SaclDefaulted);
}

static
NTSTATUS
RtlpCheckWritable(
    _In_ PISECURITY_DESCRIPTOR SecurityDescriptor)
{
    if (SecurityDescriptor->Revision != SECURITY_DESCRIPTOR_REVISION)
        return STATUS_UNKNOWN_REVISION;
    return SecurityDescriptor->Control & SE_SELF_RELATIVE ? STATUS_INVALID_SECURITY_DESCR : STATUS_SUCCESS;
}

static
VOID
RtlpSetControlBit(
    _Inout_ PISECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ SECURITY_DESCRIPTOR_CONTROL Bit,
    _In_ BOOLEAN Set)
{
    if (Set)
        SecurityDescriptor->Control |= Bit;
    else
        SecurityDescriptor->Control &= ~Bit;
}

NTSTATUS
NTAPI
RtlSetOwnerSecurityDescriptor(
    _Inout_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_opt_ PSID Owner,
    _In_ BOOLEAN OwnerDefaulted)
{
    PISECURITY_DESCRIPTOR Target = SecurityDescriptor;
    NTSTATUS Status = RtlpCheckWritable(Target);

    if (!NT_SUCCESS(Status))
        return Status;

    Target->Owner = Owner;
    RtlpSetControlBit(Target, SE_OWNER_DEFAULTED, OwnerDefaulted);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlSetGroupSecurityDescriptor(
    _Inout_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_opt_ PSID Group,
    _In_opt_ BOOLEAN GroupDefaulted)
{
    PISECURITY_DESCRIPTOR Target = SecurityDescriptor;
    NTSTATUS Status = RtlpCheckWritable(Target);

    if (!NT_SUCCESS(Status))
        return Status;

    Target->Group = Group;
    RtlpSetControlBit(Target, SE_GROUP_DEFAULTED, GroupDefaulted);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlSetDaclSecurityDescriptor(
    _Inout_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ BOOLEAN DaclPresent,
    _In_opt_ PACL Dacl,
    _In_opt_ BOOLEAN DaclDefaulted)
{
    PISECURITY_DESCRIPTOR Target = SecurityDescriptor;
    NTSTATUS Status = RtlpCheckWritable(Target);

    if (!NT_SUCCESS(Status))
        return Status;

    RtlpSetControlBit(Target, SE_DACL_PRESENT, DaclPresent);
    if (DaclPresent)
    {
        Target->Dacl = Dacl;
        RtlpSetControlBit(Target, SE_DACL_DEFAULTED, DaclDefaulted);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlSetSaclSecurityDescriptor(
    _Inout_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ BOOLEAN SaclPresent,
    _In_ PACL Sacl,
    _In_ BOOLEAN SaclDefaulted)
{
    PISECURITY_DESCRIPTOR Target = SecurityDescriptor;
    NTSTATUS Status = RtlpCheckWritable(Target);

    if (!NT_SUCCESS(Status))
        return Status;

    RtlpSetControlBit(Target, SE_SACL_PRESENT, SaclPresent);
    if (SaclPresent)
    {
        Target->Sacl = Sacl;
        RtlpSetControlBit(Target, SE_SACL_DEFAULTED, SaclDefaulted);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlGetControlSecurityDescriptor(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Out_ PSECURITY_DESCRIPTOR_CONTROL Control,
    _Out_ PULONG Revision)
{
    PISECURITY_DESCRIPTOR Source = SecurityDescriptor;

    *Revision = Source->Revision;
    if (Source->Revision != SECURITY_DESCRIPTOR_REVISION)
        return STATUS_UNKNOWN_REVISION;

    *Control = Source->Control;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlSetControlSecurityDescriptor(
    _Inout_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ SECURITY_DESCRIPTOR_CONTROL ControlBitsOfInterest,
    _In_ SECURITY_DESCRIPTOR_CONTROL ControlBitsToSet)
{
    PISECURITY_DESCRIPTOR Target = SecurityDescriptor;

    if ((ControlBitsOfInterest & ~RTLP_SETTABLE_CONTROL) || (ControlBitsToSet & ~ControlBitsOfInterest))
        return STATUS_INVALID_PARAMETER;

    Target->Control = (Target->Control & ~ControlBitsOfInterest) | ControlBitsToSet;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlSetAttributesSecurityDescriptor(
    _Inout_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ SECURITY_DESCRIPTOR_CONTROL Control,
    _Out_ PULONG Revision)
{
    PISECURITY_DESCRIPTOR Target = SecurityDescriptor;

    *Revision = Target->Revision;
    if (Target->Revision != SECURITY_DESCRIPTOR_REVISION)
        return STATUS_UNKNOWN_REVISION;

    Control &= RTLP_SETTABLE_CONTROL;
    return RtlSetControlSecurityDescriptor(SecurityDescriptor, Control, Control);
}

BOOLEAN
NTAPI
RtlGetSecurityDescriptorRMControl(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Out_ PUCHAR RMControl)
{
    PISECURITY_DESCRIPTOR Source = SecurityDescriptor;

    if (!(Source->Control & SE_RM_CONTROL_VALID))
    {
        *RMControl = 0;
        return FALSE;
    }
    *RMControl = Source->Sbz1;
    return TRUE;
}

VOID
NTAPI
RtlSetSecurityDescriptorRMControl(
    _Inout_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ PUCHAR RMControl)
{
    PISECURITY_DESCRIPTOR Target = SecurityDescriptor;

    RtlpSetControlBit(Target, SE_RM_CONTROL_VALID, RMControl != NULL);
    Target->Sbz1 = RMControl ? *RMControl : 0;
}

/* The copy has the size of a self-relative descriptor, so an absolute one is cut */
NTSTATUS
NTAPI
RtlCopySecurityDescriptor(
    _In_ PSECURITY_DESCRIPTOR pSourceSecurityDescriptor,
    _Out_ PSECURITY_DESCRIPTOR *pDestinationSecurityDescriptor)
{
    RTLP_SD_PARTS Parts;
    PVOID Copy;
    ULONG Size;

    PAGED_CODE_RTL();
    RtlpGetParts(pSourceSecurityDescriptor, &Parts);
    Size = sizeof(SECURITY_DESCRIPTOR_RELATIVE) + RtlpPartsSize(&Parts);
    Copy = RtlpAllocateMemory(Size, 'dSpR');
    if (Copy == NULL)
        return STATUS_NO_MEMORY;

    RtlCopyMemory(Copy, pSourceSecurityDescriptor, Size);
    *pDestinationSecurityDescriptor = Copy;
    return STATUS_SUCCESS;
}

static
ULONG
RtlpAppendPart(
    _Inout_ PUCHAR Base,
    _Inout_ PULONG Offset,
    _In_opt_ const VOID *Part,
    _In_ ULONG Size)
{
    ULONG Start = *Offset;

    if (Part == NULL)
        return 0;
    RtlCopyMemory(Base + Start, Part, Size);
    *Offset = Start + Size;
    return Start;
}

NTSTATUS
NTAPI
RtlMakeSelfRelativeSD(
    _In_ PSECURITY_DESCRIPTOR AbsoluteSD,
    _Out_writes_bytes_(*BufferLength) PSECURITY_DESCRIPTOR SelfRelativeSD,
    _Inout_ PULONG BufferLength)
{
    PISECURITY_DESCRIPTOR Source = AbsoluteSD;
    PISECURITY_DESCRIPTOR_RELATIVE Target = SelfRelativeSD;
    ULONG Size, Offset = sizeof(*Target);
    RTLP_SD_PARTS Parts;

    PAGED_CODE_RTL();
    RtlpGetParts(AbsoluteSD, &Parts);
    Size = sizeof(*Target) + RtlpPartsSize(&Parts);
    if (*BufferLength < Size)
    {
        *BufferLength = Size;
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlZeroMemory(Target, Size);
    Target->Revision = Source->Revision;
    Target->Sbz1 = Source->Sbz1;
    Target->Control = Source->Control | SE_SELF_RELATIVE;
    Target->Sacl = RtlpAppendPart(SelfRelativeSD, &Offset, Parts.Sacl, Parts.SaclSize);
    Target->Dacl = RtlpAppendPart(SelfRelativeSD, &Offset, Parts.Dacl, Parts.DaclSize);
    Target->Owner = RtlpAppendPart(SelfRelativeSD, &Offset, Parts.Owner, Parts.OwnerSize);
    Target->Group = RtlpAppendPart(SelfRelativeSD, &Offset, Parts.Group, Parts.GroupSize);
    ASSERT(Offset == Size);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlAbsoluteToSelfRelativeSD(
    _In_ PSECURITY_DESCRIPTOR AbsoluteSecurityDescriptor,
    _Out_writes_bytes_(*BufferLength) PSECURITY_DESCRIPTOR SelfRelativeSecurityDescriptor,
    _Inout_ PULONG BufferLength)
{
    if (RtlpIsSelfRelative(AbsoluteSecurityDescriptor))
        return STATUS_BAD_DESCRIPTOR_FORMAT;
    return RtlMakeSelfRelativeSD(AbsoluteSecurityDescriptor, SelfRelativeSecurityDescriptor, BufferLength);
}

static
PVOID
RtlpCopyPart(
    _Out_ PVOID Target,
    _In_opt_ const VOID *Part,
    _In_ ULONG Size)
{
    if (Part == NULL)
        return NULL;
    RtlCopyMemory(Target, Part, Size);
    return Target;
}

NTSTATUS
NTAPI
RtlSelfRelativeToAbsoluteSD(
    _In_ PSECURITY_DESCRIPTOR SelfRelativeSD,
    _Out_ PSECURITY_DESCRIPTOR AbsoluteSD,
    _Inout_ PULONG AbsoluteSDSize,
    _Out_ PACL Dacl,
    _Inout_ PULONG DaclSize,
    _Out_ PACL Sacl,
    _Inout_ PULONG SaclSize,
    _Out_ PSID Owner,
    _Inout_ PULONG OwnerSize,
    _Out_ PSID PrimaryGroup,
    _Inout_ PULONG PrimaryGroupSize)
{
    PISECURITY_DESCRIPTOR_RELATIVE Source = SelfRelativeSD;
    PISECURITY_DESCRIPTOR Target = AbsoluteSD;
    RTLP_SD_PARTS Parts;
    BOOLEAN Fits;

    PAGED_CODE_RTL();
    if (!RtlpIsSelfRelative(SelfRelativeSD))
        return STATUS_BAD_DESCRIPTOR_FORMAT;

    RtlpGetParts(SelfRelativeSD, &Parts);
    Fits = AbsoluteSD != NULL && *AbsoluteSDSize >= sizeof(*Target) && *DaclSize >= Parts.DaclSize && *SaclSize >= Parts.SaclSize &&
           *OwnerSize >= Parts.OwnerSize && *PrimaryGroupSize >= Parts.GroupSize;
    if (!Fits)
    {
        *AbsoluteSDSize = sizeof(*Target);
        *DaclSize = Parts.DaclSize;
        *SaclSize = Parts.SaclSize;
        *OwnerSize = Parts.OwnerSize;
        *PrimaryGroupSize = Parts.GroupSize;
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlZeroMemory(Target, sizeof(*Target));
    Target->Revision = Source->Revision;
    Target->Sbz1 = Source->Sbz1;
    Target->Control = Source->Control & ~SE_SELF_RELATIVE;
    Target->Owner = RtlpCopyPart(Owner, Parts.Owner, Parts.OwnerSize);
    Target->Group = RtlpCopyPart(PrimaryGroup, Parts.Group, Parts.GroupSize);
    Target->Sacl = RtlpCopyPart(Sacl, Parts.Sacl, Parts.SaclSize);
    Target->Dacl = RtlpCopyPart(Dacl, Parts.Dacl, Parts.DaclSize);
    return STATUS_SUCCESS;
}

FORCEINLINE
PVOID
RtlpShiftPart(
    _In_opt_ PVOID Part,
    _In_ ULONG Distance)
{
    return Part ? (PUCHAR)Part + Distance : NULL;
}

NTSTATUS
NTAPI
RtlSelfRelativeToAbsoluteSD2(
    _Inout_ PSECURITY_DESCRIPTOR SelfRelativeSD,
    _Out_ PULONG BufferSize)
{
    const ULONG Distance = sizeof(SECURITY_DESCRIPTOR) - sizeof(SECURITY_DESCRIPTOR_RELATIVE);
    PISECURITY_DESCRIPTOR Target = SelfRelativeSD;
    RTLP_SD_PARTS Parts;
    ULONG Size;

    PAGED_CODE_RTL();
    if (SelfRelativeSD == NULL)
        return STATUS_INVALID_PARAMETER_1;
    if (BufferSize == NULL)
        return STATUS_INVALID_PARAMETER_2;
    if (!RtlpIsSelfRelative(SelfRelativeSD))
        return STATUS_BAD_DESCRIPTOR_FORMAT;
    if (*BufferSize < sizeof(SECURITY_DESCRIPTOR_RELATIVE))
        return STATUS_INVALID_PARAMETER;

    RtlpGetParts(SelfRelativeSD, &Parts);
    Size = (ULONG)ROUND_UP(sizeof(*Target) + RtlpPartsSize(&Parts), sizeof(PVOID));
    if (*BufferSize < Size)
    {
        *BufferSize = Size;
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlMoveMemory(Target + 1, (PISECURITY_DESCRIPTOR_RELATIVE)SelfRelativeSD + 1, Size - sizeof(*Target));
    Target->Control &= ~SE_SELF_RELATIVE;
    Target->Owner = RtlpShiftPart(Parts.Owner, Distance);
    Target->Group = RtlpShiftPart(Parts.Group, Distance);
    Target->Sacl = RtlpShiftPart(Parts.Sacl, Distance);
    Target->Dacl = RtlpShiftPart(Parts.Dacl, Distance);
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
RtlValidSecurityDescriptor(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor)
{
    RTLP_SD_PARTS Parts;
    BOOLEAN Valid = FALSE;

    if (SecurityDescriptor == NULL)
        return FALSE;

    _SEH2_TRY
    {
        if (((PISECURITY_DESCRIPTOR)SecurityDescriptor)->Revision == SECURITY_DESCRIPTOR_REVISION)
        {
            RtlpGetParts(SecurityDescriptor, &Parts);
            Valid = (Parts.Owner == NULL || RtlValidSid(Parts.Owner)) &&
                    (Parts.Group == NULL || RtlValidSid(Parts.Group)) &&
                    (Parts.Dacl == NULL || RtlValidAcl(Parts.Dacl)) &&
                    (Parts.Sacl == NULL || RtlValidAcl(Parts.Sacl));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Valid = FALSE;
    }
    _SEH2_END;

    return Valid;
}

static
BOOLEAN
RtlpPartInside(
    _In_ ULONG Length,
    _In_ ULONG Offset,
    _In_ ULONG MinimumSize)
{
    return Offset >= sizeof(SECURITY_DESCRIPTOR_RELATIVE) &&
           Offset % sizeof(ULONG) == 0 &&
           Offset < Length &&
           Length - Offset >= MinimumSize;
}

static
BOOLEAN
RtlpValidRelativeSid(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ ULONG Length,
    _In_ ULONG Offset,
    _In_ BOOLEAN Required)
{
    PSID Sid = RtlpRelativePart(SecurityDescriptor, Offset);

    if (Sid == NULL)
        return !Required;
    return RtlpPartInside(Length, Offset, FIELD_OFFSET(SID, SubAuthority)) &&
           ((PISID)Sid)->Revision == SID_REVISION &&
           RtlValidSid(Sid) &&
           Length - Offset >= RtlLengthSid(Sid);
}

static
BOOLEAN
RtlpValidRelativeAcl(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ ULONG Length,
    _In_ ULONG Offset)
{
    PACL Acl = RtlpRelativePart(SecurityDescriptor, Offset);

    if (Acl == NULL)
        return TRUE;
    return RtlpPartInside(Length, Offset, sizeof(ACL)) &&
           Length - Offset >= Acl->AclSize &&
           RtlValidAcl(Acl);
}

BOOLEAN
NTAPI
RtlValidRelativeSecurityDescriptor(
    _In_reads_bytes_(SecurityDescriptorLength) PSECURITY_DESCRIPTOR SecurityDescriptorInput,
    _In_ ULONG SecurityDescriptorLength,
    _In_ SECURITY_INFORMATION RequiredInformation)
{
    PISECURITY_DESCRIPTOR_RELATIVE Source = SecurityDescriptorInput;

    if (SecurityDescriptorLength < sizeof(*Source) ||
        Source->Revision != SECURITY_DESCRIPTOR_REVISION ||
        !(Source->Control & SE_SELF_RELATIVE))
    {
        return FALSE;
    }

    return RtlpValidRelativeSid(Source, SecurityDescriptorLength, Source->Owner,
                                (RequiredInformation & OWNER_SECURITY_INFORMATION) != 0) &&
           RtlpValidRelativeSid(Source, SecurityDescriptorLength, Source->Group,
                                (RequiredInformation & GROUP_SECURITY_INFORMATION) != 0) &&
           (!(Source->Control & SE_DACL_PRESENT) ||
            RtlpValidRelativeAcl(Source, SecurityDescriptorLength, Source->Dacl)) &&
           (!(Source->Control & SE_SACL_PRESENT) ||
            RtlpValidRelativeAcl(Source, SecurityDescriptorLength, Source->Sacl));
}
