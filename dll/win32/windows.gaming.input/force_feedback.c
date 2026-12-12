/* WinRT Windows.Gaming.Input implementation
 *
 * Copyright 2022 Rémi Bernon for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "private.h"

#include "math.h"

#include "ddk/hidsdi.h"
#include "dinput.h"
#ifdef __REACTOS__
#include <assert.h>
#include "dinputd.h"
#include "wine/hid.h"
#endif
#include "hidusage.h"
#include "provider.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(input);

struct effect
{
    IWineForceFeedbackEffectImpl IWineForceFeedbackEffectImpl_iface;
    IForceFeedbackEffect IForceFeedbackEffect_iface;
    IInspectable *IInspectable_outer;
    LONG ref;

    CRITICAL_SECTION cs;
    IDirectInputEffect *effect;

    GUID type;
    DWORD axes[3];
    LONG directions[3];
    ULONG repeat_count;
    DICONSTANTFORCE constant_force;
    DIRAMPFORCE ramp_force;
    DICONDITION condition;
    DIPERIODIC periodic;
    DIENVELOPE envelope;
    DIEFFECT params;
#ifdef __REACTOS__
    IDirectInputEffectDriver *driver;
    DWORD handle;
    DWORD object_axes[3];
    DIEFFECT loaded;
    LONG loaded_directions[3];
    BYTE loaded_type_specific[sizeof(DICONDITION)];
    DIENVELOPE loaded_envelope;
#endif
};

static inline struct effect *impl_from_IWineForceFeedbackEffectImpl( IWineForceFeedbackEffectImpl *iface )
{
    return CONTAINING_RECORD( iface, struct effect, IWineForceFeedbackEffectImpl_iface );
}

static HRESULT WINAPI effect_impl_QueryInterface( IWineForceFeedbackEffectImpl *iface, REFIID iid, void **out )
{
    struct effect *impl = impl_from_IWineForceFeedbackEffectImpl( iface );

    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IAgileObject ) ||
        IsEqualGUID( iid, &IID_IWineForceFeedbackEffectImpl ))
    {
        IWineForceFeedbackEffectImpl_AddRef( (*out = &impl->IWineForceFeedbackEffectImpl_iface) );
        return S_OK;
    }

    if (IsEqualGUID( iid, &IID_IForceFeedbackEffect ))
    {
        IInspectable_AddRef( (*out = &impl->IForceFeedbackEffect_iface) );
        return S_OK;
    }

    FIXME( "%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid( iid ) );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI effect_impl_AddRef( IWineForceFeedbackEffectImpl *iface )
{
    struct effect *impl = impl_from_IWineForceFeedbackEffectImpl( iface );
    ULONG ref = InterlockedIncrement( &impl->ref );
    TRACE( "iface %p increasing refcount to %lu.\n", iface, ref );
    return ref;
}

static ULONG WINAPI effect_impl_Release( IWineForceFeedbackEffectImpl *iface )
{
    struct effect *impl = impl_from_IWineForceFeedbackEffectImpl( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    TRACE( "iface %p decreasing refcount to %lu.\n", iface, ref );

    if (!ref)
    {
#ifdef __REACTOS__
        if (impl->handle) IDirectInputEffectDriver_DestroyEffect( impl->driver, 0, impl->handle );
        if (impl->driver) IDirectInputEffectDriver_Release( impl->driver );
#endif
        if (impl->effect) IDirectInputEffect_Release( impl->effect );
        impl->cs.DebugInfo->Spare[0] = 0;
        DeleteCriticalSection( &impl->cs );
        free( impl );
    }

    return ref;
}

static int effect_reorient_direction( const WineForceFeedbackEffectParameters *params, Vector3 *direction )
{
    int sign = +1;

    switch (params->type)
    {
    case WineForceFeedbackEffectType_Constant:
        *direction = params->constant.direction;
        sign = params->constant.direction.X < 0 ? -1 : +1;
        break;

    case WineForceFeedbackEffectType_Ramp:
        *direction = params->ramp.start_vector;
        sign = params->ramp.start_vector.X < 0 ? -1 : +1;
        break;

    case WineForceFeedbackEffectType_Periodic_SineWave:
    case WineForceFeedbackEffectType_Periodic_TriangleWave:
    case WineForceFeedbackEffectType_Periodic_SquareWave:
    case WineForceFeedbackEffectType_Periodic_SawtoothWaveDown:
    case WineForceFeedbackEffectType_Periodic_SawtoothWaveUp:
        *direction = params->periodic.direction;
        break;

    case WineForceFeedbackEffectType_Condition_Spring:
    case WineForceFeedbackEffectType_Condition_Damper:
    case WineForceFeedbackEffectType_Condition_Inertia:
    case WineForceFeedbackEffectType_Condition_Friction:
        *direction = params->condition.direction;
        sign = -1;
        break;
    }

    direction->X *= -sign;
    direction->Y *= -sign;
    direction->Z *= -sign;

    return sign;
}

#ifdef __REACTOS__
static USAGE effect_guid_to_usage( const GUID *guid )
{
    if (IsEqualGUID( guid, &GUID_ConstantForce )) return PID_USAGE_ET_CONSTANT_FORCE;
    if (IsEqualGUID( guid, &GUID_RampForce )) return PID_USAGE_ET_RAMP;
    if (IsEqualGUID( guid, &GUID_Square )) return PID_USAGE_ET_SQUARE;
    if (IsEqualGUID( guid, &GUID_Sine )) return PID_USAGE_ET_SINE;
    if (IsEqualGUID( guid, &GUID_Triangle )) return PID_USAGE_ET_TRIANGLE;
    if (IsEqualGUID( guid, &GUID_SawtoothUp )) return PID_USAGE_ET_SAWTOOTH_UP;
    if (IsEqualGUID( guid, &GUID_SawtoothDown )) return PID_USAGE_ET_SAWTOOTH_DOWN;
    if (IsEqualGUID( guid, &GUID_Spring )) return PID_USAGE_ET_SPRING;
    if (IsEqualGUID( guid, &GUID_Damper )) return PID_USAGE_ET_DAMPER;
    if (IsEqualGUID( guid, &GUID_Inertia )) return PID_USAGE_ET_INERTIA;
    if (IsEqualGUID( guid, &GUID_Friction )) return PID_USAGE_ET_FRICTION;
    return 0;
}

C_ASSERT( sizeof(DICONDITION) >= sizeof(DIPERIODIC) );
C_ASSERT( sizeof(DICONDITION) >= sizeof(DIRAMPFORCE) );
C_ASSERT( sizeof(DICONDITION) >= sizeof(DICONSTANTFORCE) );

static void effect_save_loaded( struct effect *impl )
{
    assert( impl->params.cbTypeSpecificParams <= sizeof(impl->loaded_type_specific) );
    impl->loaded = impl->params;
    memcpy( impl->loaded_directions, impl->directions, sizeof(impl->directions) );
    memcpy( impl->loaded_type_specific, impl->params.lpvTypeSpecificParams, impl->params.cbTypeSpecificParams );
    if (impl->params.lpEnvelope) impl->loaded_envelope = impl->envelope;
    impl->loaded.lpEnvelope = impl->params.lpEnvelope ? &impl->loaded_envelope : NULL;
}

static HRESULT effect_download( struct effect *impl, DWORD flags )
{
    DIEFFECT params = impl->params;
    DWORD modified = 0;
    HRESULT hr;

    assert( impl->handle );

    if (flags & DIEP_DURATION) modified |= DIEP_DURATION;
    if ((flags & DIEP_GAIN) && impl->params.dwGain != impl->loaded.dwGain) modified |= DIEP_GAIN;
    if ((flags & DIEP_SAMPLEPERIOD) && impl->params.dwSamplePeriod != impl->loaded.dwSamplePeriod)
        modified |= DIEP_SAMPLEPERIOD;
    if ((flags & DIEP_STARTDELAY) && impl->params.dwStartDelay != impl->loaded.dwStartDelay)
        modified |= DIEP_STARTDELAY;
    if ((flags & DIEP_TRIGGERREPEATINTERVAL) && impl->params.dwTriggerRepeatInterval != impl->loaded.dwTriggerRepeatInterval)
        modified |= DIEP_TRIGGERREPEATINTERVAL;
    if ((flags & DIEP_TRIGGERBUTTON) && impl->params.dwTriggerButton != impl->loaded.dwTriggerButton)
        modified |= DIEP_TRIGGERBUTTON;
    if ((flags & DIEP_DIRECTION) && memcmp( impl->directions, impl->loaded_directions, impl->params.cAxes * sizeof(LONG) ))
        modified |= DIEP_DIRECTION;
    if ((flags & DIEP_TYPESPECIFICPARAMS) && memcmp( impl->params.lpvTypeSpecificParams, impl->loaded_type_specific,
                                                     impl->params.cbTypeSpecificParams ))
        modified |= DIEP_TYPESPECIFICPARAMS;
    if ((flags & DIEP_ENVELOPE) && impl->params.lpEnvelope &&
        (!impl->loaded.lpEnvelope || memcmp( &impl->envelope, &impl->loaded_envelope, sizeof(DIENVELOPE) )))
        modified |= DIEP_ENVELOPE;
    if (!modified) return S_OK;

    params.dwFlags = (params.dwFlags & ~DIEFF_OBJECTOFFSETS) | DIEFF_OBJECTIDS;
    params.rgdwAxes = impl->object_axes;
    hr = IDirectInputEffectDriver_DownloadEffect( impl->driver, 0, MAKELONG( effect_guid_to_usage( &impl->type ), HID_USAGE_PAGE_PID ),
                                                  &impl->handle, &params, modified );
    if (SUCCEEDED(hr)) effect_save_loaded( impl );
    return hr;
}

#endif
static HRESULT WINAPI effect_impl_put_Parameters( IWineForceFeedbackEffectImpl *iface, WineForceFeedbackEffectParameters params,
                                                  WineForceFeedbackEffectEnvelope *envelope )
{
    struct effect *impl = impl_from_IWineForceFeedbackEffectImpl( iface );
    Vector3 direction = {0};
    double magnitude = 0;
    DWORD count = 0;
    HRESULT hr;
    int sign;

    TRACE( "iface %p, params %p, envelope %p.\n", iface, &params, envelope );

    EnterCriticalSection( &impl->cs );

    sign = effect_reorient_direction( &params, &direction );
    /* Y and Z axes seems to be always ignored, is it really the case? */
    magnitude += direction.X * direction.X;

    switch (params.type)
    {
    case WineForceFeedbackEffectType_Constant:
        impl->repeat_count = params.constant.repeat_count;
        impl->constant_force.lMagnitude = sign * round( params.constant.gain * sqrt( magnitude ) * 10000 );
        impl->params.dwDuration = min( max( params.constant.duration.Duration / 10, 0 ), INFINITE );
        impl->params.dwStartDelay = min( max( params.constant.start_delay.Duration / 10, 0 ), INFINITE );
        break;

    case WineForceFeedbackEffectType_Ramp:
        impl->repeat_count = params.ramp.repeat_count;
        impl->ramp_force.lStart = sign * round( params.ramp.gain * sqrt( magnitude ) * 10000 );
        impl->ramp_force.lEnd = round( params.ramp.gain * params.ramp.end_vector.X * 10000 );
        impl->params.dwDuration = min( max( params.ramp.duration.Duration / 10, 0 ), INFINITE );
        impl->params.dwStartDelay = min( max( params.ramp.start_delay.Duration / 10, 0 ), INFINITE );
        break;

    case WineForceFeedbackEffectType_Periodic_SineWave:
    case WineForceFeedbackEffectType_Periodic_TriangleWave:
    case WineForceFeedbackEffectType_Periodic_SquareWave:
    case WineForceFeedbackEffectType_Periodic_SawtoothWaveDown:
    case WineForceFeedbackEffectType_Periodic_SawtoothWaveUp:
        impl->repeat_count = params.periodic.repeat_count;
        impl->periodic.dwMagnitude = round( params.periodic.gain * 10000 );
        impl->periodic.dwPeriod = 1000000 / params.periodic.frequency;
        impl->periodic.dwPhase = round( params.periodic.phase * 36000 );
        impl->periodic.lOffset = round( params.periodic.bias * 10000 );
        impl->params.dwDuration = min( max( params.periodic.duration.Duration / 10, 0 ), INFINITE );
        impl->params.dwStartDelay = min( max( params.periodic.start_delay.Duration / 10, 0 ), INFINITE );
        break;

    case WineForceFeedbackEffectType_Condition_Spring:
    case WineForceFeedbackEffectType_Condition_Damper:
    case WineForceFeedbackEffectType_Condition_Inertia:
    case WineForceFeedbackEffectType_Condition_Friction:
        impl->repeat_count = 1;
        impl->condition.lPositiveCoefficient = round( atan( params.condition.positive_coeff ) / M_PI_2 * 10000 );
        impl->condition.lNegativeCoefficient = round( atan( params.condition.negative_coeff ) / M_PI_2 * 10000 );
        impl->condition.dwPositiveSaturation = round( params.condition.max_positive_magnitude * 10000 );
        impl->condition.dwNegativeSaturation = round( params.condition.max_negative_magnitude * 10000 );
        impl->condition.lDeadBand = round( params.condition.deadzone * 10000 );
        impl->condition.lOffset = round( params.condition.bias * 10000 );
        impl->params.dwDuration = -1;
        impl->params.dwStartDelay = 0;
        break;
    }

    if (impl->axes[count] == DIJOFS_X) impl->directions[count++] = round( direction.X * 10000 );
    if (impl->axes[count] == DIJOFS_Y) impl->directions[count++] = round( direction.Y * 10000 );
    if (impl->axes[count] == DIJOFS_Z) impl->directions[count++] = round( direction.Z * 10000 );

    if (!envelope) impl->params.lpEnvelope = NULL;
    else
    {
        impl->envelope.dwAttackTime = min( max( envelope->attack_duration.Duration / 10, 0 ), INFINITE );
        impl->envelope.dwAttackLevel = round( envelope->attack_gain * 10000 );
        impl->envelope.dwFadeTime = impl->params.dwDuration - min( max( envelope->release_duration.Duration / 10, 0 ), INFINITE );
        impl->envelope.dwFadeLevel = round( envelope->release_gain * 10000 );
        impl->params.lpEnvelope = &impl->envelope;
    }

