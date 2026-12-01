#pragma once

typedef enum _DXGKP_CLAIM_STATE
{
    DxgkpClaimNone = 0,
    DxgkpClaimProvisional,
    DxgkpClaimCommitted
} DXGKP_CLAIM_STATE;

typedef enum _DXGKP_CLAIM_RESULT
{
    DxgkpClaimRefused = 0,
    DxgkpClaimGranted,
    DxgkpClaimRepeat
} DXGKP_CLAIM_RESULT;

typedef struct _DXGKP_CLAIM_OPS
{
    ULONG_PTR (*Lock)(PVOID Context);
    VOID (*Unlock)(PVOID Context, ULONG_PTR Token);
    BOOLEAN (*OwnerLive)(PVOID Context, PVOID Owner);
    BOOLEAN (*SessionLive)(PVOID Context, ULONG SessionId);
    VOID (*ReferenceAttempt)(PVOID Context, PVOID Attempt);
    VOID (*DereferenceAttempt)(PVOID Context, PVOID Attempt);
} DXGKP_CLAIM_OPS, *PDXGKP_CLAIM_OPS;

typedef struct _DXGKP_CLAIM_TABLE
{
    LIST_ENTRY Claims;
    const DXGKP_CLAIM_OPS *Ops;
    PVOID Context;
} DXGKP_CLAIM_TABLE, *PDXGKP_CLAIM_TABLE;

typedef struct _DXGKP_DISPLAY_CLAIM
{
    LIST_ENTRY Link;
    BOOLEAN Linked;
    BOOLEAN Removing;
    BOOLEAN Automatic;
    DXGKP_CLAIM_STATE State;
    PVOID Pool;
    ULONG SessionId;
    PVOID Attempt;
    PVOID Owner;
} DXGKP_DISPLAY_CLAIM, *PDXGKP_DISPLAY_CLAIM;

VOID
DxgkpClaimTableInitialize(
    _Out_ PDXGKP_CLAIM_TABLE Table,
    _In_ const DXGKP_CLAIM_OPS *Ops,
    _In_opt_ PVOID Context);

VOID
DxgkpClaimLink(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Out_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_opt_ PVOID Pool);

BOOLEAN
DxgkpClaimUnlink(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim);

VOID
DxgkpClaimSetRemoving(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_ BOOLEAN Removing);

DXGKP_CLAIM_RESULT
DxgkpClaimAcquire(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_ ULONG SessionId,
    _In_ PVOID Attempt,
    _In_ PVOID Owner,
    _In_ BOOLEAN Automatic);

BOOLEAN
DxgkpClaimCommitLocked(
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_ ULONG SessionId,
    _In_ PVOID Attempt,
    _Out_ PVOID *Released);

BOOLEAN
DxgkpClaimCommit(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_ ULONG SessionId,
    _In_ PVOID Attempt);

BOOLEAN
DxgkpClaimDisable(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_ ULONG SessionId);

BOOLEAN
DxgkpClaimRollback(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_ PVOID Attempt);

ULONG
DxgkpClaimOwnerExit(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _In_ PVOID Owner);

DXGKP_CLAIM_STATE
DxgkpClaimQuery(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _In_ PDXGKP_DISPLAY_CLAIM Claim,
    _Out_opt_ PULONG SessionId);
