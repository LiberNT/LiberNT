/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which endpoint is the default when the user has not chosen one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/*
 * "Default Audio Endpoint Selection Starting in Windows 10" (Microsoft) gives the factors, their order and the exceptions,
 * the DefaultDeviceHeuristics key of Windows 11 their weights.
 */

#pragma once

enum endpoint_bus { BUS_UNKNOWN, BUS_USB, BUS_HDAUDIO, BUS_PCI, BUS_BTHENUM, BUS_BTHHFENUM };

struct endpoint_traits
{
    EndpointFormFactor form_factor;
    GUID category;
    enum endpoint_bus bus;
    BOOL detects_jack;
    BOOL has_location;
    EPcxGenLocation general_location;
    EPcxGeoLocation geometric_location;
};

/* A factor only decides between endpoints that are equal in every factor with a greater weight */
#define WEIGHT_JACK 60000
#define WEIGHT_FORM_FACTOR 4000
#define WEIGHT_NODE_TYPE 400
#define WEIGHT_BUS 100
#define WEIGHT_GENERAL_LOCATION 20
#define WEIGHT_GEOMETRIC_LOCATION 1
/* An exception puts an endpoint before or behind all others, and keeps the order among them */
#define RANK_NORMAL 1000000
#define RANK_PREFERRED 2000000

static inline UINT form_factor_value(EDataFlow flow, BOOL calls, EndpointFormFactor form_factor)
{
    if (flow == eCapture)
    {
        switch (form_factor)
        {
            case Headset:    return 11;
            case Handset:    return calls ? 10 : 0;
            case Microphone: return calls ? 9 : 10;
            case LineLevel:  return calls ? 8 : 9;
            default:         return 0;
        }
    }
    switch (form_factor)
    {
        case Headset:                   return 11;
        case Handset:                   return calls ? 10 : 0;
        case Headphones:                return calls ? 9 : 11;
        case Speakers:                  return calls ? 8 : 10;
        case LineLevel:                 return calls ? 7 : 9;
        case DigitalAudioDisplayDevice: return calls ? 6 : 8;
        case SPDIF:                     return calls ? 5 : 7;
        default:                        return 0;
    }
}

static inline UINT node_type_value(const GUID *category)
{
    static const GUID omni = { STATIC_KSNODETYPE_OMNI_DIRECTIONAL_MICROPHONE };
    static const GUID array = { STATIC_KSNODETYPE_MICROPHONE_ARRAY };
    static const GUID processing = { STATIC_KSNODETYPE_PROCESSING_MICROPHONE_ARRAY };

    return IsEqualGUID(category, &processing) ? 3 : IsEqualGUID(category, &array) ? 2 : IsEqualGUID(category, &omni) ? 1 : 0;
}

static inline UINT bus_value(enum endpoint_bus bus)
{
    return bus == BUS_USB ? 3 : bus == BUS_HDAUDIO || bus == BUS_UNKNOWN ? 2 : bus == BUS_PCI ? 1 : 0;
}

static inline UINT general_location_value(BOOL calls, EPcxGenLocation location)
{
    switch (location)
    {
        case eGenLocPrimaryBox: return calls ? 3 : 4;
        case eGenLocInternal:   return calls ? 2 : 4;
        case eGenLocSeparate:   return calls ? 4 : 0;
        default:                return 0;
    }
}

static inline UINT geometric_location_value(BOOL calls, EPcxGeoLocation location)
{
    switch (location)
    {
        case eGeoLocFront:
        case eGeoLocInsideMobileLid:
            return 17;
        case eGeoLocRear:
        case eGeoLocLeft:
        case eGeoLocRight:
        case eGeoLocTop:
        case eGeoLocBottom:
        case eGeoLocOutsideMobileLid:
            return calls ? 0 : 16;
        case eGeoLocRearPanel:
            return calls ? 0 : 3;
        default:
            return 0;
    }
}

static inline UINT endpoint_rank(EDataFlow flow, ERole role, const struct endpoint_traits *traits)
{
    static const GUID phones[] =
    {
        { STATIC_KSNODETYPE_HANDSET }, { STATIC_KSNODETYPE_SPEAKERPHONE_NO_ECHO_REDUCTION },
        { STATIC_KSNODETYPE_ECHO_SUPPRESSING_SPEAKERPHONE }, { STATIC_KSNODETYPE_ECHO_CANCELING_SPEAKERPHONE },
        { STATIC_KSNODETYPE_PHONE_LINE }, { STATIC_KSNODETYPE_TELEPHONE }, { STATIC_KSNODETYPE_DOWN_LINE_PHONE },
    };
    static const GUID personal[] =
    {
        { STATIC_KSNODETYPE_PERSONAL_MICROPHONE }, { STATIC_KSNODETYPE_COMMUNICATION_SPEAKER }, { STATIC_KSNODETYPE_HEADSET },
    };
    static const GUID headphones = { STATIC_KSNODETYPE_HEADPHONES };
    BOOL wireless = traits->bus == BUS_BTHENUM || traits->bus == BUS_BTHHFENUM;
    BOOL jack = traits->detects_jack || traits->bus == BUS_USB || wireless;
    BOOL calls = role == eCommunications, is_phone = FALSE, is_personal = FALSE;
    UINT rank, i;

    for (i = 0; i < ARRAYSIZE(phones); i++)
        is_phone |= IsEqualGUID(&traits->category, &phones[i]);
    for (i = 0; i < ARRAYSIZE(personal); i++)
        is_personal |= IsEqualGUID(&traits->category, &personal[i]);

    rank = (jack ? WEIGHT_JACK : 0) + WEIGHT_FORM_FACTOR * form_factor_value(flow, calls, traits->form_factor) +
           WEIGHT_NODE_TYPE * node_type_value(&traits->category) + WEIGHT_BUS * bus_value(traits->bus);
    if (traits->has_location)
        rank += WEIGHT_GENERAL_LOCATION * general_location_value(calls, traits->general_location) +
                WEIGHT_GEOMETRIC_LOCATION * geometric_location_value(calls, traits->geometric_location);

    if (calls)
        return rank + (is_phone || is_personal ? RANK_PREFERRED : RANK_NORMAL);
    if (is_phone || (is_personal && traits->bus != BUS_USB))
        return rank;
    /* What only the user hears. The example of the page keeps headphones that cannot tell whether they are there behind speakers that can. */
    if ((is_personal || IsEqualGUID(&traits->category, &headphones)) && jack && !wireless)
        return rank + RANK_PREFERRED;
    return rank + RANK_NORMAL;
}

/* What Windows keeps of the user's choices: the endpoint that was chosen last has the highest level, and one that was not there at
 * the time of any choice has none */
struct endpoint_claim
{
    BOOL has_level;
    ULONG64 level;
    UINT rank;
};

/* A new endpoint comes before those that the user has seen, then the highest level, then the rank */
static inline BOOL claims_before(const struct endpoint_claim *claim, const struct endpoint_claim *other)
{
    if (claim->has_level != other->has_level)
        return !claim->has_level;
    if (claim->has_level && claim->level != other->level)
        return claim->level > other->level;
    return claim->rank > other->rank;
}
