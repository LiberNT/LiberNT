/*
 * PROJECT:     LiberNT Windows Animation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transitions, the transition library and the transition factory
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "uianimation_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(uianimation);

#define TWO_PI (2.0 * 3.14159265358979323846)

/* Solver slots */
#define S_SIGN      0
#define S_VPEAK     1
#define S_TVIRTUAL  2
#define S_ENTRY     3
#define S_ACCEL     4
#define S_DECEL     5
#define S_T1        2
#define S_T2        3
#define S_PHASE1    4
#define S_SWITCH    5
#define S_SPEED     1
#define S_PHI       1

static const IUIAnimationTransitionVtbl transition_vtbl;

static inline struct transition *impl_from_IUIAnimationTransition(IUIAnimationTransition *iface)
{
    return CONTAINING_RECORD(iface, struct transition, IUIAnimationTransition_iface);
}

struct transition *unsafe_impl_from_IUIAnimationTransition(IUIAnimationTransition *iface)
{
    if (!iface || iface->lpVtbl != &transition_vtbl)
        return NULL;
    return impl_from_IUIAnimationTransition(iface);
}

static BOOL transition_has_duration_param(TRANSITION_KIND kind)
{
    switch (kind)
    {
    case TRANSITION_CONSTANT:
    case TRANSITION_LINEAR:
    case TRANSITION_SINUSOIDAL_FROM_VELOCITY:
    case TRANSITION_SINUSOIDAL_FROM_RANGE:
    case TRANSITION_ACCELERATE_DECELERATE:
    case TRANSITION_REVERSAL:
    case TRANSITION_CUBIC:
        return TRUE;
    default:
        return FALSE;
    }
}

static void hermite(double x0, double v0, double x1, double v1, double d, double t, double *value, double *velocity)
{
    double s, s2, s3;

    if (d <= 0.0)
    {
        *value = x1;
        *velocity = v1;
        return;
    }
    s = t / d;
    s2 = s * s;
    s3 = s2 * s;
    *value = (2 * s3 - 3 * s2 + 1) * x0 + (s3 - 2 * s2 + s) * d * v0 + (-2 * s3 + 3 * s2) * x1 + (s3 - s2) * d * v1;
    *velocity = ((6 * s2 - 6 * s) * x0 + (3 * s2 - 4 * s + 1) * d * v0 + (-6 * s2 + 6 * s) * x1 + (3 * s2 - 2 * s) * d * v1) / d;
}

/* Position and velocity on the rest-to-rest profile of an accelerate-decelerate transition */
static void accdec_profile(const struct transition *t, double tau, double *x, double *v)
{
    double vpeak = t->solve[S_VPEAK], total = t->solve[S_TVIRTUAL];
    double ta = t->param[2] * total, td = t->param[3] * total, tc = total - ta - td, u;

    if (tau <= ta && ta > 0.0)
    {
        *x = 0.5 * t->solve[S_ACCEL] * tau * tau;
        *v = t->solve[S_ACCEL] * tau;
        return;
    }
    if (tau <= ta + tc || td <= 0.0)
    {
        *x = 0.5 * vpeak * ta + vpeak * (tau - ta);
        *v = vpeak;
        return;
    }
    u = min(tau, total) - ta - tc;
    *x = 0.5 * vpeak * ta + vpeak * tc + vpeak * u - 0.5 * t->solve[S_DECEL] * u * u;
    *v = vpeak - t->solve[S_DECEL] * u;
}

