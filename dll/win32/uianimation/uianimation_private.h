/*
 * PROJECT:     LiberNT Windows Animation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Private declarations of the animation manager, transitions and timer
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef UIANIMATION_PRIVATE_H
#define UIANIMATION_PRIVATE_H

#include <stdarg.h>
#include <stdlib.h>
#include <limits.h>
#include <assert.h>
#include <math.h>

#define COBJMACROS
#include "windef.h"
#include "winbase.h"
#include "winuser.h"
#include "winerror.h"
#include "objbase.h"
#include "uianimation.h"

#include "wine/debug.h"
#include "wine/list.h"

extern HINSTANCE uianimation_instance;

HRESULT manager_create(REFIID iid, void **out);
HRESULT timer_create(REFIID iid, void **out);
HRESULT transition_library_create(REFIID iid, void **out);
HRESULT transition_factory_create(REFIID iid, void **out);

/* Transitions */

typedef enum
{
    TRANSITION_INSTANTANEOUS,
    TRANSITION_CONSTANT,
    TRANSITION_DISCRETE,
    TRANSITION_LINEAR,
    TRANSITION_LINEAR_FROM_SPEED,
    TRANSITION_SINUSOIDAL_FROM_VELOCITY,
    TRANSITION_SINUSOIDAL_FROM_RANGE,
    TRANSITION_ACCELERATE_DECELERATE,
    TRANSITION_REVERSAL,
    TRANSITION_CUBIC,
    TRANSITION_SMOOTH_STOP,
    TRANSITION_PARABOLIC,
    TRANSITION_CUSTOM,
} TRANSITION_KIND;

struct storyboard;

struct transition
{
    IUIAnimationTransition IUIAnimationTransition_iface;
    LONG ref;
    TRANSITION_KIND kind;
    double param[5];
    UI_ANIMATION_SLOPE slope;
    IUIAnimationInterpolator *interpolator;

    BOOL has_initial_value;
    BOOL has_initial_velocity;
    double initial_value;
    double initial_velocity;
    BOOL has_forced_duration;
    double forced_duration;

    /* The storyboard the transition was added to; it holds a reference on the transition. */
    struct storyboard *owner;
    BOOL used;

    /* Solved when the transition is prepared for a start value and velocity. */
    BOOL prepared;
    double x0;
    double v0;
    double duration;
    double natural_duration;
    double final_value;
    double solve[8];
};

struct transition *unsafe_impl_from_IUIAnimationTransition(IUIAnimationTransition *iface);
HRESULT transition_prepare(struct transition *transition, double value, double velocity);
void transition_sample(const struct transition *transition, double offset, double *value, double *velocity);
BOOL transition_storyboard_active(const struct transition *transition);
HRESULT transition_get_duration(struct transition *transition, double *duration);
void transition_end_state(const struct transition *transition, double *value, double *velocity);

#endif /* UIANIMATION_PRIVATE_H */
