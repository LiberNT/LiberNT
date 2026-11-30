#pragma once

typedef struct _USER_DEFERRED_FREE
{
    SINGLE_LIST_ENTRY Entry;
    PVOID Object;
} USER_DEFERRED_FREE, *PUSER_DEFERRED_FREE;

VOID FASTCALL UserProcessDeferredFrees(PTHREADINFO pti);

typedef enum _USER_HOLD_KIND
{
   UserHoldObject = 0,
   UserHoldThreadInfo,
   UserHoldQueue,
   UserHoldPool,
   UserHoldDesktop,
   UserHoldThreadFlags,
   UserHoldThreadSnapshot
} USER_HOLD_KIND;

typedef struct _USER_THREAD_SNAPSHOT_MEMBER
{
   PTHREADINFO Thread;
   ULONG Revision;
} USER_THREAD_SNAPSHOT_MEMBER;

typedef struct _USER_THREAD_SNAPSHOT
{
   ULONG Count;
   USER_THREAD_SNAPSHOT_MEMBER Members[ANYSIZE_ARRAY];
} USER_THREAD_SNAPSHOT, *PUSER_THREAD_SNAPSHOT;

/* An entry on the calling thread's stack; ExitThreadCallback releases what a callback that never returned left */
typedef struct _USER_REFERENCE_ENTRY
{
   SINGLE_LIST_ENTRY Entry;
   PVOID obj;
   USER_HOLD_KIND Kind;
   ULONG Extra;
} USER_REFERENCE_ENTRY, *PUSER_REFERENCE_ENTRY;

VOID FASTCALL UserReleaseHold(_Inout_ PUSER_REFERENCE_ENTRY Hold);
VOID FASTCALL UserDrainHolds(_Inout_ PTHREADINFO pti, _In_ BOOLEAN ObjectsToo);

extern PUSER_HANDLE_TABLE gHandleTable;
VOID FASTCALL UserReferenceObject(PVOID obj);
PVOID FASTCALL UserReferenceObjectByHandle(HANDLE handle, HANDLE_TYPE type);
BOOL FASTCALL UserDereferenceObject(PVOID obj);
PVOID FASTCALL UserCreateObject(PUSER_HANDLE_TABLE ht, struct _DESKTOP* pDesktop, PTHREADINFO pti, HANDLE* h,HANDLE_TYPE type , ULONG size);
BOOL FASTCALL UserDeleteObject(HANDLE h, HANDLE_TYPE type );
PVOID UserGetObject(PUSER_HANDLE_TABLE ht, HANDLE handle, HANDLE_TYPE type );
PVOID UserGetObjectNoErr(PUSER_HANDLE_TABLE, HANDLE, HANDLE_TYPE);
BOOL FASTCALL UserCreateHandleTable(VOID);
BOOL FASTCALL UserObjectInDestroy(HANDLE);
BOOL FASTCALL UserObjectMarkedDestroy(HANDLE);
BOOL FASTCALL UserMarkHandleGranted(HANDLE);
void DbgUserDumpHandleTable();
PVOID FASTCALL ValidateHandle(HANDLE handle, HANDLE_TYPE type);
BOOLEAN UserDestroyObjectsForOwner(PUSER_HANDLE_TABLE Table, PVOID Owner);
VOID FASTCALL UserForEachOwnerObject(PUSER_HANDLE_TABLE Table, PVOID Owner, HANDLE_TYPE Type,
                                     VOID (FASTCALL *Callback)(PVOID Object, PVOID Context), PVOID Context);
BOOL FASTCALL UserMarkObjectDestroy(PVOID);
VOID FASTCALL UserSetProcMarkObjectOwner(PVOID Object, PPROCESSINFO ppi);
VOID FASTCALL UserClearProcMarkObjectOwner(PVOID Object);
PVOID FASTCALL UserAssignmentLock(PVOID *ppvObj, PVOID pvNew);
PVOID FASTCALL UserAssignmentUnlock(PVOID *ppvObj);