static HRESULT accdec_solve(struct transition *t)
{
    double d = t->param[0], alpha = t->param[2], beta = t->param[3];
    double delta = t->final_value - t->x0, sign = delta >= 0.0 ? 1.0 : -1.0;
    double dist = delta * sign, v0 = t->v0 * sign, k = 1.0 - (alpha + beta) / 2.0;
    double a, b, c, disc, vpeak = 0.0, total, denom;

    t->solve[S_SIGN] = sign;
    t->natural_duration = d;
    if (d <= 0.0 || (dist == 0.0 && v0 == 0.0))
    {
        t->solve[S_VPEAK] = 0.0;
        t->solve[S_TVIRTUAL] = max(d, 0.0);
        t->solve[S_ENTRY] = 0.0;
        t->solve[S_ACCEL] = t->solve[S_DECEL] = 0.0;
        return S_OK;
    }

    a = d * k;
    b = -dist;
    c = alpha * v0 * (dist - 0.5 * d * v0);
    disc = b * b - 4.0 * a * c;
    if (disc >= 0.0)
        vpeak = (dist + sqrt(disc)) / (2.0 * a);

    if (disc >= 0.0 && vpeak > 0.0 && vpeak >= v0 && vpeak > alpha * v0)
    {
        total = d / (1.0 - alpha * v0 / vpeak);
        t->solve[S_ENTRY] = alpha * total * v0 / vpeak;
    }
    else
    {
        /* The start velocity exceeds the peak the duration needs: cruise at it, then decelerate, in less time. */
        vpeak = v0;
        denom = vpeak * (1.0 - alpha - beta / 2.0);
        total = denom > 0.0 ? dist / denom : 0.0;
        t->solve[S_ENTRY] = alpha * total;
        t->natural_duration = total - t->solve[S_ENTRY];
    }
    t->solve[S_VPEAK] = vpeak;
    t->solve[S_TVIRTUAL] = total;
    t->solve[S_ACCEL] = alpha > 0.0 && total > 0.0 ? vpeak / (alpha * total) : 0.0;
    t->solve[S_DECEL] = beta > 0.0 && total > 0.0 ? vpeak / (beta * total) : 0.0;
    return S_OK;
}

static void parabolic_solve(struct transition *t)
{
    double accel = fabs(t->param[2]), delta = t->param[0] - t->x0, sign = delta >= 0.0 ? 1.0 : -1.0;
    double dist = delta * sign, v0 = t->v0 * sign, v1 = t->param[1] * sign, vm, r;

    t->solve[S_SIGN] = sign;
    vm = sqrt((2.0 * accel * dist + v0 * v0 + v1 * v1) / 2.0);
    if (vm >= v0 && vm >= v1)
    {
        t->solve[S_PHASE1] = 1.0;
        t->solve[S_T1] = (vm - v0) / accel;
        t->solve[S_T2] = (vm - v1) / accel;
    }
    else
    {
        r = sqrt(max((v0 * v0 + v1 * v1 - 2.0 * accel * dist) / 2.0, 0.0));
        vm = (r <= v0 && r <= v1) ? r : -r;
        t->solve[S_PHASE1] = -1.0;
        t->solve[S_T1] = (v0 - vm) / accel;
        t->solve[S_T2] = (v1 - vm) / accel;
    }
    t->solve[S_VPEAK] = vm;
    t->solve[S_SWITCH] = v0 * t->solve[S_T1] + 0.5 * t->solve[S_PHASE1] * accel * t->solve[S_T1] * t->solve[S_T1];
    t->natural_duration = t->solve[S_T1] + t->solve[S_T2];
}

