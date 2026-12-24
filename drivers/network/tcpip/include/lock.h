/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Map the transport spin lock names to kernel primitives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define TcpipAcquireSpinLock KeAcquireSpinLock
#define TcpipReleaseSpinLock KeReleaseSpinLock
#define TcpipAcquireSpinLockAtDpcLevel KeAcquireSpinLockAtDpcLevel
#define TcpipReleaseSpinLockFromDpcLevel KeReleaseSpinLockFromDpcLevel
