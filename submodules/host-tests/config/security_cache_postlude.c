/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deterministic registry security-cache locking scenarios
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

static NTSTATUS CallTested(PCM_KEY_CONTROL_BLOCK Kcb, PSECURITY_DESCRIPTOR *Descriptor)
{
#if TESTED_HAS_LOCK_PARAM
    return TestedGetKeySecurityDescriptor(Kcb, Descriptor, FALSE);
#else
    return TestedGetKeySecurityDescriptor(Kcb, Descriptor);
#endif
}

int main(void)
{
    CM_KEY_CONTROL_BLOCK Kcb;
    CM_KEY_BODY KeyBody;
    PSECURITY_DESCRIPTOR Descriptor;
    SECURITY_INFORMATION SecurityInformation;
    NTSTATUS Status;
    int Failed = 0;

    ResetState();
    memset(&Kcb, 0, sizeof(Kcb));
    Kcb.KeyHive = &TestCmHive.Hive;
    Kcb.KeyCell = 7;
    Descriptor = NULL;
    Status = CallTested(&Kcb, &Descriptor);

    if (Status != STATUS_SUCCESS || Descriptor == NULL || CacheCalls != 1)
    {
        printf("FAIL cache-miss descriptor lookup did not complete the modeled lookup\n");
        Failed = 1;
    }
    else if (ExclusiveDepthAtCache != 1 || ExclusiveAcquires != 1)
    {
        printf("FAIL cache-miss insertion path reached security cache without the exclusive hive security lock: depth=%d acquires=%d\n",
               ExclusiveDepthAtCache, ExclusiveAcquires);
        Failed = 1;
    }
    else if (SharedAcquires != 1 || SharedLockDepth != 0 || ExclusiveLockDepth != 0)
    {
        printf("FAIL security lock acquire/release ordering is unbalanced: shared=%d/%d exclusive=%d\n",
               SharedAcquires, SharedLockDepth, ExclusiveLockDepth);
        Failed = 1;
    }
    else
    {
        printf("PASS cache-miss insertion path serialized by hive security lock\n");
    }

    ResetState();
    memset(&Kcb, 0, sizeof(Kcb));
    Kcb.KeyHive = &TestCmHive.Hive;
    Kcb.KeyCell = 7;
    Kcb.CachedSecurity = &TestCached;
    Descriptor = NULL;
    Status = CallTested(&Kcb, &Descriptor);

    if (Status != STATUS_SUCCESS || Descriptor == NULL || CacheCalls != 0)
    {
        printf("FAIL cached descriptor fast path did not complete the modeled lookup\n");
        Failed = 1;
    }
    else if (SharedAcquires != 1 || SharedLockDepth != 0 || ExclusiveAcquires != 0)
    {
        printf("FAIL cached descriptor fast path was not bracketed by the shared hive security lock: shared=%d/%d exclusive=%d\n",
               SharedAcquires, SharedLockDepth, ExclusiveAcquires);
        Failed = 1;
    }
    else
    {
        printf("PASS cached descriptor fast path bracketed by shared security lock\n");
    }

#if TESTED_HAS_LOCK_PARAM
    ResetState();
    memset(&Kcb, 0, sizeof(Kcb));
    Kcb.KeyHive = &TestCmHive.Hive;
    Kcb.KeyCell = 7;
    Descriptor = NULL;
    ExclusiveLockDepth = 1;
    Status = TestedGetKeySecurityDescriptor(&Kcb, &Descriptor, TRUE);
    if (Status != STATUS_SUCCESS || CacheCalls != 1 ||
        ExclusiveDepthAtCache != 1 || SharedAcquires != 0 ||
        ExclusiveAcquires != 0 || ExclusiveLockDepth != 1)
    {
        printf("FAIL caller-held security lock path reentered or dropped the lock: depth=%d shared=%d exclusive=%d\n",
               ExclusiveDepthAtCache, SharedAcquires, ExclusiveAcquires);
        Failed = 1;
    }
    else
    {
        printf("PASS caller-held security lock path avoids recursive acquisition\n");
    }
#endif

    ResetState();
    memset(&Kcb, 0, sizeof(Kcb));
    memset(&KeyBody, 0, sizeof(KeyBody));
    Kcb.KeyHive = &TestCmHive.Hive;
    Kcb.KeyCell = 7;
    Kcb.CachedSecurity = &TestCached;
    KeyBody.KeyControlBlock = &Kcb;
    SecurityInformation = 0;
    Status = TestedSetSecurityDescriptor(&KeyBody,
                                         &SecurityInformation,
                                         (PSECURITY_DESCRIPTOR)&TestCached.Descriptor,
                                         0,
                                         NULL);

    if (Status != STATUS_SUCCESS || AttachCalls != 1 || AssignCalls != 1)
    {
        printf("FAIL set-security path did not complete the modeled attach/assign sequence: status=%d attach=%d assign=%d\n",
               Status, AttachCalls, AssignCalls);
        Failed = 1;
    }
    else if (AssignExclusiveDepth != 1 || UnlockAfterAttachSeq == 0 ||
             AttachSeq >= AssignSeq || AssignSeq >= UnlockAfterAttachSeq)
    {
        printf("FAIL set-security KCB cache update outside the exclusive hive security lock: depth=%d order attach=%d assign=%d unlock=%d\n",
               AssignExclusiveDepth, AttachSeq, AssignSeq, UnlockAfterAttachSeq);
        Failed = 1;
    }
    else
    {
        printf("PASS set-security KCB cache update ordered inside the exclusive hive security lock\n");
    }

    if (Failed)
    {
        printf("config.security_cache_lock: FAIL\n");
        return 1;
    }
    printf("PASS: registry security-cache reads and KCB updates are serialized\n");
    return 0;
}
