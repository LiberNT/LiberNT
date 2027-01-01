/*
 * PROJECT:     LiberNT RPC runtime
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Per-thread state of the RpcSs allocator and the extended error records
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

void RPCRT4_SsProcessAttach(void);
void RPCRT4_SsThreadDetach(void);
void RPCRT4_SsProcessDetach(void);
void RPCRT4_EeProcessAttach(void);
void RPCRT4_EeThreadDetach(void);
void RPCRT4_EeProcessDetach(void);