#ifdef __REACTOS__
    if (!impl->handle) hr = S_OK;
    else hr = effect_download( impl, DIEP_ALLPARAMS & ~DIEP_AXES );
#else
    if (!impl->effect) hr = S_OK;
    else hr = IDirectInputEffect_SetParameters( impl->effect, &impl->params, DIEP_ALLPARAMS & ~DIEP_AXES );
#endif
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static const struct IWineForceFeedbackEffectImplVtbl effect_impl_vtbl =
{
    effect_impl_QueryInterface,
    effect_impl_AddRef,
    effect_impl_Release,
    /* IWineForceFeedbackEffectImpl methods */
    effect_impl_put_Parameters,
};

DEFINE_IINSPECTABLE_OUTER( effect, IForceFeedbackEffect, struct effect, IInspectable_outer )

static HRESULT WINAPI effect_get_Gain( IForceFeedbackEffect *iface, DOUBLE *value )
{
    struct effect *impl = impl_from_IForceFeedbackEffect( iface );

    TRACE( "iface %p, value %p.\n", iface, value );

    EnterCriticalSection( &impl->cs );
    *value = impl->params.dwGain / 10000.;
    LeaveCriticalSection( &impl->cs );

    return S_OK;
}

static HRESULT WINAPI effect_put_Gain( IForceFeedbackEffect *iface, DOUBLE value )
{
    struct effect *impl = impl_from_IForceFeedbackEffect( iface );
    HRESULT hr;

    TRACE( "iface %p, value %f.\n", iface, value );

    EnterCriticalSection( &impl->cs );
    impl->params.dwGain = round( value * 10000 );
#ifdef __REACTOS__
    if (!impl->handle) hr = S_FALSE;
    else hr = effect_download( impl, DIEP_GAIN );
#else
    if (!impl->effect) hr = S_FALSE;
    else hr = IDirectInputEffect_SetParameters( impl->effect, &impl->params, DIEP_GAIN );
#endif
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static HRESULT WINAPI effect_get_State( IForceFeedbackEffect *iface, ForceFeedbackEffectState *value )
{
    struct effect *impl = impl_from_IForceFeedbackEffect( iface );
    DWORD status;
    HRESULT hr;

    TRACE( "iface %p, value %p.\n", iface, value );

    EnterCriticalSection( &impl->cs );
#ifdef __REACTOS__
    if (!impl->handle)
        *value = ForceFeedbackEffectState_Stopped;
    else if (FAILED(hr = IDirectInputEffectDriver_GetEffectStatus( impl->driver, 0, impl->handle, &status )))
#else
    if (!impl->effect)
        *value = ForceFeedbackEffectState_Stopped;
    else if (FAILED(hr = IDirectInputEffect_GetEffectStatus( impl->effect, &status )))
#endif
        *value = ForceFeedbackEffectState_Faulted;
    else
    {
        if (status == DIEGES_PLAYING) *value = ForceFeedbackEffectState_Running;
        else *value = ForceFeedbackEffectState_Stopped;
    }
    LeaveCriticalSection( &impl->cs );

    return S_OK;
}

static HRESULT WINAPI effect_Start( IForceFeedbackEffect *iface )
{
    struct effect *impl = impl_from_IForceFeedbackEffect( iface );
#ifdef __REACTOS__
    HRESULT hr = 0x86854003;
#else
    HRESULT hr = E_UNEXPECTED;
#endif
    DWORD flags = 0;

    TRACE( "iface %p.\n", iface );

    EnterCriticalSection( &impl->cs );
#ifdef __REACTOS__
    if (impl->handle) hr = IDirectInputEffectDriver_StartEffect( impl->driver, 0, impl->handle, flags, impl->repeat_count );
#else
    if (impl->effect) hr = IDirectInputEffect_Start( impl->effect, impl->repeat_count, flags );
#endif
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static HRESULT WINAPI effect_Stop( IForceFeedbackEffect *iface )
{
    struct effect *impl = impl_from_IForceFeedbackEffect( iface );
#ifdef __REACTOS__
    HRESULT hr = 0x86854003;
#else
    HRESULT hr = E_UNEXPECTED;
#endif

    TRACE( "iface %p.\n", iface );

    EnterCriticalSection( &impl->cs );
#ifdef __REACTOS__
    if (impl->handle) hr = IDirectInputEffectDriver_StopEffect( impl->driver, 0, impl->handle );
#else
    if (impl->effect) hr = IDirectInputEffect_Stop( impl->effect );
#endif
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static const struct IForceFeedbackEffectVtbl effect_vtbl =
{
    effect_QueryInterface,
    effect_AddRef,
    effect_Release,
    /* IInspectable methods */
    effect_GetIids,
    effect_GetRuntimeClassName,
    effect_GetTrustLevel,
    /* IForceFeedbackEffect methods */
    effect_get_Gain,
    effect_put_Gain,
    effect_get_State,
    effect_Start,
    effect_Stop,
};

HRESULT force_feedback_effect_create( enum WineForceFeedbackEffectType type, IInspectable *outer, IWineForceFeedbackEffectImpl **out )
{
    struct effect *impl;

    TRACE( "outer %p, out %p\n", outer, out );

    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IWineForceFeedbackEffectImpl_iface.lpVtbl = &effect_impl_vtbl;
    impl->IForceFeedbackEffect_iface.lpVtbl = &effect_vtbl;
    impl->IInspectable_outer = outer;
    impl->ref = 1;

    switch (type)
    {
    case WineForceFeedbackEffectType_Constant:
        impl->type = GUID_ConstantForce;
        impl->params.lpvTypeSpecificParams = &impl->constant_force;
        impl->params.cbTypeSpecificParams = sizeof(impl->constant_force);
        break;

    case WineForceFeedbackEffectType_Ramp:
        impl->type = GUID_RampForce;
        impl->params.lpvTypeSpecificParams = &impl->ramp_force;
        impl->params.cbTypeSpecificParams = sizeof(impl->ramp_force);
        break;

    case WineForceFeedbackEffectType_Periodic_SineWave:
        impl->type = GUID_Sine;
        goto WineForceFeedbackEffectType_Periodic;
    case WineForceFeedbackEffectType_Periodic_TriangleWave:
        impl->type = GUID_Triangle;
        goto WineForceFeedbackEffectType_Periodic;
    case WineForceFeedbackEffectType_Periodic_SquareWave:
        impl->type = GUID_Square;
        goto WineForceFeedbackEffectType_Periodic;
    case WineForceFeedbackEffectType_Periodic_SawtoothWaveDown:
        impl->type = GUID_SawtoothDown;
        goto WineForceFeedbackEffectType_Periodic;
    case WineForceFeedbackEffectType_Periodic_SawtoothWaveUp:
        impl->type = GUID_SawtoothUp;
        goto WineForceFeedbackEffectType_Periodic;
    WineForceFeedbackEffectType_Periodic:
        impl->params.lpvTypeSpecificParams = &impl->periodic;
        impl->params.cbTypeSpecificParams = sizeof(impl->periodic);
        break;

    case WineForceFeedbackEffectType_Condition_Spring:
        impl->type = GUID_Spring;
        goto WineForceFeedbackEffectType_Condition;
    case WineForceFeedbackEffectType_Condition_Damper:
        impl->type = GUID_Damper;
        goto WineForceFeedbackEffectType_Condition;
    case WineForceFeedbackEffectType_Condition_Inertia:
        impl->type = GUID_Inertia;
        goto WineForceFeedbackEffectType_Condition;
    case WineForceFeedbackEffectType_Condition_Friction:
        impl->type = GUID_Friction;
        goto WineForceFeedbackEffectType_Condition;
    WineForceFeedbackEffectType_Condition:
        impl->params.lpvTypeSpecificParams = &impl->condition;
        impl->params.cbTypeSpecificParams = sizeof(impl->condition);
        break;
    }

    impl->envelope.dwSize = sizeof(DIENVELOPE);
    impl->params.dwSize = sizeof(DIEFFECT);
    impl->params.rgdwAxes = impl->axes;
    impl->params.rglDirection = impl->directions;
    impl->params.dwTriggerButton = -1;
    impl->params.dwGain = 10000;
    impl->params.dwFlags = DIEFF_CARTESIAN|DIEFF_OBJECTOFFSETS;
    impl->params.cAxes = -1;
    impl->axes[0] = DIJOFS_X;
    impl->axes[1] = DIJOFS_Y;
    impl->axes[2] = DIJOFS_Z;

    InitializeCriticalSectionEx( &impl->cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO );
    impl->cs.DebugInfo->Spare[0] = (DWORD_PTR)( __FILE__ ": effect.cs" );

    *out = &impl->IWineForceFeedbackEffectImpl_iface;
    TRACE( "created ForceFeedbackEffect %p\n", *out );
    return S_OK;
}

struct motor
{
    IForceFeedbackMotor IForceFeedbackMotor_iface;
    LONG ref;

    IDirectInputDevice8W *device;
#ifdef __REACTOS__
    IDirectInputEffectDriver *driver;
    CRITICAL_SECTION cs;
    BOOL enabled;
    BOOL paused;
    DWORD gain;
#endif
};

static inline struct motor *impl_from_IForceFeedbackMotor( IForceFeedbackMotor *iface )
{
    return CONTAINING_RECORD( iface, struct motor, IForceFeedbackMotor_iface );
}

static HRESULT WINAPI motor_QueryInterface( IForceFeedbackMotor *iface, REFIID iid, void **out )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( iface );

    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IAgileObject ) ||
        IsEqualGUID( iid, &IID_IForceFeedbackMotor ))
    {
        IInspectable_AddRef( (*out = &impl->IForceFeedbackMotor_iface) );
        return S_OK;
    }

    FIXME( "%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid( iid ) );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI motor_AddRef( IForceFeedbackMotor *iface )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( iface );
    ULONG ref = InterlockedIncrement( &impl->ref );
    TRACE( "iface %p increasing refcount to %lu.\n", iface, ref );
    return ref;
}

static ULONG WINAPI motor_Release( IForceFeedbackMotor *iface )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    TRACE( "iface %p decreasing refcount to %lu.\n", iface, ref );

    if (!ref)
    {
        IDirectInputDevice8_Release( impl->device );
#ifdef __REACTOS__
        IDirectInputEffectDriver_Release( impl->driver );
        DeleteCriticalSection( &impl->cs );
#endif
        free( impl );
    }

    return ref;
}

