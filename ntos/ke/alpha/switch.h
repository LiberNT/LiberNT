/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "objects.h"
#ifdef __cplusplus
extern "C" {
#endif
NTSTATUS NTAPI KiAlphaSwitchKernelThread(PKTHREAD);
NTSTATUS NTAPI KiAlphaValidateKernelSwitch(PKTHREAD,PKTHREAD,BOOLEAN,BOOLEAN);
#ifdef __cplusplus
}
#endif
