/*
 * PROJECT:     LiberNT Windows.Globalization
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Increment and significant digits number rounders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "globalization.h"
#include <math.h>
#include <float.h>

WINE_DEFAULT_DEBUG_CHANNEL(locale);

struct number_rounder
{
    INumberRounder INumberRounder_iface;
    IIncrementNumberRounder IIncrementNumberRounder_iface;
    ISignificantDigitsNumberRounder ISignificantDigitsNumberRounder_iface;
    LONG ref;
    BOOL by_increment;
    RoundingAlgorithm algorithm;
    double increment;
    UINT32 digits;
};

static BOOL algorithm_is_valid(RoundingAlgorithm algorithm)
{
    return algorithm >= RoundingAlgorithm_RoundDown && algorithm <= RoundingAlgorithm_RoundHalfToOdd;
}

/* Decides between the two neighbours of a value: TRUE takes the one further from zero. */
static BOOL round_magnitude_up(RoundingAlgorithm algorithm, BOOL negative, BOOL odd, int half)
{
    switch (algorithm)
    {
    case RoundingAlgorithm_RoundDown: return negative;
    case RoundingAlgorithm_RoundUp: return !negative;
    case RoundingAlgorithm_RoundTowardsZero: return FALSE;
    case RoundingAlgorithm_RoundAwayFromZero: return TRUE;
    default: break;
    }
    if (half) return half > 0;
    switch (algorithm)
    {
    case RoundingAlgorithm_RoundHalfDown: return negative;
    case RoundingAlgorithm_RoundHalfUp: return !negative;
    case RoundingAlgorithm_RoundHalfTowardsZero: return FALSE;
    case RoundingAlgorithm_RoundHalfAwayFromZero: return TRUE;
    case RoundingAlgorithm_RoundHalfToEven: return odd;
    case RoundingAlgorithm_RoundHalfToOdd: return !odd;
    default: break;
    }
    assert(0);
    return FALSE;
}

static double round_to_integer(RoundingAlgorithm algorithm, double value)
{
    double magnitude = fabs(value), whole = floor(magnitude), rest = magnitude - whole;
    BOOL negative = value < 0;

    if (rest == 0.0) return value;
    if (round_magnitude_up(algorithm, negative, fmod(whole, 2.0) != 0.0, rest > 0.5 ? 1 : rest < 0.5 ? -1 : 0)) whole += 1;
    return negative ? -whole : whole;
}

static double round_double(const struct number_rounder *impl, double value)
{
    INT32 exponent, places;
    double scale;

    if (impl->by_increment)
    {
        if (_isnan(value) || !_finite(value)) return value;
        return round_to_integer(impl->algorithm, value / impl->increment) * impl->increment;
    }

    if (_isnan(value) || !_finite(value)) return NAN;
    if (value == 0.0) return value;
    exponent = (INT32)floor(log10(fabs(value))) + 1;
    if (impl->digits > DBL_MAX_10_EXP) return value;
    places = (INT32)impl->digits - exponent;
    scale = pow(10.0, (double)abs(places));
    if (places < 0) return round_to_integer(impl->algorithm, value / scale) * scale;
    if (!_finite(scale) || !_finite(value * scale)) return value;
    return round_to_integer(impl->algorithm, value * scale) / scale;
}

static HRESULT round_magnitude(const struct number_rounder *impl, UINT64 *value, BOOL negative, UINT64 limit)
{
    UINT64 increment = 1, rest, quotient, left;
    UINT32 digits;

    if (impl->by_increment)
    {
        if (impl->increment < 1.0) return S_OK;
        increment = impl->increment < 18446744073709551616.0 ? (UINT64)impl->increment : 0;
    }
    else
    {
        for (digits = 1, left = *value; left >= 10; left /= 10) digits++;
        for (; digits > impl->digits; digits--) increment *= 10;
    }

    if (!increment)
    {
        if (*value && round_magnitude_up(impl->algorithm, negative, FALSE, -1)) return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
        *value = 0;
        return S_OK;
    }

    quotient = *value / increment;
    rest = *value % increment;
    *value -= rest;
    if (!rest) return S_OK;
    left = increment - rest;
    if (round_magnitude_up(impl->algorithm, negative, (BOOL)(quotient & 1), rest > left ? 1 : rest < left ? -1 : 0))
    {
        if (increment > limit - min(*value, limit))
        {
            *value = 0;
            return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
        }
        *value += increment;
    }
    return S_OK;
}

static HRESULT round_signed(const struct number_rounder *impl, INT64 value, INT64 highest, INT64 *result)
{
    BOOL negative = value < 0;
    UINT64 magnitude = negative ? 0 - (UINT64)value : (UINT64)value;
    HRESULT hr;

    hr = round_magnitude(impl, &magnitude, negative, (UINT64)highest + (negative ? 1 : 0));
    *result = FAILED(hr) ? 0 : (INT64)(negative ? 0 - magnitude : magnitude);
    return hr;
}

