/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compares the fields of a token with what the system says about it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "SeTokenLayout.h"

static
PVOID
Ask(
    _In_ HANDLE Handle,
    _In_ TOKEN_INFORMATION_CLASS Class)
{
    ULONG Size = 0;
    NTSTATUS Status;
    PVOID Answer;

    ZwQueryInformationToken(Handle, Class, NULL, 0, &Size);
    ok(Size != 0, "class %d has no size\n", Class);
    Answer = ExAllocatePoolWithTag(PagedPool, Size + sizeof(ULONG64), 'yLeS');
    if (Answer == NULL) return NULL;
    RtlZeroMemory(Answer, Size + sizeof(ULONG64));
    Status = ZwQueryInformationToken(Handle, Class, Answer, Size, &Size);
    ok(Status == STATUS_SUCCESS, "class %d gave 0x%lx\n", Class, Status);
    if (NT_SUCCESS(Status)) return Answer;
    ExFreePoolWithTag(Answer, 'yLeS');
    return NULL;
}

static
VOID
CheckSids(
    _In_ ULONG Kind,
    _In_ PCSTR Which,
    _In_ PSID_AND_ATTRIBUTES Sids,
    _In_ ULONG Count,
    _In_ PSID_AND_ATTRIBUTES_HASH Hash,
    _In_ PSID_AND_ATTRIBUTES_HASH Expected)
{
    ULONG i;

    ok(Count == Expected->SidCount, "kind %lu: %s: %lu SIDs, expected %lu\n", Kind, Which, Count, Expected->SidCount);
    if (Count != Expected->SidCount) return;
    for (i = 0; i < Count; i++)
    {
        ok(RtlEqualSid(Sids[i].Sid, Expected->SidAttr[i].Sid), "kind %lu: %s: SID %lu differs\n", Kind, Which, i);
        ok(Sids[i].Attributes == Expected->SidAttr[i].Attributes, "kind %lu: %s: attributes %lu differ\n", Kind, Which, i);
    }
    ok(Hash->SidCount == Count, "kind %lu: %s: the hash counts %lu\n", Kind, Which, Hash->SidCount);
    if (Count != 0)
        ok(Hash->SidAttr == Sids, "kind %lu: %s: the hash points to %p, not %p\n", Kind, Which, Hash->SidAttr, Sids);
    ok(RtlEqualMemory(Hash->Hash, Expected->Hash, sizeof(Hash->Hash)), "kind %lu: %s: the hash differs\n", Kind, Which);
}

