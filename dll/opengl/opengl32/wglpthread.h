/*
 * PROJECT:     LiberNT OpenGL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Wine OpenGL layer's mutex over a recursive critical section
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef CRITICAL_SECTION pthread_mutex_t;

static inline int pthread_mutex_lock( pthread_mutex_t *mutex )
{
    EnterCriticalSection( mutex );
    return 0;
}

static inline int pthread_mutex_unlock( pthread_mutex_t *mutex )
{
    LeaveCriticalSection( mutex );
    return 0;
}
