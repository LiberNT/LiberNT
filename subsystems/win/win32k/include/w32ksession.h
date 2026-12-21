/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The window manager's state of each session, and the part of it each driver owns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifdef _W32K_SESSION_
#define W32KSESSIONAPI
#else
#define W32KSESSIONAPI DECLSPEC_IMPORT
#endif

typedef struct _W32K_SESSION_STATE
{
    ULONG SessionId;
    PVOID UserState;
    PVOID FullState;
    PVOID CddState;
} W32K_SESSION_STATE, *PW32K_SESSION_STATE;

W32KSESSIONAPI PW32K_SESSION_STATE NTAPI W32GetSessionState(VOID);
W32KSESSIONAPI PVOID NTAPI W32GetUserSessionState(VOID);

typedef VOID (NTAPI *PW32K_SESSION_PART_INITIALIZE)(_Inout_ PVOID Part);

/* One file's share of a driver's session area: the same offset in every session */
typedef struct _W32K_SESSION_PART
{
    ULONG Size;
    PULONG Offset;
    PW32K_SESSION_PART_INITIALIZE Initialize;
} W32K_SESSION_PART, *PW32K_SESSION_PART;
typedef const W32K_SESSION_PART *PCW32K_SESSION_PART;

#define W32K_DEFINE_SESSION_PART(Name, Type, Initialize) \
    static ULONG Name##Offset; \
    const W32K_SESSION_PART Name##Part = { sizeof(Type), &Name##Offset, (Initialize) }

#define W32K_DECLARE_SESSION_PART(Name) extern const W32K_SESSION_PART Name##Part

#define W32K_SESSION_PART_OF(Area, Name, Type) ((Type *)((PUCHAR)(Area) + Name##Offset))
