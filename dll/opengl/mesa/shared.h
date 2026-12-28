/*
 * PROJECT:     LiberNT OpenGL software implementation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display lists and textures shared between contexts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef SHARED_H
#define SHARED_H

#include "types.h"

struct HashTable;

extern GLboolean gl_create_shared_lock(struct gl_shared_state *ss);
extern void gl_delete_shared_lock(struct gl_shared_state *ss);
extern void gl_lock_shared(struct gl_shared_state *ss);
extern void gl_unlock_shared(struct gl_shared_state *ss);
extern void gl_reference_shared_state(struct gl_shared_state *ss);
extern void gl_release_shared_state(GLcontext *ctx, struct gl_shared_state *ss);
extern void *gl_lookup_shared(struct gl_shared_state *ss, const struct HashTable *table, GLuint name);
extern GLboolean gl_share_lists(GLcontext *source, GLcontext *target);

/* context.c */
extern void gl_free_shared_state(GLcontext *ctx, struct gl_shared_state *ss);

#endif