/* Value and velocity at an offset of the natural (unforced) curve */
static void transition_sample_natural(const struct transition *t, double offset, double *value, double *velocity)
{
    double d = t->natural_duration, x0 = t->x0, v0 = t->v0, w, x, v, accel, sign;

    switch (t->kind)
    {
    case TRANSITION_INSTANTANEOUS:
        *value = t->param[0];
        *velocity = 0.0;
        return;
    case TRANSITION_CONSTANT:
        *value = x0;
        *velocity = 0.0;
        return;
    case TRANSITION_DISCRETE:
        *value = offset < t->param[0] ? x0 : t->param[1];
        *velocity = 0.0;
        return;
    case TRANSITION_LINEAR:
    case TRANSITION_LINEAR_FROM_SPEED:
        if (d <= 0.0)
        {
            *value = t->final_value;
            *velocity = 0.0;
            return;
        }
        *velocity = (t->final_value - x0) / d;
        *value = x0 + *velocity * offset;
        return;
    case TRANSITION_SINUSOIDAL_FROM_VELOCITY:
        w = TWO_PI / t->param[1];
        *value = x0 + v0 / w * sin(w * offset);
        *velocity = v0 * cos(w * offset);
        return;
    case TRANSITION_SINUSOIDAL_FROM_RANGE:
        w = TWO_PI / t->param[3];
        *value = (t->param[1] + t->param[2]) / 2.0 + (t->param[2] - t->param[1]) / 2.0 * sin(w * offset + t->solve[S_PHI]);
        *velocity = (t->param[2] - t->param[1]) / 2.0 * w * cos(w * offset + t->solve[S_PHI]);
        return;
    case TRANSITION_ACCELERATE_DECELERATE:
    {
        double xs, vs;

        if (t->solve[S_TVIRTUAL] <= 0.0 || (t->solve[S_VPEAK] == 0.0 && t->final_value == x0))
        {
            *value = offset >= d ? t->final_value : x0;
            *velocity = 0.0;
            return;
        }
        accdec_profile(t, t->solve[S_ENTRY], &xs, &vs);
        accdec_profile(t, t->solve[S_ENTRY] + offset, &x, &v);
        *value = x0 + t->solve[S_SIGN] * (x - xs);
        *velocity = t->solve[S_SIGN] * v;
        return;
    }
    case TRANSITION_REVERSAL:
        if (d <= 0.0)
        {
            *value = x0;
            *velocity = -v0;
            return;
        }
        *value = x0 + v0 * (offset - offset * offset / d);
        *velocity = v0 * (1.0 - 2.0 * offset / d);
        return;
    case TRANSITION_CUBIC:
        hermite(x0, v0, t->param[1], t->param[2], d, offset, value, velocity);
        return;
    case TRANSITION_SMOOTH_STOP:
        if (t->solve[S_SIGN] != 0.0)
        {
            if (d <= 0.0)
            {
                *value = t->param[1];
                *velocity = 0.0;
                return;
            }
            *value = x0 + v0 * offset - v0 * offset * offset / (2.0 * d);
            *velocity = v0 - v0 * offset / d;
            return;
        }
        hermite(x0, v0, t->param[1], 0.0, d, offset, value, velocity);
        return;
    case TRANSITION_PARABOLIC:
        accel = fabs(t->param[2]);
        sign = t->solve[S_SIGN];
        if (offset <= t->solve[S_T1])
        {
            *value = x0 + sign * (sign * v0 * offset + 0.5 * t->solve[S_PHASE1] * accel * offset * offset);
            *velocity = sign * (sign * v0 + t->solve[S_PHASE1] * accel * offset);
            return;
        }
        offset -= t->solve[S_T1];
        *value = x0 + sign * (t->solve[S_SWITCH] + t->solve[S_VPEAK] * offset - 0.5 * t->solve[S_PHASE1] * accel * offset * offset);
        *velocity = sign * (t->solve[S_VPEAK] - t->solve[S_PHASE1] * accel * offset);
        return;
    case TRANSITION_CUSTOM:
        x = x0;
        v = 0.0;
        if (FAILED(IUIAnimationInterpolator_InterpolateValue(t->interpolator, offset, &x)))
            x = x0;
        if (FAILED(IUIAnimationInterpolator_InterpolateVelocity(t->interpolator, offset, &v)))
            v = 0.0;
        *value = x;
        *velocity = v;
        return;
    }
    *value = x0;
    *velocity = 0.0;
}

void transition_sample(const struct transition *t, double offset, double *value, double *velocity)
{
    double scale;

    assert(t->prepared);
    if (offset < 0.0)
        offset = 0.0;
    if (offset >= t->duration)
    {
        *value = t->final_value;
        transition_sample_natural(t, t->natural_duration, value, velocity);
        *value = t->final_value;
        return;
    }
    if (t->has_forced_duration && !transition_has_duration_param(t->kind) && t->kind != TRANSITION_CUSTOM &&
        t->duration > 0.0)
    {
        /* FIXME: forced durations time-scale curves whose length comes from other parameters; not measured. */
        scale = t->natural_duration / t->duration;
        transition_sample_natural(t, offset * scale, value, velocity);
        *velocity *= scale;
        return;
    }
    transition_sample_natural(t, offset, value, velocity);
}

void transition_end_state(const struct transition *t, double *value, double *velocity)
{
    assert(t->prepared);
    transition_sample(t, t->duration, value, velocity);
}

static double transition_natural_final(const struct transition *t)
{
    switch (t->kind)
    {
    case TRANSITION_INSTANTANEOUS:
        return t->param[0];
    case TRANSITION_CONSTANT:
    case TRANSITION_REVERSAL:
        return t->x0;
    case TRANSITION_DISCRETE:
        return t->param[1];
    case TRANSITION_LINEAR:
    case TRANSITION_LINEAR_FROM_SPEED:
    case TRANSITION_CUBIC:
    case TRANSITION_ACCELERATE_DECELERATE:
    case TRANSITION_SMOOTH_STOP:
        return t->param[1];
    case TRANSITION_PARABOLIC:
        return t->param[0];
    default:
        return t->x0;
    }
}