static __inline VOID
UserRefObjectCo(PVOID obj, PUSER_REFERENCE_ENTRY UserReferenceEntry)
{
    PTHREADINFO W32Thread;

    W32Thread = PsGetCurrentThreadWin32Thread();
    ASSERT(W32Thread != NULL);
    ASSERT(UserReferenceEntry != NULL);
    UserReferenceEntry->obj = obj;
    UserReferenceEntry->Kind = UserHoldObject;
    UserReferenceEntry->Extra = 0;
    UserReferenceObject(obj);
    PushEntryList(&W32Thread->ReferencesList, &UserReferenceEntry->Entry);
#if DBG
    W32Thread->cRefObjectCo++;
#endif
}

static __inline VOID
UserDerefObjectCo(PVOID obj)
{
    PTHREADINFO W32Thread;
    PSINGLE_LIST_ENTRY ReferenceEntry;
    PUSER_REFERENCE_ENTRY UserReferenceEntry;

    ASSERT(obj != NULL);
    W32Thread = PsGetCurrentThreadWin32Thread();
    ASSERT(W32Thread != NULL);
    ReferenceEntry = PopEntryList(&W32Thread->ReferencesList);
    ASSERT(ReferenceEntry != NULL);
    UserReferenceEntry = CONTAINING_RECORD(ReferenceEntry, USER_REFERENCE_ENTRY, Entry);
    ASSERT(UserReferenceEntry != NULL);

    ASSERT(obj == UserReferenceEntry->obj && UserReferenceEntry->Kind == UserHoldObject);
    UserDereferenceObject(obj);
#if DBG
    W32Thread->cRefObjectCo--;
#endif
}

static __inline BOOLEAN
UserHoldsThreadInfo(
    _In_ PTHREADINFO Owner,
    _In_ PVOID Target)
{
    PSINGLE_LIST_ENTRY Entry;

    for (Entry = Owner->ReferencesList.Next; Entry; Entry = Entry->Next)
    {
        PUSER_REFERENCE_ENTRY Hold = CONTAINING_RECORD(Entry, USER_REFERENCE_ENTRY, Entry);

        if (Hold->Kind == UserHoldThreadInfo && Hold->obj == Target)
            return TRUE;
    }
    return FALSE;
}

static __inline VOID
UserPushHoldCo(
    _Out_ PUSER_REFERENCE_ENTRY Hold,
    _In_ USER_HOLD_KIND Kind,
    _In_ PVOID Payload,
    _In_ ULONG Extra)
{
    PTHREADINFO Owner = PsGetCurrentThreadWin32Thread();

    ASSERT(Owner != NULL);
    ASSERT(Kind != UserHoldObject && Payload != NULL);
    ASSERT(UserIsEnteredExclusive());
    ASSERT(Kind != UserHoldThreadFlags || Payload == Owner || UserHoldsThreadInfo(Owner, Payload));
    Hold->obj = Payload;
    Hold->Kind = Kind;
    Hold->Extra = Extra;
    PushEntryList(&Owner->ReferencesList, &Hold->Entry);
#if DBG
    Owner->cRefObjectCo++;
#endif
}

static __inline VOID
UserPopHoldCo(
    _Inout_ PUSER_REFERENCE_ENTRY Hold)
{
    PTHREADINFO Owner = PsGetCurrentThreadWin32Thread();
    PSINGLE_LIST_ENTRY Head;

    ASSERT(Owner != NULL);
    ASSERT(UserIsEnteredExclusive());
    Head = PopEntryList(&Owner->ReferencesList);
    ASSERT(Head == &Hold->Entry);
    ASSERT(Hold->Kind != UserHoldObject);
#if DBG
    Owner->cRefObjectCo--;
#endif
    UserReleaseHold(Hold);
}

void FreeProcMarkObject(_In_ PVOID Object);

/* EOF */
