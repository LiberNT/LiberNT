/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host stand-in for pseh2.h: the guarded block runs, the handler never does
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once
#define _SEH2_TRY {
#define _SEH2_EXCEPT(x) } if (0) {
#define _SEH2_FINALLY } {
#define _SEH2_END }
#define _SEH2_LEAVE do { } while (0)
#define _SEH2_YIELD(x) x
#define _SEH2_GetExceptionCode() ((NTSTATUS)0)
#define _SEH2_GetExceptionInformation() ((PEXCEPTION_POINTERS)0)
#define _SEH2_AbnormalTermination() 0
#define __try if (1)
#define __except(x) else if (0)
#define __finally
#define __leave
#define GetExceptionCode() ((NTSTATUS)0)
#define _exception_code() ((NTSTATUS)0)