/* Solves the curve for a start value and velocity. */
HRESULT transition_prepare(struct transition *t, double value, double velocity)
{
    double d, s, mid, amp, delta, stop;
    HRESULT hr;

    t->x0 = value;
    t->v0 = velocity;
    t->prepared = FALSE;
    memset(t->solve, 0, sizeof(t->solve));
    t->final_value = transition_natural_final(t);

    switch (t->kind)
    {
    case TRANSITION_INSTANTANEOUS:
        d = 0.0;
        break;
    case TRANSITION_DISCRETE:
        d = t->param[0] + t->param[2];
        break;
    case TRANSITION_LINEAR_FROM_SPEED:
        d = fabs(t->param[1] - value) / t->param[0];
        break;
    case TRANSITION_SINUSOIDAL_FROM_VELOCITY:
        d = t->param[0];
        t->final_value = value + velocity / (TWO_PI / t->param[1]) * sin(TWO_PI / t->param[1] * d);
        break;
    case TRANSITION_SINUSOIDAL_FROM_RANGE:
        d = t->param[0];
        mid = (t->param[1] + t->param[2]) / 2.0;
        amp = (t->param[2] - t->param[1]) / 2.0;
        s = amp != 0.0 ? (value - mid) / amp : 0.0;
        s = max(-1.0, min(1.0, s));
        t->solve[S_PHI] = t->slope == UI_ANIMATION_SLOPE_INCREASING ? asin(s) : TWO_PI / 2.0 - asin(s);
        t->final_value = mid + amp * sin(TWO_PI / t->param[3] * d + t->solve[S_PHI]);
        break;
    case TRANSITION_ACCELERATE_DECELERATE:
        hr = accdec_solve(t);
        if (FAILED(hr))
            return hr;
        d = t->natural_duration;
        break;
    case TRANSITION_SMOOTH_STOP:
        delta = t->param[1] - value;
        stop = 2.0 * delta / velocity;
        if (stop >= 0.0 && stop <= t->param[0])
        {
            t->solve[S_SIGN] = 1.0;
            d = stop;
        }
        else
        {
            t->solve[S_SIGN] = 0.0;
            d = t->param[0];
        }
        break;
    case TRANSITION_PARABOLIC:
        parabolic_solve(t);
        d = t->natural_duration;
        break;
    case TRANSITION_CUSTOM:
        hr = IUIAnimationInterpolator_SetInitialValueAndVelocity(t->interpolator, value, velocity);
        if (FAILED(hr))
            return hr;
        if (t->has_forced_duration)
        {
            hr = IUIAnimationInterpolator_SetDuration(t->interpolator, t->forced_duration);
            if (FAILED(hr))
                return hr;
        }
        hr = IUIAnimationInterpolator_GetDuration(t->interpolator, &d);
        if (FAILED(hr))
            return hr;
        hr = IUIAnimationInterpolator_GetFinalValue(t->interpolator, &t->final_value);
        if (FAILED(hr))
            return hr;
        break;
    default:
        d = t->param[0];
        break;
    }

    if (t->kind != TRANSITION_ACCELERATE_DECELERATE && t->kind != TRANSITION_PARABOLIC)
        t->natural_duration = d;
    if (t->has_forced_duration && t->kind != TRANSITION_CUSTOM)
    {
        d = t->forced_duration;
        if (transition_has_duration_param(t->kind))
        {
            t->natural_duration = d;
            if (t->kind == TRANSITION_ACCELERATE_DECELERATE)
            {
                double saved = t->param[0];

                t->param[0] = d;
                hr = accdec_solve(t);
                t->param[0] = saved;
                if (FAILED(hr))
                    return hr;
                d = t->natural_duration;
            }
            else if (t->kind == TRANSITION_SINUSOIDAL_FROM_VELOCITY)
                t->final_value = value + velocity / (TWO_PI / t->param[1]) * sin(TWO_PI / t->param[1] * d);
            else if (t->kind == TRANSITION_SINUSOIDAL_FROM_RANGE)
                t->final_value = (t->param[1] + t->param[2]) / 2.0 +
                                 (t->param[2] - t->param[1]) / 2.0 * sin(TWO_PI / t->param[3] * d + t->solve[S_PHI]);
        }
    }
    if (!(d >= 0.0))
        return UI_E_INVALID_OUTPUT;
    t->duration = d;
    t->prepared = TRUE;
    return S_OK;
}

