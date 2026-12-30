/*
 * PROJECT:     LiberNT OpenGL software implementation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display lists and textures shared between contexts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdlib.h>
#include <windows.h>
#include <GL/gl.h>
#include "context.h"
#include "hash.h"
#include "shared.h"
#include "types.h"

static SRWLOCK ShareLock = SRWLOCK_INIT;

GLboolean gl_create_shared_lock(struct gl_shared_state *ss)
{
    CRITICAL_SECTION *lock = malloc(sizeof(*lock));

    if (!lock)
        return GL_FALSE;
    InitializeCriticalSection(lock);
    ss->Lock = lock;
    return GL_TRUE;
}

void gl_delete_shared_lock(struct gl_shared_state *ss)
{
    DeleteCriticalSection(ss->Lock);
    free(ss->Lock);
    ss->Lock = NULL;
}

void gl_lock_shared(struct gl_shared_state *ss)
{
    EnterCriticalSection(ss->Lock);
}

void gl_unlock_shared(struct gl_shared_state *ss)
{
    LeaveCriticalSection(ss->Lock);
}

void gl_reference_shared_state(struct gl_shared_state *ss)
{
    InterlockedIncrement((LONG *)&ss->RefCount);
}

void gl_release_shared_state(GLcontext *ctx, struct gl_shared_state *ss)
{
    LONG count = InterlockedDecrement((LONG *)&ss->RefCount);

    assert(count >= 0);
    if (count == 0)
        gl_free_shared_state(ctx, ss);
}

void *gl_lookup_shared(struct gl_shared_state *ss, const struct HashTable *table, GLuint name)
{
    void *data;

    gl_lock_shared(ss);
    data = HashLookup(table, name);
    gl_unlock_shared(ss);
    return data;
}

GLboolean gl_share_lists(GLcontext *source, GLcontext *target)
{
    struct gl_shared_state *old = target->Shared;

    AcquireSRWLockExclusive(&ShareLock);
    if (old == source->Shared || old->RefCount != 1 ||
        HashFirstEntry(old->DisplayList) || HashFirstEntry(old->TexObjects))
    {
        ReleaseSRWLockExclusive(&ShareLock);
        return GL_FALSE;
    }

    gl_reference_shared_state(source->Shared);
    target->Shared = source->Shared;
    ReleaseSRWLockExclusive(&ShareLock);

    gl_release_shared_state(target, old);
    return GL_TRUE;
}
