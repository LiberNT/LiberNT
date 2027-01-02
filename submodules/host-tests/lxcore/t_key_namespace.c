/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A key request that is the last user of a user namespace ends without taking the key lock twice
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/linux/lxcore/keys.c"
#include "subsystems/linux/lxcore/ns.c"
#include <hostrt.h>

static LONG KeyLockDepth, OwnedAgain;

VOID
ExAcquireFastMutex(PFAST_MUTEX Mutex)
{
    if (Mutex != &LxKeyLock)
        return;
    if (KeyLockDepth++ != 0)
        OwnedAgain++;
}

VOID
ExReleaseFastMutex(PFAST_MUTEX Mutex)
{
    if (Mutex == &LxKeyLock)
        KeyLockDepth--;
}

/* The keys are reached by pointer here, not by serial */
VOID NTAPI
RtlRbInsertNodeEx(PRTL_RB_TREE Tree, PRTL_BALANCED_NODE Parent, BOOLEAN Right, PRTL_BALANCED_NODE Node)
{
}

VOID NTAPI
RtlRbRemoveNode(PRTL_RB_TREE Tree, PRTL_BALANCED_NODE Node)
{
}

NTSTATUS WINAPI
BCryptGenRandom(BCRYPT_ALG_HANDLE Algorithm, PUCHAR Buffer, ULONG Length, ULONG Flags)
{
    memset(Buffer, 0x5A, Length);
    return STATUS_SUCCESS;
}

static LONG
Blocks(void)
{
    return (LONG)(HostPoolAllocations - HostPoolFrees);
}

static LX_INSTANCE Instance;
static LX_PROCESS Requester, Helper;
static LX_THREAD RequesterThread, HelperThread;

static void
SetThread(PLX_THREAD Thread, PLX_PROCESS Process, PLX_NS UserNs)
{
    Process->Instance = &Instance;
    Process->Ns[LxNsUser] = UserNs;
    Thread->Process = Process;
    Thread->Cred = &Process->Cred;
}

static PLX_KEY
BeginRequest(PLX_THREAD Thread)
{
    PLX_KEY Dest, Target, Auth = NULL;
    LX_KEY_CRED Cred;

    LxKeyCredLoad(&Cred, Thread);
    LxKeyAcquire();
    LxKeyCredSync(&Cred);
    HOST_CHECK(LxKeyringAlloc(&Cred, "ring", 0, 0, LX_KEY_POS_ALL, LX_KEY_A_QUOTA_OVERRUN, NULL, &Dest) == 0);
    HOST_CHECK(LxKeyAlloc(&Cred, LxKeyTypeUser, "wanted", 0, 0, LX_KEY_POS_ALL, LX_KEY_A_IN_QUOTA, &Target) == 0);
    HOST_CHECK(LxKeyAuthNew(&Cred, Target, (PUCHAR)"x", 1, Dest, &Auth) == 0);
    LxKeyPut(Target);
    LxKeyPut(Dest);
    LxKeyRelease();
    return Auth;
}

static void
EndRequest(PLX_KEY Auth, BOOLEAN Revoke)
{
    LxKeyAcquire();
    if (Revoke)
        LxKeyRevoke(Auth);
    LxKeyPut(Auth);
    LxKeyRelease();
}

/* The helper of a first request asks for a key itself. The first requester ends with its namespace before that. */
static void
TestLastReference(BOOLEAN Revoke)
{
    LONG Before = Blocks();
    PLX_NS Root = LxNsCreate(&Instance, LxNsUser, NULL, NULL), Inner = LxNsCreate(&Instance, LxNsUser, Root, NULL);
    LX_UCOUNT Charge = { .Ns = Root, .Count = 5 };
    PLX_KEY First, Second, Register;
    LX_KEY_CRED Cred;

    InsertTailList(&LxUcountList, &Charge.Link);
    HOST_CHECK(Root->RefCount == 2 && Inner->RefCount == 1 && Inner->Parent == Root);
    SetThread(&RequesterThread, &Requester, Inner);
    SetThread(&HelperThread, &Helper, Root);

    LxKeyCredLoad(&Cred, &RequesterThread);
    LxKeyAcquire();
    HOST_CHECK(LxKeyringAlloc(&Cred, ".user_reg", 0, 0, LX_KEY_POS_ALL, LX_KEY_A_QUOTA_OVERRUN, NULL, &Register) == 0);
    Inner->User.KeyRegister = Register;
    LxKeyRelease();

    First = BeginRequest(&RequesterThread);
    LxKeyAcquire();
    LxKeySwap(&HelperThread.RequestKeyAuth, First);
    LxKeyRelease();
    Second = BeginRequest(&HelperThread);
    HOST_CHECK(Inner->RefCount == 3);

    LxKeyThreadRelease(&HelperThread);
    EndRequest(First, TRUE);
    LxNsDereference(Inner);
    HOST_CHECK(Inner->RefCount == 1 && Root->RefCount == 2);

    EndRequest(Second, Revoke);
    HOST_CHECK_MSG(OwnedAgain == 0, "%s: the owned key lock was taken again", Revoke ? "revoked" : "dropped");
    HOST_CHECK(KeyLockDepth == 0);
    HOST_CHECK(Root->RefCount == 1 && LxNsList.Flink == &Root->Link && LxNsList.Blink == &Root->Link);
    HOST_CHECK_MSG(Charge.Count == 5, "a namespace nobody charged is uncharged");
    LxNsDereference(Root);
    HOST_CHECK(IsListEmpty(&LxNsList));
    HOST_CHECK_MSG(Blocks() == Before, "%s: %d blocks left", Revoke ? "revoked" : "dropped", (int)(Blocks() - Before));
    RemoveEntryList(&Charge.Link);
    OwnedAgain = 0;
}

int
main(void)
{
    LxNsInitialize();
    LxKeyInitialize();
    TestLastReference(TRUE);
    TestLastReference(FALSE);
    return HOST_CHECK_DONE();
}