static HRESULT WINAPI motor_GetIids( IForceFeedbackMotor *iface, ULONG *iid_count, IID **iids )
{
    FIXME( "iface %p, iid_count %p, iids %p stub!\n", iface, iid_count, iids );
    return E_NOTIMPL;
}

static HRESULT WINAPI motor_GetRuntimeClassName( IForceFeedbackMotor *iface, HSTRING *class_name )
{
    return WindowsCreateString( RuntimeClass_Windows_Gaming_Input_ForceFeedback_ForceFeedbackMotor,
                                ARRAY_SIZE(RuntimeClass_Windows_Gaming_Input_ForceFeedback_ForceFeedbackMotor),
                                class_name );
}

static HRESULT WINAPI motor_GetTrustLevel( IForceFeedbackMotor *iface, TrustLevel *trust_level )
{
    FIXME( "iface %p, trust_level %p stub!\n", iface, trust_level );
    return E_NOTIMPL;
}

static HRESULT WINAPI motor_get_AreEffectsPaused( IForceFeedbackMotor *iface, BOOLEAN *value )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( iface );
#ifdef __REACTOS__
    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    EnterCriticalSection( &impl->cs );
    *value = impl->paused;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
#else
    DWORD state;
    HRESULT hr;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (FAILED(hr = IDirectInputDevice8_GetForceFeedbackState( impl->device, &state ))) *value = FALSE;
    else *value = (state & DIGFFS_PAUSED);

    return hr;
