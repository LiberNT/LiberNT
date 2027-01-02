/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private resident kernel-thread exception-state lifecycle
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <ntifs.h>
#include <ndk/ketypes.h>

#ifdef __cplusplus
extern "C" {
#endif
int KiAlphaEnablePseh(const void *, size_t, uint64_t);
int KiAlphaPsehEmpty(void);
NTSTATUS KiAlphaPsehRegisterThread(PKTHREAD);
NTSTATUS KiAlphaPsehBindCurrentThread(void);
NTSTATUS KiAlphaPsehUnregisterThread(PKTHREAD);
int KiAlphaPsehPrepareSwitch(PKTHREAD, PKTHREAD);
int KiAlphaPsehPrepareSchedulerSwitch(PKTHREAD, PKTHREAD, int, void (*)(PKTHREAD, PKTHREAD));
int KiAlphaPsehRundownThread(PKTHREAD);
int KiAlphaPsehThreadRegistered(PKTHREAD);
int KiAlphaPsehThreadContextValid(PKTHREAD);
int KiAlphaPsehNeedsInitialFrame(PKTHREAD);
void KiAlphaPsehCompleteSwitch(PKTHREAD);
struct AlphaSehLease;
NTSTATUS KiAlphaPsehAdoptImages(struct AlphaSehLease *);
#ifdef __cplusplus
}
#endif