static
VOID
CheckToken(
    _In_ ULONG Kind,
    _In_ HANDLE Handle,
    _In_ PTOKEN Token,
    _In_ PTOKEN Own)
{
    PTOKEN_STATISTICS Statistics = Ask(Handle, TokenStatistics);
    PTOKEN_SOURCE Source = Ask(Handle, TokenSource);
    PTOKEN_OWNER Owner = Ask(Handle, TokenOwner);
    PTOKEN_PRIMARY_GROUP Primary = Ask(Handle, TokenPrimaryGroup);
    PTOKEN_DEFAULT_DACL Dacl = Ask(Handle, TokenDefaultDacl);
    PTOKEN_PRIVILEGES Privileges = Ask(Handle, TokenPrivileges);
    PTOKEN_MANDATORY_LABEL Label = Ask(Handle, TokenIntegrityLevel);
    PTOKEN_MANDATORY_POLICY Policy = Ask(Handle, TokenMandatoryPolicy);
    PTOKEN_ORIGIN Origin = Ask(Handle, TokenOrigin);
    PULONG Session = Ask(Handle, TokenSessionId);
    PTOKEN_ACCESS_INFORMATION Access = Ask(Handle, TokenAccessInformation);
    ULONG64 Present = 0, Enabled = 0, Default = 0;
    ULONG i;

    if (!Statistics || !Source || !Owner || !Primary || !Dacl ||
        !Privileges || !Label || !Policy || !Origin || !Session || !Access)
    {
        ok(FALSE, "kind %lu: an answer is missing\n", Kind);
        goto Done;
    }

    ok(RtlEqualMemory(&Token->TokenSource, Source, sizeof(*Source)), "kind %lu: TokenSource\n", Kind);
    ok(RtlEqualLuid(&Token->TokenId, &Statistics->TokenId), "kind %lu: TokenId\n", Kind);
    ok(RtlEqualLuid(&Token->AuthenticationId, &Statistics->AuthenticationId), "kind %lu: AuthenticationId\n", Kind);
    ok(RtlEqualLuid(&Token->ModifiedId, &Statistics->ModifiedId), "kind %lu: ModifiedId\n", Kind);
    ok(Token->ExpirationTime.QuadPart == Statistics->ExpirationTime.QuadPart, "kind %lu: ExpirationTime\n", Kind);
    ok(Token->TokenType == Statistics->TokenType, "kind %lu: TokenType %d\n", Kind, Token->TokenType);
    if (Token->TokenType == TokenImpersonation)
        ok(Token->ImpersonationLevel == Statistics->ImpersonationLevel, "kind %lu: ImpersonationLevel %d\n", Kind, Token->ImpersonationLevel);
    ok(Token->DynamicCharged == Statistics->DynamicCharged, "kind %lu: DynamicCharged %lu\n", Kind, Token->DynamicCharged);
    ok(Token->DynamicAvailable == 0, "kind %lu: DynamicAvailable %lu\n", Kind, Token->DynamicAvailable);
    ok(Token->SessionId == *Session, "kind %lu: SessionId %lu\n", Kind, Token->SessionId);
    ok(Token->MandatoryPolicy == Policy->Policy, "kind %lu: MandatoryPolicy %lu\n", Kind, Token->MandatoryPolicy);
    ok(RtlEqualLuid(&Token->OriginatingLogonSession, &Origin->OriginatingLogonSession), "kind %lu: OriginatingLogonSession\n", Kind);

    if (!RtlEqualLuid(&Token->ModifiedId, &Statistics->ModifiedId) ||
        Token->DynamicCharged != Statistics->DynamicCharged ||
        Token->UserAndGroupCount != Access->SidHash->SidCount)
    {
        ok(FALSE, "kind %lu: the layout is wrong, its pointers are not followed\n", Kind);
        goto Done;
    }

    ok(Token->PrimaryGroup != NULL && Token->DefaultDacl != NULL, "kind %lu: no group or DACL\n", Kind);
    if (Token->PrimaryGroup != NULL && Token->DefaultDacl != NULL)
        ok(Statistics->DynamicAvailable == Token->DynamicCharged - RtlLengthSid(Token->PrimaryGroup) - Token->DefaultDacl->AclSize,
           "kind %lu: %lu available of %lu\n", Kind, Statistics->DynamicAvailable, Token->DynamicCharged);

    ok(Token->TokenLock != NULL, "kind %lu: no lock\n", Kind);
    if (Token->TokenLock != NULL)
    {
        KeEnterCriticalRegion();
        ok(ExAcquireResourceSharedLite(Token->TokenLock, TRUE), "kind %lu: TokenLock\n", Kind);
        ok(ExIsResourceAcquiredSharedLite(Token->TokenLock) == 1, "kind %lu: TokenLock is not held\n", Kind);
        ExReleaseResourceLite(Token->TokenLock);
        KeLeaveCriticalRegion();
    }

    for (i = 0; i < Privileges->PrivilegeCount; i++)
    {
        ULONG64 Bit = 1ULL << Privileges->Privileges[i].Luid.LowPart;

        Present |= Bit;
        if (Privileges->Privileges[i].Attributes & SE_PRIVILEGE_ENABLED) Enabled |= Bit;
        if (Privileges->Privileges[i].Attributes & SE_PRIVILEGE_ENABLED_BY_DEFAULT) Default |= Bit;
    }
    ok(Token->Privileges.Present == Present, "kind %lu: Present 0x%I64x, expected 0x%I64x\n", Kind, Token->Privileges.Present, Present);
    ok(Token->Privileges.Enabled == Enabled, "kind %lu: Enabled 0x%I64x, expected 0x%I64x\n", Kind, Token->Privileges.Enabled, Enabled);
    ok((Token->Privileges.EnabledByDefault & Present) == Default, "kind %lu: EnabledByDefault 0x%I64x, expected 0x%I64x\n", Kind, Token->Privileges.EnabledByDefault, Default);

    ok(Token->TokenFlags == Access->Flags, "kind %lu: TokenFlags 0x%lx, expected 0x%lx\n", Kind, Token->TokenFlags, Access->Flags);

    CheckSids(Kind, "groups", Token->UserAndGroups, Token->UserAndGroupCount, &Token->SidHash, Access->SidHash);
    CheckSids(Kind, "restricted", Token->RestrictedSids, Token->RestrictedSidCount, &Token->RestrictedSidHash, Access->RestrictedSidHash);
    CheckSids(Kind, "capabilities", Token->Capabilities, Token->CapabilityCount, &Token->CapabilitiesHash, Access->CapabilitiesHash);
    ok((Token->RestrictedSidCount != 0) == (Kind == SE_LAYOUT_RESTRICTED), "kind %lu: RestrictedSidCount %lu\n", Kind, Token->RestrictedSidCount);
    ok(Token->CapabilityCount == (Kind == SE_LAYOUT_LOWBOX), "kind %lu: CapabilityCount %lu\n", Kind, Token->CapabilityCount);

    ok(Token->DefaultOwnerIndex < Token->UserAndGroupCount, "kind %lu: DefaultOwnerIndex %lu\n", Kind, Token->DefaultOwnerIndex);
    if (Token->DefaultOwnerIndex < Token->UserAndGroupCount)
        ok(RtlEqualSid(Token->UserAndGroups[Token->DefaultOwnerIndex].Sid, Owner->Owner), "kind %lu: owner\n", Kind);
    ok(Token->IntegrityLevelIndex < Token->UserAndGroupCount, "kind %lu: IntegrityLevelIndex %lu\n", Kind, Token->IntegrityLevelIndex);
    if (Token->IntegrityLevelIndex < Token->UserAndGroupCount)
        ok(RtlEqualSid(Token->UserAndGroups[Token->IntegrityLevelIndex].Sid, Label->Label.Sid), "kind %lu: label\n", Kind);
    ok(RtlEqualSid(Token->PrimaryGroup, Primary->PrimaryGroup), "kind %lu: PrimaryGroup\n", Kind);
    ok(Token->DynamicPart != NULL, "kind %lu: DynamicPart\n", Kind);
    ok(Token->DefaultDacl != NULL && Dacl->DefaultDacl != NULL, "kind %lu: no DACL\n", Kind);
    if (Token->DefaultDacl != NULL && Dacl->DefaultDacl != NULL)
        ok(Token->DefaultDacl->AclSize == Dacl->DefaultDacl->AclSize &&
           RtlEqualMemory(Token->DefaultDacl, Dacl->DefaultDacl, Dacl->DefaultDacl->AclSize), "kind %lu: DefaultDacl\n", Kind);

    ok((Token->Package != NULL) == (Kind == SE_LAYOUT_LOWBOX), "kind %lu: Package %p\n", Kind, Token->Package);
    ok((Token->LowboxNumberEntry != NULL) == (Kind == SE_LAYOUT_LOWBOX), "kind %lu: LowboxNumberEntry %p\n", Kind, Token->LowboxNumberEntry);
    if (Token->Package != NULL && Access->PackageSid != NULL)
        ok(RtlEqualSid(Token->Package, Access->PackageSid), "kind %lu: Package\n", Kind);
    if (Token->LowboxNumberEntry != NULL)
        ok(Token->LowboxNumberEntry->LowboxNumber == Access->AppContainerNumber, "kind %lu: number %lu, expected %lu\n",
           Kind, Token->LowboxNumberEntry->LowboxNumber, Access->AppContainerNumber);
    ok(Token->BnoIsolationHandlesEntry == NULL, "kind %lu: BnoIsolationHandlesEntry %p\n", Kind, Token->BnoIsolationHandlesEntry);
    ok(Token->pSecurityAttributes != NULL, "kind %lu: pSecurityAttributes\n", Kind);

    ok(Token->LogonSession != NULL, "kind %lu: LogonSession\n", Kind);
    if (Token->LogonSession != NULL)
    {
        ok(RtlEqualLuid(&Token->LogonSession->LogonId, &Token->AuthenticationId), "kind %lu: LogonId\n", Kind);
        ok(Token->LogonSession->ReferenceCount > 0, "kind %lu: ReferenceCount %I64d\n", Kind, Token->LogonSession->ReferenceCount);
        ok(Token->LogonSession == Own->LogonSession, "kind %lu: another LogonSession\n", Kind);
    }
    if (Kind == SE_LAYOUT_RESTRICTED)
        ok(RtlEqualLuid(&Token->ParentTokenId, &Own->TokenId), "kind %lu: ParentTokenId\n", Kind);

Done:
    if (Statistics) ExFreePoolWithTag(Statistics, 'yLeS');
    if (Source) ExFreePoolWithTag(Source, 'yLeS');
    if (Owner) ExFreePoolWithTag(Owner, 'yLeS');
    if (Primary) ExFreePoolWithTag(Primary, 'yLeS');
    if (Dacl) ExFreePoolWithTag(Dacl, 'yLeS');
    if (Privileges) ExFreePoolWithTag(Privileges, 'yLeS');
    if (Label) ExFreePoolWithTag(Label, 'yLeS');
    if (Policy) ExFreePoolWithTag(Policy, 'yLeS');
    if (Origin) ExFreePoolWithTag(Origin, 'yLeS');
    if (Session) ExFreePoolWithTag(Session, 'yLeS');
    if (Access) ExFreePoolWithTag(Access, 'yLeS');
}

START_TEST(SeTokenLayoutKM)
{
    HANDLE Handles[SE_LAYOUT_TOKENS] = {NULL};
    PTOKEN Tokens[SE_LAYOUT_TOKENS] = {NULL};
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i;

    _SEH2_TRY
    {
        RtlCopyMemory(Handles, ((PNT_TIB)PsGetCurrentThreadTeb())->ArbitraryUserPointer, sizeof(Handles));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    for (i = 0; i < SE_LAYOUT_TOKENS; i++)
    {
        Status = ObReferenceObjectByHandle(Handles[i], 0, *SeTokenObjectType, KernelMode, (PVOID *)&Tokens[i], NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status)) Tokens[i] = NULL;
    }
    for (i = 0; i < SE_LAYOUT_TOKENS; i++)
    {
        if (Tokens[i] != NULL && Tokens[SE_LAYOUT_OWN] != NULL) CheckToken(i, Handles[i], Tokens[i], Tokens[SE_LAYOUT_OWN]);
    }
    for (i = 0; i < SE_LAYOUT_TOKENS; i++)
    {
        if (Tokens[i] != NULL) ObDereferenceObject(Tokens[i]);
    }
}