#endif
}

static HRESULT WINAPI motor_get_MasterGain( IForceFeedbackMotor *iface, double *value )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( iface );
#ifdef __REACTOS__
    TRACE( "iface %p, value %p.\n", iface, value );

    EnterCriticalSection( &impl->cs );
    *value = impl->gain / 10000.;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
#else
    DIPROPDWORD gain =
    {
        .diph =
        {
            .dwSize = sizeof(DIPROPDWORD),
            .dwHeaderSize = sizeof(DIPROPHEADER),
            .dwHow = DIPH_DEVICE,
        },
    };
    HRESULT hr;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (FAILED(hr = IDirectInputDevice8_GetProperty( impl->device, DIPROP_FFGAIN, &gain.diph ))) *value = 1.;
    else *value = gain.dwData / 10000.;

    return hr;
#endif
}

static HRESULT WINAPI motor_put_MasterGain( IForceFeedbackMotor *iface, double value )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( iface );
    DIPROPDWORD gain =
    {
        .diph =
        {
            .dwSize = sizeof(DIPROPDWORD),
            .dwHeaderSize = sizeof(DIPROPHEADER),
            .dwHow = DIPH_DEVICE,
        },
    };

    TRACE( "iface %p, value %f.\n", iface, value );

    gain.dwData = 10000 * value;