static BOOL transition_duration_depends_on_start(const struct transition *t, BOOL *needs_velocity)
{
    *needs_velocity = FALSE;
    switch (t->kind)
    {
    case TRANSITION_LINEAR_FROM_SPEED:
        return TRUE;
    case TRANSITION_ACCELERATE_DECELERATE:
    case TRANSITION_SMOOTH_STOP:
    case TRANSITION_PARABOLIC:
        *needs_velocity = TRUE;
        return TRUE;
    default:
        return FALSE;
    }
}

HRESULT transition_get_duration(struct transition *t, double *duration)
{
    struct transition copy;
    UI_ANIMATION_DEPENDENCIES value_deps = 0, velocity_deps = 0, duration_deps = 0;
    BOOL needs_velocity;
    HRESULT hr;

    *duration = 0.0;
    if (transition_storyboard_active(t))
        return UI_E_STORYBOARD_ACTIVE;
    if (t->has_forced_duration)
    {
        *duration = t->forced_duration;
        return S_OK;
    }
    if (t->kind == TRANSITION_CUSTOM)
    {
        hr = IUIAnimationInterpolator_GetDependencies(t->interpolator, &value_deps, &velocity_deps, &duration_deps);
        if (FAILED(hr))
            return hr;
        if (((value_deps & UI_ANIMATION_DEPENDENCY_DURATION) && !t->has_initial_value) ||
            ((velocity_deps & UI_ANIMATION_DEPENDENCY_DURATION) && !t->has_initial_velocity))
            return UI_E_VALUE_NOT_DETERMINED;
        return IUIAnimationInterpolator_GetDuration(t->interpolator, duration);
    }
    if (transition_duration_depends_on_start(t, &needs_velocity) &&
        (!t->has_initial_value || (needs_velocity && !t->has_initial_velocity)))
        return UI_E_VALUE_NOT_DETERMINED;

    copy = *t;
    hr = transition_prepare(&copy, t->has_initial_value ? t->initial_value : 0.0,
                            t->has_initial_velocity ? t->initial_velocity : 0.0);
    if (hr == UI_E_INVALID_OUTPUT)
        return S_OK;
    if (FAILED(hr))
        return hr;
    *duration = copy.duration;
    return S_OK;
}

