/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private bootstrap Alpha lexical-filter registration contract
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <stdint.h>

struct _EXCEPTION_POINTERS;
typedef long (*AlphaPsehFilter)(struct _EXCEPTION_POINTERS *, int);

typedef struct AlphaPsehRegistration
{
    struct AlphaPsehRegistration *Previous;
    uintptr_t Frame, Begin, End, Callback, Target;
    uint32_t Code, Active;
} AlphaPsehRegistration;

#ifdef __cplusplus
extern "C" {
#endif
int AlphaPsehPush(AlphaPsehRegistration *);
void AlphaPsehPop(AlphaPsehRegistration *);
void AlphaPsehFinish(AlphaPsehRegistration *, int);
#ifdef __cplusplus
}
#endif