#ifdef __REACTOS__
    {
        HRESULT hr;

        EnterCriticalSection( &impl->cs );
        impl->gain = gain.dwData;
        hr = IDirectInputEffectDriver_SetGain( impl->driver, 0, impl->gain );
        LeaveCriticalSection( &impl->cs );
        return hr;
    }
#else
    return IDirectInputDevice8_SetProperty( impl->device, DIPROP_FFGAIN, &gain.diph );
#endif
}

static HRESULT WINAPI motor_get_IsEnabled( IForceFeedbackMotor *iface, BOOLEAN *value )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( iface );
#ifdef __REACTOS__
    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    EnterCriticalSection( &impl->cs );
    *value = impl->enabled;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
#else
    DWORD state;
    HRESULT hr;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (FAILED(hr = IDirectInputDevice8_GetForceFeedbackState( impl->device, &state ))) *value = FALSE;
    else *value = !(state & DIGFFS_ACTUATORSOFF);

    return hr;
#endif
}

static BOOL CALLBACK check_ffb_axes( const DIDEVICEOBJECTINSTANCEW *obj, void *args )
{
    ForceFeedbackEffectAxes *value = args;

    if (obj->dwType & DIDFT_FFACTUATOR)
    {
        if (IsEqualIID( &obj->guidType, &GUID_XAxis )) *value |= ForceFeedbackEffectAxes_X;
        else if (IsEqualIID( &obj->guidType, &GUID_YAxis )) *value |= ForceFeedbackEffectAxes_Y;
        else if (IsEqualIID( &obj->guidType, &GUID_ZAxis )) *value |= ForceFeedbackEffectAxes_Z;
    }

    return DIENUM_CONTINUE;
}

static HRESULT WINAPI motor_get_SupportedAxes( IForceFeedbackMotor *iface, enum ForceFeedbackEffectAxes *value )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( iface );
    HRESULT hr;

    TRACE( "iface %p, value %p.\n", iface, value );

    *value = ForceFeedbackEffectAxes_None;
    if (FAILED(hr = IDirectInputDevice8_EnumObjects( impl->device, check_ffb_axes, value, DIDFT_AXIS )))
        *value = ForceFeedbackEffectAxes_None;

    return hr;
}

#ifdef __REACTOS__
struct find_axis_params
{
    const GUID *guid;
    DWORD type;
};

static BOOL CALLBACK find_axis_object( const DIDEVICEOBJECTINSTANCEW *obj, void *args )
{
    struct find_axis_params *params = args;

    if (!IsEqualGUID( &obj->guidType, params->guid )) return DIENUM_CONTINUE;
    params->type = obj->dwType;
    return DIENUM_STOP;
}

static DWORD motor_axis_object( struct motor *impl, DWORD offset )
{
    struct find_axis_params params = {0};

    switch (offset)
    {
    case DIJOFS_X: params.guid = &GUID_XAxis; break;
    case DIJOFS_Y: params.guid = &GUID_YAxis; break;
    case DIJOFS_Z: params.guid = &GUID_ZAxis; break;
    default: return 0;
    }

    if (FAILED(IDirectInputDevice8_EnumObjects( impl->device, find_axis_object, &params, DIDFT_AXIS ))) return 0;
    return params.type;
}

static HRESULT motor_load_effect( struct motor *impl, struct effect *effect )
{
    DIEFFECT params = effect->params;
    DWORD i, handle = 0;
    HRESULT hr;

    for (i = 0; i < effect->params.cAxes && i < ARRAY_SIZE(effect->object_axes); ++i)
        effect->object_axes[i] = motor_axis_object( impl, effect->axes[i] );

    params.dwFlags = (params.dwFlags & ~DIEFF_OBJECTOFFSETS) | DIEFF_OBJECTIDS;
    params.rgdwAxes = effect->object_axes;
    hr = IDirectInputEffectDriver_DownloadEffect( impl->driver, 0, MAKELONG( effect_guid_to_usage( &effect->type ), HID_USAGE_PAGE_PID ),
                                                  &handle, &params, DIEP_ALLPARAMS );
    if (FAILED(hr)) return hr;

    if (effect->handle) IDirectInputEffectDriver_DestroyEffect( effect->driver, 0, effect->handle );
    if (effect->driver) IDirectInputEffectDriver_Release( effect->driver );
    effect->driver = impl->driver;
    IDirectInputEffectDriver_AddRef( effect->driver );
    effect->handle = handle;
    effect_save_loaded( effect );
    return hr;
}

