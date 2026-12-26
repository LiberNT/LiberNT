/*
 * PROJECT:     LiberNT combase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tells a surrogate process that no client uses its objects any more
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>

#define COBJMACROS
#include "windef.h"
#include "winbase.h"
#include "objbase.h"

#include "wine/debug.h"

#include "combase_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(ole);

static SRWLOCK Lock = SRWLOCK_INIT;
static ISurrogate *Surrogate;
static LONG Exported;
static LONG OwnExports = -1;

/***********************************************************************
 *           CoRegisterSurrogate    (combase.@)
 */
HRESULT WINAPI CoRegisterSurrogate(ISurrogate *surrogate)
{
    ISurrogate *Previous;

    TRACE("%p\n", surrogate);

    if (surrogate)
        ISurrogate_AddRef(surrogate);
    AcquireSRWLockExclusive(&Lock);
    Previous = Surrogate;
    Surrogate = surrogate;
    ReleaseSRWLockExclusive(&Lock);
    if (Previous)
        ISurrogate_Release(Previous);
    return S_OK;
}

/* What is exported before the class can be found belongs to the process itself, not to a client */
void surrogate_class_ready(void)
{
    AcquireSRWLockExclusive(&Lock);
    OwnExports = Exported;
    ReleaseSRWLockExclusive(&Lock);
}

void surrogate_object_exported(void)
{
    AcquireSRWLockExclusive(&Lock);
    ++Exported;
    assert(Exported > 0);
    ReleaseSRWLockExclusive(&Lock);
}

void surrogate_object_removed(void)
{
    ISurrogate *Unused = NULL;

    AcquireSRWLockExclusive(&Lock);
    assert(Exported > 0);
    --Exported;
    if (Surrogate && Exported == OwnExports)
    {
        Unused = Surrogate;
        ISurrogate_AddRef(Unused);
    }
    ReleaseSRWLockExclusive(&Lock);

    if (Unused)
    {
        ISurrogate_FreeSurrogate(Unused);
        ISurrogate_Release(Unused);
    }
}