static inline struct number_rounder *impl_from_INumberRounder(INumberRounder *iface)
{
    return CONTAINING_RECORD(iface, struct number_rounder, INumberRounder_iface);
}

static HRESULT WINAPI rounder_QueryInterface(INumberRounder *iface, REFIID iid, void **out)
{
    struct number_rounder *impl = impl_from_INumberRounder(iface);

    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IInspectable) ||
        IsEqualGUID(iid, &IID_IAgileObject) || IsEqualGUID(iid, &IID_INumberRounder))
        *out = &impl->INumberRounder_iface;
    else if (impl->by_increment && IsEqualGUID(iid, &IID_IIncrementNumberRounder))
        *out = &impl->IIncrementNumberRounder_iface;
    else if (!impl->by_increment && IsEqualGUID(iid, &IID_ISignificantDigitsNumberRounder))
        *out = &impl->ISignificantDigitsNumberRounder_iface;
    else
    {
        FIXME("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        *out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&impl->ref);
    return S_OK;
}

static ULONG WINAPI rounder_AddRef(INumberRounder *iface)
{
    LONG ref = InterlockedIncrement(&impl_from_INumberRounder(iface)->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI rounder_Release(INumberRounder *iface)
{
    struct number_rounder *impl = impl_from_INumberRounder(iface);
    LONG ref = InterlockedDecrement(&impl->ref);

    assert(ref >= 0);
    if (!ref) free(impl);
    return ref;
}

DEFINE_INSPECTABLE_INFO(rounder, INumberRounder, impl_from_INumberRounder(iface)->by_increment ?
                        RuntimeClass_Windows_Globalization_NumberFormatting_IncrementNumberRounder :
                        RuntimeClass_Windows_Globalization_NumberFormatting_SignificantDigitsNumberRounder)

static HRESULT WINAPI rounder_RoundInt32(INumberRounder *iface, INT32 value, INT32 *result)
{
    INT64 rounded;
    HRESULT hr = round_signed(impl_from_INumberRounder(iface), value, MAXINT32, &rounded);

    assert(rounded >= MININT32 && rounded <= MAXINT32);
    *result = (INT32)rounded;
    return hr;
}

static HRESULT WINAPI rounder_RoundUInt32(INumberRounder *iface, UINT32 value, UINT32 *result)
{
    UINT64 rounded = value;
    HRESULT hr = round_magnitude(impl_from_INumberRounder(iface), &rounded, FALSE, MAXUINT32);

    *result = FAILED(hr) ? 0 : (UINT32)rounded;
    return hr;
}

static HRESULT WINAPI rounder_RoundInt64(INumberRounder *iface, INT64 value, INT64 *result)
{
    return round_signed(impl_from_INumberRounder(iface), value, MAXINT64, result);
}

static HRESULT WINAPI rounder_RoundUInt64(INumberRounder *iface, UINT64 value, UINT64 *result)
{
    HRESULT hr = round_magnitude(impl_from_INumberRounder(iface), &value, FALSE, ~(UINT64)0);

    *result = FAILED(hr) ? 0 : value;
    return hr;
}

static HRESULT WINAPI rounder_RoundSingle(INumberRounder *iface, FLOAT value, FLOAT *result)
{
    *result = (FLOAT)round_double(impl_from_INumberRounder(iface), value);
    return S_OK;
}

static HRESULT WINAPI rounder_RoundDouble(INumberRounder *iface, DOUBLE value, DOUBLE *result)
{
    *result = round_double(impl_from_INumberRounder(iface), value);
    return S_OK;
}

static const struct INumberRounderVtbl rounder_vtbl =
{
    rounder_QueryInterface, rounder_AddRef, rounder_Release,
    rounder_GetIids, rounder_GetRuntimeClassName, rounder_GetTrustLevel,
    rounder_RoundInt32, rounder_RoundUInt32, rounder_RoundInt64, rounder_RoundUInt64,
    rounder_RoundSingle, rounder_RoundDouble,
};

DEFINE_IINSPECTABLE(increment, IIncrementNumberRounder, struct number_rounder, INumberRounder_iface)

static HRESULT WINAPI increment_get_RoundingAlgorithm(IIncrementNumberRounder *iface, RoundingAlgorithm *value)
{
    *value = impl_from_IIncrementNumberRounder(iface)->algorithm;
    return S_OK;
}

static HRESULT WINAPI increment_put_RoundingAlgorithm(IIncrementNumberRounder *iface, RoundingAlgorithm value)
{
    if (!algorithm_is_valid(value)) return E_INVALIDARG;
    impl_from_IIncrementNumberRounder(iface)->algorithm = value;
    return S_OK;
}

static HRESULT WINAPI increment_get_Increment(IIncrementNumberRounder *iface, DOUBLE *value)
{
    *value = impl_from_IIncrementNumberRounder(iface)->increment;
    return S_OK;
}

static HRESULT WINAPI increment_put_Increment(IIncrementNumberRounder *iface, DOUBLE value)
{
    if (_isnan(value) || !_finite(value) || value <= 0.0) return E_INVALIDARG;
    if (value >= 1.0 ? floor(value) != value : 1.0 / floor(1.0 / value + 0.5) != value) return E_INVALIDARG;
    impl_from_IIncrementNumberRounder(iface)->increment = value;
    return S_OK;
}

static const struct IIncrementNumberRounderVtbl increment_vtbl =
{
    increment_QueryInterface, increment_AddRef, increment_Release,
    increment_GetIids, increment_GetRuntimeClassName, increment_GetTrustLevel,
    increment_get_RoundingAlgorithm, increment_put_RoundingAlgorithm,
    increment_get_Increment, increment_put_Increment,
};

DEFINE_IINSPECTABLE(digits, ISignificantDigitsNumberRounder, struct number_rounder, INumberRounder_iface)

static HRESULT WINAPI digits_get_RoundingAlgorithm(ISignificantDigitsNumberRounder *iface, RoundingAlgorithm *value)
{
    *value = impl_from_ISignificantDigitsNumberRounder(iface)->algorithm;
    return S_OK;
}

static HRESULT WINAPI digits_put_RoundingAlgorithm(ISignificantDigitsNumberRounder *iface, RoundingAlgorithm value)
{
    if (!algorithm_is_valid(value)) return E_INVALIDARG;
    impl_from_ISignificantDigitsNumberRounder(iface)->algorithm = value;
    return S_OK;
}

static HRESULT WINAPI digits_get_SignificantDigits(ISignificantDigitsNumberRounder *iface, UINT32 *value)
{
    *value = impl_from_ISignificantDigitsNumberRounder(iface)->digits;
    return S_OK;
}

static HRESULT WINAPI digits_put_SignificantDigits(ISignificantDigitsNumberRounder *iface, UINT32 value)
{
    if (!value) return E_INVALIDARG;
    impl_from_ISignificantDigitsNumberRounder(iface)->digits = value;
    return S_OK;
}

static const struct ISignificantDigitsNumberRounderVtbl digits_vtbl =
{
    digits_QueryInterface, digits_AddRef, digits_Release,
    digits_GetIids, digits_GetRuntimeClassName, digits_GetTrustLevel,
    digits_get_RoundingAlgorithm, digits_put_RoundingAlgorithm,
    digits_get_SignificantDigits, digits_put_SignificantDigits,
};

static HRESULT rounder_create(BOOL by_increment, IInspectable **out)
{
    struct number_rounder *impl;

    *out = NULL;
    if (!(impl = calloc(1, sizeof(*impl)))) return E_OUTOFMEMORY;
    impl->INumberRounder_iface.lpVtbl = &rounder_vtbl;
    impl->IIncrementNumberRounder_iface.lpVtbl = &increment_vtbl;
    impl->ISignificantDigitsNumberRounder_iface.lpVtbl = &digits_vtbl;
    impl->ref = 1;
    impl->by_increment = by_increment;
    impl->algorithm = RoundingAlgorithm_RoundHalfUp;
    impl->increment = 1.0;
    impl->digits = 1;
    *out = (IInspectable *)&impl->INumberRounder_iface;
    return S_OK;
}

static void *rounder_factory_query(REFIID iid)
{
    return NULL;
}

DEFINE_STATIC_FACTORY(increment_factory, RuntimeClass_Windows_Globalization_NumberFormatting_IncrementNumberRounder,
                      rounder_factory_query)

static HRESULT WINAPI increment_factory_ActivateInstance(IActivationFactory *iface, IInspectable **out)
{
    return rounder_create(TRUE, out);
}

static const struct IActivationFactoryVtbl increment_factory_vtbl =
{
    FACTORY_VTBL(increment_factory), increment_factory_ActivateInstance
};

static IActivationFactory increment_factory_iface = { &increment_factory_vtbl };
IActivationFactory *increment_rounder_factory = &increment_factory_iface;

DEFINE_STATIC_FACTORY(digits_factory, RuntimeClass_Windows_Globalization_NumberFormatting_SignificantDigitsNumberRounder,
                      rounder_factory_query)

static HRESULT WINAPI digits_factory_ActivateInstance(IActivationFactory *iface, IInspectable **out)
{
    return rounder_create(FALSE, out);
}

static const struct IActivationFactoryVtbl digits_factory_vtbl =
{
    FACTORY_VTBL(digits_factory), digits_factory_ActivateInstance
};

static IActivationFactory digits_factory_iface = { &digits_factory_vtbl };
IActivationFactory *significant_digits_rounder_factory = &digits_factory_iface;