#endif
static HRESULT motor_load_effect_async( IUnknown *invoker, IUnknown *param, PROPVARIANT *result, BOOL called_async )
{
    struct effect *effect = impl_from_IForceFeedbackEffect( (IForceFeedbackEffect *)param );
    IForceFeedbackMotor *motor = (IForceFeedbackMotor *)invoker;
    struct motor *impl = impl_from_IForceFeedbackMotor( motor );
    ForceFeedbackEffectAxes supported_axes = 0;
#ifndef __REACTOS__
    IDirectInputEffect *dinput_effect;
#endif
    HRESULT hr;

    if (!called_async) return STATUS_PENDING;

    EnterCriticalSection( &effect->cs );

    if (FAILED(hr = IForceFeedbackMotor_get_SupportedAxes( motor, &supported_axes )))
    {
        WARN( "get_SupportedAxes for motor %p returned %#lx\n", motor, hr );
        effect->params.cAxes = 0;
    }
    else if (effect->params.cAxes == -1)
    {
        DWORD count = 0;

        /* initialize axis mapping and re-map directions that were set with the initial mapping */
        if (supported_axes & ForceFeedbackEffectAxes_X)
        {
            effect->directions[count] = effect->directions[0];
            effect->axes[count++] = DIJOFS_X;
        }
        if (supported_axes & ForceFeedbackEffectAxes_Y)
        {
            effect->directions[count] = effect->directions[1];
            effect->axes[count++] = DIJOFS_Y;
        }
        if (supported_axes & ForceFeedbackEffectAxes_Z)
        {
            effect->directions[count] = effect->directions[2];
            effect->axes[count++] = DIJOFS_Z;
        }

        effect->params.cAxes = count;
    }

#ifdef __REACTOS__
    hr = motor_load_effect( impl, effect );
#else
    if (SUCCEEDED(hr = IDirectInputDevice8_CreateEffect( impl->device, &effect->type, &effect->params,
                                                         &dinput_effect, NULL )))
    {
        if (effect->effect) IDirectInputEffect_Release( effect->effect );
        effect->effect = dinput_effect;
    }
#endif

    LeaveCriticalSection( &effect->cs );

    result->vt = VT_UI4;
    if (SUCCEEDED(hr)) result->ulVal = ForceFeedbackLoadEffectResult_Succeeded;
    else if (hr == DIERR_DEVICEFULL) result->ulVal = ForceFeedbackLoadEffectResult_EffectStorageFull;
    else result->ulVal = ForceFeedbackLoadEffectResult_EffectNotSupported;
#ifdef __REACTOS__
    if (FAILED(hr)) hr = 0x86854008;
#endif

    return hr;
}

static HRESULT WINAPI motor_LoadEffectAsync( IForceFeedbackMotor *iface, IForceFeedbackEffect *effect,
                                             IAsyncOperation_ForceFeedbackLoadEffectResult **async_op )
{
    TRACE( "iface %p, effect %p, async_op %p.\n", iface, effect, async_op );
    return async_operation_effect_result_create( (IUnknown *)iface, (IUnknown *)effect, motor_load_effect_async, async_op );
}

static HRESULT WINAPI motor_PauseAllEffects( IForceFeedbackMotor *iface )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( iface );

    TRACE( "iface %p.\n", iface );

#ifdef __REACTOS__
    {
        HRESULT hr = S_OK;

        EnterCriticalSection( &impl->cs );
        if (!impl->paused)
        {
            if (FAILED(IDirectInputEffectDriver_SendForceFeedbackCommand( impl->driver, 0, DISFFC_PAUSE ))) hr = 0x86854005;
            else impl->paused = TRUE;
        }
        LeaveCriticalSection( &impl->cs );
        return hr;
    }
#else
    return IDirectInputDevice8_SendForceFeedbackCommand( impl->device, DISFFC_PAUSE );
#endif
}

static HRESULT WINAPI motor_ResumeAllEffects( IForceFeedbackMotor *iface )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( iface );

    TRACE( "iface %p.\n", iface );

#ifdef __REACTOS__
    {
        HRESULT hr = S_OK;

        EnterCriticalSection( &impl->cs );
        if (impl->paused)
        {
            if (FAILED(IDirectInputEffectDriver_SendForceFeedbackCommand( impl->driver, 0, DISFFC_CONTINUE ))) hr = 0x86854006;
            else impl->paused = FALSE;
        }
        LeaveCriticalSection( &impl->cs );
        return hr;
    }
#else
    return IDirectInputDevice8_SendForceFeedbackCommand( impl->device, DISFFC_CONTINUE );
#endif
}

static HRESULT WINAPI motor_StopAllEffects( IForceFeedbackMotor *iface )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( iface );

    TRACE( "iface %p.\n", iface );

#ifdef __REACTOS__
    return IDirectInputEffectDriver_SendForceFeedbackCommand( impl->driver, 0, DISFFC_STOPALL );
#else
    return IDirectInputDevice8_SendForceFeedbackCommand( impl->device, DISFFC_STOPALL );
#endif
}

static HRESULT motor_try_disable_async( IUnknown *invoker, IUnknown *param, PROPVARIANT *result, BOOL called_async )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( (IForceFeedbackMotor *)invoker );
    HRESULT hr;

    if (!called_async) return STATUS_PENDING;

#ifdef __REACTOS__
    result->vt = VT_BOOL;
    result->boolVal = FALSE;
    EnterCriticalSection( &impl->cs );
    if (!impl->enabled) hr = S_OK;
    else if (FAILED(IDirectInputEffectDriver_SendForceFeedbackCommand( impl->driver, 0, DISFFC_SETACTUATORSOFF ))) hr = 0x8685400f;
    else
    {
        impl->enabled = FALSE;
        hr = S_OK;
    }
    LeaveCriticalSection( &impl->cs );
    if (SUCCEEDED(hr)) result->boolVal = TRUE;