static HRESULT WINAPI transition_QueryInterface(IUIAnimationTransition *iface, REFIID iid, void **out)
{
    struct transition *transition = impl_from_IUIAnimationTransition(iface);

    TRACE("(%p, %s, %p)\n", iface, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IUIAnimationTransition))
    {
        *out = &transition->IUIAnimationTransition_iface;
        IUIAnimationTransition_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI transition_AddRef(IUIAnimationTransition *iface)
{
    struct transition *transition = impl_from_IUIAnimationTransition(iface);
    ULONG ref = InterlockedIncrement(&transition->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI transition_Release(IUIAnimationTransition *iface)
{
    struct transition *transition = impl_from_IUIAnimationTransition(iface);
    LONG ref = InterlockedDecrement(&transition->ref);

    assert(ref >= 0);
    if (!ref)
    {
        if (transition->interpolator)
            IUIAnimationInterpolator_Release(transition->interpolator);
        HeapFree(GetProcessHeap(), 0, transition);
    }
    return ref;
}

static HRESULT WINAPI transition_SetInitialValue(IUIAnimationTransition *iface, DOUBLE value)
{
    struct transition *transition = impl_from_IUIAnimationTransition(iface);

    TRACE("(%p, %f)\n", iface, value);

    transition->initial_value = value;
    transition->has_initial_value = TRUE;
    return S_OK;
}

static HRESULT WINAPI transition_SetInitialVelocity(IUIAnimationTransition *iface, DOUBLE velocity)
{
    struct transition *transition = impl_from_IUIAnimationTransition(iface);

    TRACE("(%p, %f)\n", iface, velocity);

    transition->initial_velocity = velocity;
    transition->has_initial_velocity = TRUE;
    return S_OK;
}

static HRESULT WINAPI transition_IsDurationKnown(IUIAnimationTransition *iface)
{
    struct transition *transition = impl_from_IUIAnimationTransition(iface);
    double duration;
    HRESULT hr;

    TRACE("(%p)\n", iface);

    if (transition->kind == TRANSITION_LINEAR && !transition->has_forced_duration && transition->param[0] < 0.0 &&
        !transition_storyboard_active(transition))
        return UI_E_INVALID_OUTPUT;
    hr = transition_get_duration(transition, &duration);
    if (hr == UI_E_VALUE_NOT_DETERMINED)
        return S_FALSE;
    return FAILED(hr) ? hr : S_OK;
}

static HRESULT WINAPI transition_GetDuration(IUIAnimationTransition *iface, UI_ANIMATION_SECONDS *duration)
{
    struct transition *transition = impl_from_IUIAnimationTransition(iface);

    TRACE("(%p, %p)\n", iface, duration);

    if (!duration)
        return E_POINTER;
    return transition_get_duration(transition, duration);
}

static const IUIAnimationTransitionVtbl transition_vtbl =
{
    transition_QueryInterface,
    transition_AddRef,
    transition_Release,
    transition_SetInitialValue,
    transition_SetInitialVelocity,
    transition_IsDurationKnown,
    transition_GetDuration,
};

static HRESULT transition_create(TRANSITION_KIND kind, const double *params, unsigned int count,
                                 IUIAnimationInterpolator *interpolator, IUIAnimationTransition **out)
{
    struct transition *transition;

    assert(count <= ARRAY_SIZE(transition->param));
    if (!out)
        return E_POINTER;
    *out = NULL;
    transition = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*transition));
    if (!transition)
        return E_OUTOFMEMORY;
    transition->IUIAnimationTransition_iface.lpVtbl = &transition_vtbl;
    transition->ref = 1;
    transition->kind = kind;
    memcpy(transition->param, params, count * sizeof(*params));
    if (interpolator)
    {
        transition->interpolator = interpolator;
        IUIAnimationInterpolator_AddRef(interpolator);
    }
    *out = &transition->IUIAnimationTransition_iface;
    return S_OK;
}

/* Transition library */

struct transition_library
{
    IUIAnimationTransitionLibrary IUIAnimationTransitionLibrary_iface;
    LONG ref;
};

static inline struct transition_library *impl_from_IUIAnimationTransitionLibrary(IUIAnimationTransitionLibrary *iface)
{
    return CONTAINING_RECORD(iface, struct transition_library, IUIAnimationTransitionLibrary_iface);
}

static HRESULT WINAPI library_QueryInterface(IUIAnimationTransitionLibrary *iface, REFIID iid, void **out)
{
    TRACE("(%p, %s, %p)\n", iface, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IUIAnimationTransitionLibrary))
    {
        *out = iface;
        IUIAnimationTransitionLibrary_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI library_AddRef(IUIAnimationTransitionLibrary *iface)
{
    struct transition_library *library = impl_from_IUIAnimationTransitionLibrary(iface);
    ULONG ref = InterlockedIncrement(&library->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI library_Release(IUIAnimationTransitionLibrary *iface)
{
    struct transition_library *library = impl_from_IUIAnimationTransitionLibrary(iface);
    LONG ref = InterlockedDecrement(&library->ref);

    assert(ref >= 0);
    if (!ref)
    {
        HeapFree(GetProcessHeap(), 0, library);
    }
    return ref;
}

static HRESULT WINAPI library_CreateInstantaneousTransition(IUIAnimationTransitionLibrary *iface, double final_value,
                                                            IUIAnimationTransition **transition)
{
    TRACE("(%p, %f, %p)\n", iface, final_value, transition);
    return transition_create(TRANSITION_INSTANTANEOUS, &final_value, 1, NULL, transition);
}

static HRESULT WINAPI library_CreateConstantTransition(IUIAnimationTransitionLibrary *iface, double duration,
                                                       IUIAnimationTransition **transition)
{
    TRACE("(%p, %f, %p)\n", iface, duration, transition);

    if (!(duration >= 0.0))
        return E_INVALIDARG;
    return transition_create(TRANSITION_CONSTANT, &duration, 1, NULL, transition);
}

static HRESULT WINAPI library_CreateDiscreteTransition(IUIAnimationTransitionLibrary *iface, double delay,
                                                       double final_value, double hold,
                                                       IUIAnimationTransition **transition)
{
    double params[3] = { delay, final_value, hold };

    TRACE("(%p, %f, %f, %f, %p)\n", iface, delay, final_value, hold, transition);

    if (!(delay >= 0.0))
        return E_INVALIDARG;
    return transition_create(TRANSITION_DISCRETE, params, 3, NULL, transition);
}

static HRESULT WINAPI library_CreateLinearTransition(IUIAnimationTransitionLibrary *iface, double duration,
                                                     double final_value, IUIAnimationTransition **transition)
{
    double params[2] = { duration, final_value };

    TRACE("(%p, %f, %f, %p)\n", iface, duration, final_value, transition);
    return transition_create(TRANSITION_LINEAR, params, 2, NULL, transition);
}

static HRESULT WINAPI library_CreateLinearTransitionFromSpeed(IUIAnimationTransitionLibrary *iface, double speed,
                                                              double final_value, IUIAnimationTransition **transition)
{
    double params[2] = { speed, final_value };

    TRACE("(%p, %f, %f, %p)\n", iface, speed, final_value, transition);

    if (!(speed > 0.0))
        return E_INVALIDARG;
    return transition_create(TRANSITION_LINEAR_FROM_SPEED, params, 2, NULL, transition);
}

static HRESULT WINAPI library_CreateSinusoidalTransitionFromVelocity(IUIAnimationTransitionLibrary *iface,
                                                                     double duration, double period,
                                                                     IUIAnimationTransition **transition)
{
    double params[2] = { duration, period };

    TRACE("(%p, %f, %f, %p)\n", iface, duration, period, transition);

    if (!(period > 0.0))
        return E_INVALIDARG;
    return transition_create(TRANSITION_SINUSOIDAL_FROM_VELOCITY, params, 2, NULL, transition);
}

static HRESULT WINAPI library_CreateSinusoidalTransitionFromRange(IUIAnimationTransitionLibrary *iface,
                                                                  double duration, double minimum_value,
                                                                  double maximum_value, double period,
                                                                  UI_ANIMATION_SLOPE slope,
                                                                  IUIAnimationTransition **transition)
{
    double params[4] = { duration, minimum_value, maximum_value, period };
    HRESULT hr;

    TRACE("(%p, %f, %f, %f, %f, %d, %p)\n", iface, duration, minimum_value, maximum_value, period, slope, transition);

    if (!(period > 0.0) || (slope != UI_ANIMATION_SLOPE_INCREASING && slope != UI_ANIMATION_SLOPE_DECREASING))
        return E_INVALIDARG;
    hr = transition_create(TRANSITION_SINUSOIDAL_FROM_RANGE, params, 4, NULL, transition);
    if (SUCCEEDED(hr))
        impl_from_IUIAnimationTransition(*transition)->slope = slope;
    return hr;
}

static HRESULT WINAPI library_CreateAccelerateDecelerateTransition(IUIAnimationTransitionLibrary *iface,
                                                                   double duration, double final_value,
                                                                   double acceleration_ratio,
                                                                   double deceleration_ratio,
                                                                   IUIAnimationTransition **transition)
{
    double params[4] = { duration, final_value, acceleration_ratio, deceleration_ratio };

    TRACE("(%p, %f, %f, %f, %f, %p)\n", iface, duration, final_value, acceleration_ratio, deceleration_ratio,
          transition);

    if (!(acceleration_ratio >= 0.0) || !(deceleration_ratio >= 0.0) ||
        !(acceleration_ratio + deceleration_ratio <= 1.0))
        return E_INVALIDARG;
    return transition_create(TRANSITION_ACCELERATE_DECELERATE, params, 4, NULL, transition);
}

static HRESULT WINAPI library_CreateReversalTransition(IUIAnimationTransitionLibrary *iface, double duration,
                                                       IUIAnimationTransition **transition)
{
    TRACE("(%p, %f, %p)\n", iface, duration, transition);
    return transition_create(TRANSITION_REVERSAL, &duration, 1, NULL, transition);
}

static HRESULT WINAPI library_CreateCubicTransition(IUIAnimationTransitionLibrary *iface, double duration,
                                                    double final_value, double final_velocity,
                                                    IUIAnimationTransition **transition)
{
    double params[3] = { duration, final_value, final_velocity };

    TRACE("(%p, %f, %f, %f, %p)\n", iface, duration, final_value, final_velocity, transition);
    return transition_create(TRANSITION_CUBIC, params, 3, NULL, transition);
}

static HRESULT WINAPI library_CreateSmoothStopTransition(IUIAnimationTransitionLibrary *iface,
                                                         double maximum_duration, double final_value,
                                                         IUIAnimationTransition **transition)
{
    double params[2] = { maximum_duration, final_value };

    TRACE("(%p, %f, %f, %p)\n", iface, maximum_duration, final_value, transition);
    return transition_create(TRANSITION_SMOOTH_STOP, params, 2, NULL, transition);
}

static HRESULT WINAPI library_CreateParabolicTransitionFromAcceleration(IUIAnimationTransitionLibrary *iface,
                                                                        double final_value, double final_velocity,
                                                                        double acceleration,
                                                                        IUIAnimationTransition **transition)
{
    double params[3] = { final_value, final_velocity, acceleration };

    TRACE("(%p, %f, %f, %f, %p)\n", iface, final_value, final_velocity, acceleration, transition);

    if (acceleration == 0.0 || isnan(acceleration))
        return E_INVALIDARG;
    return transition_create(TRANSITION_PARABOLIC, params, 3, NULL, transition);
}

static const IUIAnimationTransitionLibraryVtbl library_vtbl =
{
    library_QueryInterface,
    library_AddRef,
    library_Release,
    library_CreateInstantaneousTransition,
    library_CreateConstantTransition,
    library_CreateDiscreteTransition,
    library_CreateLinearTransition,
    library_CreateLinearTransitionFromSpeed,
    library_CreateSinusoidalTransitionFromVelocity,
    library_CreateSinusoidalTransitionFromRange,
    library_CreateAccelerateDecelerateTransition,
    library_CreateReversalTransition,
    library_CreateCubicTransition,
    library_CreateSmoothStopTransition,
    library_CreateParabolicTransitionFromAcceleration,
};

HRESULT transition_library_create(REFIID iid, void **out)
{
    struct transition_library *library;
    HRESULT hr;

    library = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*library));
    if (!library)
        return E_OUTOFMEMORY;
    library->IUIAnimationTransitionLibrary_iface.lpVtbl = &library_vtbl;
    library->ref = 1;
    hr = IUIAnimationTransitionLibrary_QueryInterface(&library->IUIAnimationTransitionLibrary_iface, iid, out);
    IUIAnimationTransitionLibrary_Release(&library->IUIAnimationTransitionLibrary_iface);
    return hr;
}

/* Transition factory */

struct transition_factory
{
    IUIAnimationTransitionFactory IUIAnimationTransitionFactory_iface;
    LONG ref;
};

static inline struct transition_factory *impl_from_IUIAnimationTransitionFactory(IUIAnimationTransitionFactory *iface)
{
    return CONTAINING_RECORD(iface, struct transition_factory, IUIAnimationTransitionFactory_iface);
}

static HRESULT WINAPI factory_QueryInterface(IUIAnimationTransitionFactory *iface, REFIID iid, void **out)
{
    TRACE("(%p, %s, %p)\n", iface, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IUIAnimationTransitionFactory))
    {
        *out = iface;
        IUIAnimationTransitionFactory_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI factory_AddRef(IUIAnimationTransitionFactory *iface)
{
    struct transition_factory *factory = impl_from_IUIAnimationTransitionFactory(iface);
    ULONG ref = InterlockedIncrement(&factory->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI factory_Release(IUIAnimationTransitionFactory *iface)
{
    struct transition_factory *factory = impl_from_IUIAnimationTransitionFactory(iface);
    LONG ref = InterlockedDecrement(&factory->ref);

    assert(ref >= 0);
    if (!ref)
    {
        HeapFree(GetProcessHeap(), 0, factory);
    }
    return ref;
}

static HRESULT WINAPI factory_CreateTransition(IUIAnimationTransitionFactory *iface,
                                               IUIAnimationInterpolator *interpolator,
                                               IUIAnimationTransition **transition)
{
    TRACE("(%p, %p, %p)\n", iface, interpolator, transition);

    if (!interpolator)
        return E_POINTER;
    return transition_create(TRANSITION_CUSTOM, NULL, 0, interpolator, transition);
}

static const IUIAnimationTransitionFactoryVtbl factory_vtbl =
{
    factory_QueryInterface,
    factory_AddRef,
    factory_Release,
    factory_CreateTransition,
};

HRESULT transition_factory_create(REFIID iid, void **out)
{
    struct transition_factory *factory;
    HRESULT hr;

    factory = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*factory));
    if (!factory)
        return E_OUTOFMEMORY;
    factory->IUIAnimationTransitionFactory_iface.lpVtbl = &factory_vtbl;
    factory->ref = 1;
    hr = IUIAnimationTransitionFactory_QueryInterface(&factory->IUIAnimationTransitionFactory_iface, iid, out);
    IUIAnimationTransitionFactory_Release(&factory->IUIAnimationTransitionFactory_iface);
    return hr;
}