#else
    hr = IDirectInputDevice8_SendForceFeedbackCommand( impl->device, DISFFC_SETACTUATORSOFF );
    result->vt = VT_BOOL;
    result->boolVal = SUCCEEDED(hr);
#endif

    return hr;
}

static HRESULT WINAPI motor_TryDisableAsync( IForceFeedbackMotor *iface, IAsyncOperation_boolean **async_op )
{
    TRACE( "iface %p, async_op %p.\n", iface, async_op );
    return async_operation_boolean_create( (IUnknown *)iface, NULL, motor_try_disable_async, async_op );
}

static HRESULT motor_try_enable_async( IUnknown *invoker, IUnknown *param, PROPVARIANT *result, BOOL called_async )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( (IForceFeedbackMotor *)invoker );
    HRESULT hr;

    if (!called_async) return STATUS_PENDING;

#ifdef __REACTOS__
    result->vt = VT_BOOL;
    result->boolVal = FALSE;
    EnterCriticalSection( &impl->cs );
    if (impl->enabled) hr = S_OK;
    else if (FAILED(IDirectInputEffectDriver_SendForceFeedbackCommand( impl->driver, 0, DISFFC_SETACTUATORSON ))) hr = 0x8685400d;
    else
    {
        impl->enabled = TRUE;
        hr = S_OK;
    }
    LeaveCriticalSection( &impl->cs );
    if (SUCCEEDED(hr)) result->boolVal = TRUE;
#else
    hr = IDirectInputDevice8_SendForceFeedbackCommand( impl->device, DISFFC_SETACTUATORSON );
    result->vt = VT_BOOL;
    result->boolVal = SUCCEEDED(hr);
#endif

    return hr;
}

static HRESULT WINAPI motor_TryEnableAsync( IForceFeedbackMotor *iface, IAsyncOperation_boolean **async_op )
{
    TRACE( "iface %p, async_op %p.\n", iface, async_op );
    return async_operation_boolean_create( (IUnknown *)iface, NULL, motor_try_enable_async, async_op );
}

static HRESULT motor_try_reset_async( IUnknown *invoker, IUnknown *param, PROPVARIANT *result, BOOL called_async )
{
    struct motor *impl = impl_from_IForceFeedbackMotor( (IForceFeedbackMotor *)invoker );
    HRESULT hr;

    if (!called_async) return STATUS_PENDING;

#ifdef __REACTOS__
    EnterCriticalSection( &impl->cs );
    if (FAILED(hr = IDirectInputEffectDriver_SendForceFeedbackCommand( impl->driver, 0, DISFFC_RESET ))) hr = 0x8685400e;
    else IDirectInputEffectDriver_SetGain( impl->driver, 0, impl->gain );
    LeaveCriticalSection( &impl->cs );
#else
    hr = IDirectInputDevice8_SendForceFeedbackCommand( impl->device, DISFFC_RESET );
#endif
    result->vt = VT_BOOL;
    result->boolVal = SUCCEEDED(hr);

    return hr;
}

static HRESULT WINAPI motor_TryResetAsync( IForceFeedbackMotor *iface, IAsyncOperation_boolean **async_op )
{
    TRACE( "iface %p, async_op %p.\n", iface, async_op );
    return async_operation_boolean_create( (IUnknown *)iface, NULL, motor_try_reset_async, async_op );
}

static HRESULT motor_unload_effect_async( IUnknown *iface, IUnknown *param, PROPVARIANT *result, BOOL called_async )
{
    struct effect *effect = impl_from_IForceFeedbackEffect( (IForceFeedbackEffect *)param );
#ifndef __REACTOS__
    IDirectInputEffect *dinput_effect;
#endif
    HRESULT hr;

    if (!called_async) return STATUS_PENDING;

#ifdef __REACTOS__
    EnterCriticalSection( &effect->cs );
    if (!effect->handle) hr = S_OK;
    else hr = IDirectInputEffectDriver_DestroyEffect( effect->driver, 0, effect->handle );
    effect->handle = 0;
    LeaveCriticalSection( &effect->cs );
#else
    EnterCriticalSection( &effect->cs );
    dinput_effect = effect->effect;
    effect->effect = NULL;
    LeaveCriticalSection( &effect->cs );

    if (!dinput_effect) hr = S_OK;
    else
    {
        hr = IDirectInputEffect_Unload( dinput_effect );
        IDirectInputEffect_Release( dinput_effect );
    }
#endif

    result->vt = VT_BOOL;
    result->boolVal = SUCCEEDED(hr);
    return hr;
}

static HRESULT WINAPI motor_TryUnloadEffectAsync( IForceFeedbackMotor *iface, IForceFeedbackEffect *effect,
                                                  IAsyncOperation_boolean **async_op )
{
    struct effect *impl = impl_from_IForceFeedbackEffect( (IForceFeedbackEffect *)effect );
    HRESULT hr = S_OK;

    TRACE( "iface %p, effect %p, async_op %p.\n", iface, effect, async_op );

    EnterCriticalSection( &impl->cs );
#ifdef __REACTOS__
    if (!impl->handle) hr = 0x86854003;
#else
    if (!impl->effect) hr = E_FAIL;
#endif
    LeaveCriticalSection( &impl->cs );
    if (FAILED(hr)) return hr;

    return async_operation_boolean_create( (IUnknown *)iface, (IUnknown *)effect, motor_unload_effect_async, async_op );
}

static const struct IForceFeedbackMotorVtbl motor_vtbl =
{
    motor_QueryInterface,
    motor_AddRef,
    motor_Release,
    /* IInspectable methods */
    motor_GetIids,
    motor_GetRuntimeClassName,
    motor_GetTrustLevel,
    /* IForceFeedbackMotor methods */
    motor_get_AreEffectsPaused,
    motor_get_MasterGain,
    motor_put_MasterGain,
    motor_get_IsEnabled,
    motor_get_SupportedAxes,
    motor_LoadEffectAsync,
    motor_PauseAllEffects,
    motor_ResumeAllEffects,
    motor_StopAllEffects,
    motor_TryDisableAsync,
    motor_TryEnableAsync,
    motor_TryResetAsync,
    motor_TryUnloadEffectAsync,
};

#ifdef __REACTOS__
struct find_instance_params
{
    IDirectInput8W *dinput;
    const WCHAR *path;
    GUID instance;
    BOOL found;
};

static BOOL CALLBACK find_instance_by_path( const DIDEVICEINSTANCEW *instance, void *args )
{
    DIPROPGUIDANDPATH guid_path =
    {
        .diph =
        {
            .dwSize = sizeof(DIPROPGUIDANDPATH),
            .dwHeaderSize = sizeof(DIPROPHEADER),
            .dwHow = DIPH_DEVICE,
        },
    };
    struct find_instance_params *params = args;
    IDirectInputDevice8W *device;

    if (FAILED(IDirectInput8_CreateDevice( params->dinput, &instance->guidInstance, &device, NULL )))
        return DIENUM_CONTINUE;
    if (SUCCEEDED(IDirectInputDevice8_GetProperty( device, DIPROP_GUIDANDPATH, &guid_path.diph )) &&
        !wcsicmp( guid_path.wszPath, params->path ))
    {
        params->instance = instance->guidInstance;
        params->found = TRUE;
    }
    IDirectInputDevice8_Release( device );

    return params->found ? DIENUM_STOP : DIENUM_CONTINUE;
}

static HRESULT motor_find_instance( const WCHAR *path, GUID *instance )
{
    struct find_instance_params params = {.path = path};
    HRESULT hr;

    if (FAILED(hr = DirectInput8Create( windows_gaming_input, DIRECTINPUT_VERSION, &IID_IDirectInput8W,
                                        (void **)&params.dinput, NULL )))
        return hr;
    hr = IDirectInput8_EnumDevices( params.dinput, DI8DEVCLASS_GAMECTRL, find_instance_by_path, &params,
                                    DIEDFL_FORCEFEEDBACK );
    IDirectInput8_Release( params.dinput );
    if (FAILED(hr)) return hr;
    if (!params.found) return DIERR_DEVICENOTREG;

    *instance = params.instance;
    return S_OK;
}

static HRESULT motor_create_driver( IDirectInputDevice8W *device, IDirectInputEffectDriver **out )
{
    DIPROPGUIDANDPATH guid_path =
    {
        .diph =
        {
            .dwSize = sizeof(DIPROPGUIDANDPATH),
            .dwHeaderSize = sizeof(DIPROPHEADER),
            .dwHow = DIPH_DEVICE,
        },
    };
    DIHIDFFINITINFO init_info = {.dwSize = sizeof(DIHIDFFINITINFO)};
    IDirectInputEffectDriver *driver;
    HRESULT hr;

    if (FAILED(hr = IDirectInputDevice8_GetProperty( device, DIPROP_GUIDANDPATH, &guid_path.diph ))) return hr;
    if (FAILED(hr = motor_find_instance( guid_path.wszPath, &init_info.GuidInstance ))) return hr;
    if (FAILED(hr = CoCreateInstance( &IID_IDirectInputPIDDriver, NULL, CLSCTX_INPROC_SERVER,
                                      &IID_IDirectInputEffectDriver, (void **)&driver )))
        return hr;

    init_info.pwszDeviceInterface = guid_path.wszPath;
    hr = IDirectInputEffectDriver_DeviceID( driver, 0x800, 0, TRUE, 0, &init_info );
    if (SUCCEEDED(hr)) hr = IDirectInputEffectDriver_SendForceFeedbackCommand( driver, 0, DISFFC_STOPALL );
    if (SUCCEEDED(hr)) hr = IDirectInputEffectDriver_SendForceFeedbackCommand( driver, 0, DISFFC_SETACTUATORSOFF );
    if (SUCCEEDED(hr)) hr = IDirectInputEffectDriver_SendForceFeedbackCommand( driver, 0, DISFFC_RESET );
    if (SUCCEEDED(hr)) hr = IDirectInputEffectDriver_SetGain( driver, 0, 10000 );

    if (FAILED(hr)) IDirectInputEffectDriver_Release( driver );
    else *out = driver;
    return hr;
}

HRESULT force_feedback_motor_create( IDirectInputDevice8W *device, IForceFeedbackMotor **out )
{
    IDirectInputEffectDriver *driver;
    struct motor *impl;
    HRESULT hr;

    TRACE( "device %p, out %p\n", device, out );

    if (FAILED(hr = motor_create_driver( device, &driver )))
    {
        WARN( "Failed to create the force feedback driver, hr %#lx\n", hr );
        return hr;
    }

    if (!(impl = calloc( 1, sizeof(*impl) )))
    {
        IDirectInputEffectDriver_Release( driver );
        return E_OUTOFMEMORY;
    }
    impl->IForceFeedbackMotor_iface.lpVtbl = &motor_vtbl;
    impl->ref = 1;
    impl->driver = driver;
    InitializeCriticalSection( &impl->cs );
    impl->enabled = TRUE;
    impl->paused = FALSE;
    impl->gain = 10000;

    IDirectInputDevice_AddRef( device );
    impl->device = device;

    *out = &impl->IForceFeedbackMotor_iface;
    TRACE( "created ForceFeedbackMotor %p\n", *out );
    return S_OK;
}
#else
HRESULT force_feedback_motor_create( IDirectInputDevice8W *device, IForceFeedbackMotor **out )
{
    struct motor *impl;
    HRESULT hr;

    TRACE( "device %p, out %p\n", device, out );

    if (FAILED(hr = IDirectInputDevice8_Unacquire( device ))) goto failed;
    if (FAILED(hr = IDirectInputDevice8_SetCooperativeLevel( device, GetDesktopWindow(), DISCL_BACKGROUND | DISCL_EXCLUSIVE ))) goto failed;
    if (FAILED(hr = IDirectInputDevice8_Acquire( device ))) goto failed;

    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IForceFeedbackMotor_iface.lpVtbl = &motor_vtbl;
    impl->ref = 1;

    IDirectInputDevice_AddRef( device );
    impl->device = device;

    *out = &impl->IForceFeedbackMotor_iface;
    TRACE( "created ForceFeedbackMotor %p\n", *out );
    return S_OK;

failed:
    IDirectInputDevice8_SetCooperativeLevel( device, 0, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE );
    IDirectInputDevice8_Acquire( device );
    WARN( "Failed to acquire device exclusively, hr %#lx\n", hr );
    return hr;
}
#endif
