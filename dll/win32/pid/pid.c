/*
 * PROJECT:     LiberNT HID PID force feedback driver
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     IDirectInputEffectDriver for HID Physical Interface Devices
 * COPYRIGHT:   Copyright 2021 Rémi Bernon for CodeWeavers
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <assert.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>

#define COBJMACROS
#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winternl.h"
#include "winreg.h"
#include "objbase.h"
#include "ddk/hidsdi.h"
#include "dinput.h"
#include "dinputd.h"

#include "wine/debug.h"
#include "wine/hid.h"
#include "wine/list.h"

WINE_DEFAULT_DEBUG_CHANNEL(dinput);

static HINSTANCE pid_instance;

struct pid_control_report
{
    BYTE id;
    UINT collection;
    UINT control_coll;
};

struct pid_effect_update
{
    BYTE id;
    UINT collection;
    UINT type_coll;
    UINT axes_coll;
    UINT axis_count;
    UINT direction_coll;
    UINT direction_count;
    struct hid_value_caps *axis_caps[MAX_PID_AXES];
    struct hid_value_caps *direction_caps[MAX_PID_AXES];
    struct hid_value_caps *duration_caps;
    struct hid_value_caps *gain_caps;
    struct hid_value_caps *sample_period_caps;
    struct hid_value_caps *start_delay_caps;
    struct hid_value_caps *trigger_button_caps;
    struct hid_value_caps *trigger_repeat_interval_caps;
};

struct pid_set_periodic
{
    BYTE id;
    UINT collection;
    struct hid_value_caps *magnitude_caps;
    struct hid_value_caps *period_caps;
    struct hid_value_caps *phase_caps;
    struct hid_value_caps *offset_caps;
};

struct pid_set_envelope
{
    BYTE id;
    UINT collection;
    struct hid_value_caps *attack_level_caps;
    struct hid_value_caps *attack_time_caps;
    struct hid_value_caps *fade_level_caps;
    struct hid_value_caps *fade_time_caps;
};

struct pid_set_condition
{
    BYTE id;
    UINT collection;
    struct hid_value_caps *center_point_offset_caps;
    struct hid_value_caps *positive_coefficient_caps;
    struct hid_value_caps *negative_coefficient_caps;
    struct hid_value_caps *positive_saturation_caps;
    struct hid_value_caps *negative_saturation_caps;
    struct hid_value_caps *dead_band_caps;
};

struct pid_set_constant_force
{
    BYTE id;
    UINT collection;
    struct hid_value_caps *magnitude_caps;
};

struct pid_set_ramp_force
{
    BYTE id;
    UINT collection;
    struct hid_value_caps *start_caps;
    struct hid_value_caps *end_caps;
};

struct pid_device_gain
{
    BYTE id;
    UINT collection;
    struct hid_value_caps *device_gain_caps;
};

struct pid_device_pool
{
    BYTE id;
    UINT collection;
    struct hid_value_caps *device_managed_caps;
};

struct pid_parameter_block_size
{
    BYTE id;
    UINT collection;
};

struct pid_block_free
{
    BYTE id;
    UINT collection;
};

struct pid_block_load
{
    BYTE id;
    UINT collection;
    UINT status_coll;
};

struct pid_new_effect
{
    BYTE id;
    UINT collection;
    UINT type_coll;
};

struct pid_effect_state
{
    BYTE id;
    UINT collection;
    struct hid_value_caps *safety_switch_caps;
    struct hid_value_caps *actuator_power_caps;
    struct hid_value_caps *actuator_override_switch_caps;
};

struct pid_effect
{
    struct list entry;
    ULONG index;
    USAGE type;
    DWORD status;

    char *effect_control_buf;
    char *effect_update_buf;
    char *type_specific_buf;
    char *set_envelope_buf;
};

struct pid_object
{
    DWORD type;
    DWORD usages;
};

struct pid_driver
{
    IDirectInputEffectDriver IDirectInputEffectDriver_iface;
    LONG ref;

    CRITICAL_SECTION cs;
    DWORD version;
    DWORD external_id;
    WCHAR path[MAX_PATH];
    GUID instance;

    HANDLE device;
    HANDLE read_device;
    HANDLE read_event;
    OVERLAPPED read_ovl;
    BOOL read_pending;
    PHIDP_PREPARSED_DATA preparsed;
    HIDD_ATTRIBUTES attrs;
    HIDP_CAPS caps;

    char *input_report_buf;
    char *output_report_buf;
    char *feature_report_buf;
    USAGE_AND_PAGE *usages_buf;
    ULONG usages_count;

    DWORD state;
    BYTE effect_inuse[255];
    struct list effect_list;

    struct pid_object *objects;
    DWORD object_count;
    BOOL objects_init;

    struct pid_control_report pid_device_control;
    struct pid_control_report pid_effect_control;
    struct pid_effect_update pid_effect_update;
    struct pid_set_periodic pid_set_periodic;
    struct pid_set_envelope pid_set_envelope;
    struct pid_set_condition pid_set_condition;
    struct pid_set_constant_force pid_set_constant_force;
    struct pid_set_ramp_force pid_set_ramp_force;
    struct pid_device_gain pid_device_gain;
    struct pid_device_pool pid_device_pool;
    struct pid_parameter_block_size pid_parameter_block_size;
    struct pid_block_free pid_block_free;
    struct pid_block_load pid_block_load;
    struct pid_new_effect pid_new_effect;
    struct pid_effect_state pid_effect_state;
};

static inline struct pid_driver *impl_from_IDirectInputEffectDriver( IDirectInputEffectDriver *iface )
{
    return CONTAINING_RECORD( iface, struct pid_driver, IDirectInputEffectDriver_iface );
}

#ifndef NDEBUG
static inline BOOL pid_driver_is_locked( struct pid_driver *impl )
{
    return impl->cs.OwningThread == ULongToHandle( GetCurrentThreadId() );
}
#endif

static void pid_init_collection( struct pid_driver *impl, UINT index, struct hid_collection_node *node )
{
    struct pid_set_constant_force *set_constant_force = &impl->pid_set_constant_force;
    struct pid_parameter_block_size *parameter_block_size = &impl->pid_parameter_block_size;
    struct pid_set_ramp_force *set_ramp_force = &impl->pid_set_ramp_force;
    struct pid_control_report *device_control = &impl->pid_device_control;
    struct pid_control_report *effect_control = &impl->pid_effect_control;
    struct pid_effect_update *effect_update = &impl->pid_effect_update;
    struct pid_set_condition *set_condition = &impl->pid_set_condition;
    struct pid_set_periodic *set_periodic = &impl->pid_set_periodic;
    struct pid_set_envelope *set_envelope = &impl->pid_set_envelope;
    struct pid_device_gain *device_gain = &impl->pid_device_gain;
    struct pid_device_pool *device_pool = &impl->pid_device_pool;
    struct pid_block_free *block_free = &impl->pid_block_free;
    struct pid_block_load *block_load = &impl->pid_block_load;
    struct pid_new_effect *new_effect = &impl->pid_new_effect;
    struct pid_effect_state *effect_state = &impl->pid_effect_state;

#define SET_COLLECTION( rep )                                          \
    do                                                                 \
    {                                                                  \
        if (rep->collection) FIXME( "duplicate " #rep " report!\n" );  \
        else rep->collection = index;                                  \
    } while (0)

#define SET_SUB_COLLECTION( rep, sub )                                 \
    do {                                                               \
        if (node->parent != rep->collection)                           \
            FIXME( "unexpected " #rep "." #sub " parent!\n" );         \
        else if (rep->sub)                                             \
            FIXME( "duplicate " #rep "." #sub " collection!\n" );      \
        else                                                           \
            rep->sub = index;                                          \
    } while (0)

    if (node->usage_page != HID_USAGE_PAGE_PID) return;

    switch (node->usage)
    {
    case PID_USAGE_DEVICE_CONTROL_REPORT: SET_COLLECTION( device_control ); break;
    case PID_USAGE_EFFECT_OPERATION_REPORT: SET_COLLECTION( effect_control ); break;
    case PID_USAGE_SET_EFFECT_REPORT: SET_COLLECTION( effect_update ); break;
    case PID_USAGE_SET_PERIODIC_REPORT: SET_COLLECTION( set_periodic ); break;
    case PID_USAGE_SET_ENVELOPE_REPORT: SET_COLLECTION( set_envelope ); break;
    case PID_USAGE_SET_CONDITION_REPORT: SET_COLLECTION( set_condition ); break;
    case PID_USAGE_SET_CONSTANT_FORCE_REPORT: SET_COLLECTION( set_constant_force ); break;
    case PID_USAGE_SET_RAMP_FORCE_REPORT: SET_COLLECTION( set_ramp_force ); break;
    case PID_USAGE_DEVICE_GAIN_REPORT: SET_COLLECTION( device_gain ); break;
    case PID_USAGE_POOL_REPORT: SET_COLLECTION( device_pool ); break;
    case PID_USAGE_PARAMETER_BLOCK_SIZE: SET_COLLECTION( parameter_block_size ); break;
    case PID_USAGE_BLOCK_FREE_REPORT: SET_COLLECTION( block_free ); break;
    case PID_USAGE_BLOCK_LOAD_REPORT: SET_COLLECTION( block_load ); break;
    case PID_USAGE_CREATE_NEW_EFFECT_REPORT: SET_COLLECTION( new_effect ); break;
    case PID_USAGE_STATE_REPORT: SET_COLLECTION( effect_state ); break;

    case PID_USAGE_DEVICE_CONTROL: SET_SUB_COLLECTION( device_control, control_coll ); break;
    case PID_USAGE_EFFECT_OPERATION: SET_SUB_COLLECTION( effect_control, control_coll ); break;
    case PID_USAGE_EFFECT_TYPE:
        if (node->parent == effect_update->collection)
            SET_SUB_COLLECTION( effect_update, type_coll );
        else if (node->parent == new_effect->collection)
            SET_SUB_COLLECTION( new_effect, type_coll );
        break;
    case PID_USAGE_AXES_ENABLE: SET_SUB_COLLECTION( effect_update, axes_coll ); break;
    case PID_USAGE_DIRECTION: SET_SUB_COLLECTION( effect_update, direction_coll ); break;
    case PID_USAGE_BLOCK_LOAD_STATUS: SET_SUB_COLLECTION( block_load, status_coll ); break;
    }

#undef SET_SUB_COLLECTION
#undef SET_COLLECTION
}

static void pid_init_caps( struct pid_driver *impl, struct hid_value_caps *caps, USAGE usage, BOOL output )
{
    struct pid_set_constant_force *set_constant_force = &impl->pid_set_constant_force;
    struct pid_parameter_block_size *parameter_block_size = &impl->pid_parameter_block_size;
    struct pid_set_ramp_force *set_ramp_force = &impl->pid_set_ramp_force;
    struct pid_control_report *device_control = &impl->pid_device_control;
    struct pid_control_report *effect_control = &impl->pid_effect_control;
    struct pid_effect_update *effect_update = &impl->pid_effect_update;
    struct pid_set_condition *set_condition = &impl->pid_set_condition;
    struct pid_set_periodic *set_periodic = &impl->pid_set_periodic;
    struct pid_set_envelope *set_envelope = &impl->pid_set_envelope;
    struct pid_device_gain *device_gain = &impl->pid_device_gain;
    struct pid_device_pool *device_pool = &impl->pid_device_pool;
    struct pid_block_free *block_free = &impl->pid_block_free;
    struct pid_block_load *block_load = &impl->pid_block_load;
    struct pid_new_effect *new_effect = &impl->pid_new_effect;
    struct pid_effect_state *effect_state = &impl->pid_effect_state;
    UINT collection = caps->link_collection;

#define SET_REPORT_ID( rep )                                           \
    do                                                                 \
    {                                                                  \
        if (!rep->id)                                                  \
            rep->id = caps->report_id;                                 \
        else if (rep->id != caps->report_id)                           \
            FIXME( "multiple " #rep " report ids!\n" );                \
    } while (0)

    if (!collection) return;

    if (collection == effect_state->collection)
    {
        SET_REPORT_ID( effect_state );
        if (usage == PID_USAGE_SAFETY_SWITCH)
            effect_state->safety_switch_caps = caps;
        if (usage == PID_USAGE_ACTUATOR_POWER)
            effect_state->actuator_power_caps = caps;
        if (usage == PID_USAGE_ACTUATOR_OVERRIDE_SWITCH)
            effect_state->actuator_override_switch_caps = caps;
    }

    if (!output) return;

    if (collection == device_control->control_coll)
        SET_REPORT_ID( device_control );
    if (collection == effect_control->control_coll)
        SET_REPORT_ID( effect_control );
    if (collection == effect_update->type_coll)
        SET_REPORT_ID( effect_update );
    if (collection == effect_update->collection)
    {
        SET_REPORT_ID( effect_update );
        if (usage == PID_USAGE_DURATION)
            effect_update->duration_caps = caps;
        if (usage == PID_USAGE_GAIN)
        {
            caps->physical_min = 0;
            caps->physical_max = 10000;
            effect_update->gain_caps = caps;
        }
        if (usage == PID_USAGE_SAMPLE_PERIOD)
            effect_update->sample_period_caps = caps;
        if (usage == PID_USAGE_START_DELAY)
            effect_update->start_delay_caps = caps;
        if (usage == PID_USAGE_TRIGGER_BUTTON)
            effect_update->trigger_button_caps = caps;
        if (usage == PID_USAGE_TRIGGER_REPEAT_INTERVAL)
            effect_update->trigger_repeat_interval_caps = caps;
    }
    if (collection == effect_update->axes_coll)
    {
        SET_REPORT_ID( effect_update );
        if (effect_update->axis_count >= MAX_PID_AXES) FIXME( "more than %d PID axes detected\n", MAX_PID_AXES );
        else effect_update->axis_caps[effect_update->axis_count] = caps;
        effect_update->axis_count++;
    }
    if (collection == effect_update->direction_coll)
    {
        SET_REPORT_ID( effect_update );
        caps->physical_min = 0;
        caps->physical_max = 35900;
        if (effect_update->direction_count >= MAX_PID_AXES) FIXME( "more than %d PID directions detected\n", MAX_PID_AXES );
        else effect_update->direction_caps[effect_update->direction_count] = caps;
        effect_update->direction_count++;
    }
    if (collection == set_periodic->collection)
    {
        SET_REPORT_ID( set_periodic );
        if (usage == PID_USAGE_MAGNITUDE)
        {
            caps->physical_min = 0;
            caps->physical_max = 10000;
            set_periodic->magnitude_caps = caps;
        }
        if (usage == PID_USAGE_PERIOD)
            set_periodic->period_caps = caps;
        if (usage == PID_USAGE_PHASE)
        {
            caps->physical_min = 0;
            caps->physical_max = 35900;
            set_periodic->phase_caps = caps;
        }
        if (usage == PID_USAGE_OFFSET)
        {
            caps->physical_min = -10000;
            caps->physical_max = 10000;
            set_periodic->offset_caps = caps;
        }
    }
    if (collection == set_envelope->collection)
    {
        SET_REPORT_ID( set_envelope );
        if (usage == PID_USAGE_ATTACK_LEVEL)
        {
            caps->physical_min = 0;
            caps->physical_max = 10000;
            set_envelope->attack_level_caps = caps;
        }
        if (usage == PID_USAGE_ATTACK_TIME)
            set_envelope->attack_time_caps = caps;
        if (usage == PID_USAGE_FADE_LEVEL)
        {
            caps->physical_min = 0;
            caps->physical_max = 10000;
            set_envelope->fade_level_caps = caps;
        }
        if (usage == PID_USAGE_FADE_TIME)
            set_envelope->fade_time_caps = caps;
    }
    if (collection == set_condition->collection)
    {
        SET_REPORT_ID( set_condition );
        if (usage == PID_USAGE_CP_OFFSET)
        {
            caps->physical_min = -10000;
            caps->physical_max = 10000;
            set_condition->center_point_offset_caps = caps;
        }
        if (usage == PID_USAGE_POSITIVE_COEFFICIENT)
        {
            caps->physical_min = -10000;
            caps->physical_max = 10000;
            set_condition->positive_coefficient_caps = caps;
        }
        if (usage == PID_USAGE_NEGATIVE_COEFFICIENT)
        {
            caps->physical_min = -10000;
            caps->physical_max = 10000;
            set_condition->negative_coefficient_caps = caps;
        }
        if (usage == PID_USAGE_POSITIVE_SATURATION)
        {
            caps->physical_min = 0;
            caps->physical_max = 10000;
            set_condition->positive_saturation_caps = caps;
        }
        if (usage == PID_USAGE_NEGATIVE_SATURATION)
        {
            caps->physical_min = 0;
            caps->physical_max = 10000;
            set_condition->negative_saturation_caps = caps;
        }
        if (usage == PID_USAGE_DEAD_BAND)
        {
            caps->physical_min = 0;
            caps->physical_max = 10000;
            set_condition->dead_band_caps = caps;
        }
    }
    if (collection == set_constant_force->collection)
    {
        SET_REPORT_ID( set_constant_force );
        if (usage == PID_USAGE_MAGNITUDE)
        {
            caps->physical_min = -10000;
            caps->physical_max = 10000;
            set_constant_force->magnitude_caps = caps;
        }
    }
    if (collection == set_ramp_force->collection)
    {
        SET_REPORT_ID( set_ramp_force );
        if (usage == PID_USAGE_RAMP_START)
        {
            caps->physical_min = -10000;
            caps->physical_max = 10000;
            set_ramp_force->start_caps = caps;
        }
        if (usage == PID_USAGE_RAMP_END)
        {
            caps->physical_min = -10000;
            caps->physical_max = 10000;
            set_ramp_force->end_caps = caps;
        }
    }
    if (collection == device_gain->collection)
    {
        SET_REPORT_ID( device_gain );
        if (usage == PID_USAGE_DEVICE_GAIN)
        {
            caps->physical_min = 0;
            caps->physical_max = 10000;
            device_gain->device_gain_caps = caps;
        }
    }
    if (collection == device_pool->collection)
    {
        SET_REPORT_ID( device_pool );
        if (usage == PID_USAGE_DEVICE_MANAGED_POOL)
            device_pool->device_managed_caps = caps;
    }
    if (collection == parameter_block_size->collection)
        SET_REPORT_ID( parameter_block_size );
    if (collection == block_free->collection)
        SET_REPORT_ID( block_free );
    if (collection == block_load->collection)
        SET_REPORT_ID( block_load );
    if (collection == block_load->status_coll)
        SET_REPORT_ID( block_load );
    if (collection == new_effect->collection)
        SET_REPORT_ID( new_effect );
    if (collection == new_effect->type_coll)
        SET_REPORT_ID( new_effect );

#undef SET_REPORT_ID
}

static void pid_init_reports( struct pid_driver *impl )
{
    struct hid_preparsed_data *preparsed = (struct hid_preparsed_data *)impl->preparsed;
    struct hid_value_caps *caps, *caps_end, *nary, *nary_end;
    struct hid_collection_node *node;
    UINT i, j, count;

    node = HID_COLLECTION_NODES( preparsed );
    for (i = 0; i < preparsed->number_link_collection_nodes; ++i)
    {
        if (!node[i].usage_page) continue;
        if (node[i].usage_page >= HID_USAGE_PAGE_VENDOR_DEFINED_BEGIN) continue;
        pid_init_collection( impl, i, node + i );
    }

    for (caps = HID_INPUT_VALUE_CAPS( preparsed ), caps_end = caps + preparsed->input_caps_count;
         caps != caps_end; ++caps)
    {
        if (!caps->usage_page) continue;
        if (caps->usage_page >= HID_USAGE_PAGE_VENDOR_DEFINED_BEGIN) continue;
        for (j = caps->usage_min; j <= caps->usage_max; ++j)
        {
            if (!(caps->flags & HID_VALUE_CAPS_IS_BUTTON) && caps->usage_page == HID_USAGE_PAGE_GENERIC &&
                j == HID_USAGE_GENERIC_HATSWITCH) continue;
            pid_init_caps( impl, caps, j, FALSE );
        }
    }

    count = preparsed->output_caps_count + preparsed->feature_caps_count;
    for (caps = HID_OUTPUT_VALUE_CAPS( preparsed ), caps_end = caps + count; caps != caps_end; ++caps)
    {
        if (!caps->usage_page) continue;
        if (caps->usage_page >= HID_USAGE_PAGE_VENDOR_DEFINED_BEGIN) continue;

        if (caps->flags & HID_VALUE_CAPS_ARRAY_HAS_MORE)
        {
            for (nary_end = caps - 1; caps != caps_end; caps++)
                if (!(caps->flags & HID_VALUE_CAPS_ARRAY_HAS_MORE)) break;
            for (nary = caps; nary != nary_end; nary--) pid_init_caps( impl, nary, nary->usage_min, TRUE );
            if (caps == caps_end) break;
        }
        else for (j = caps->usage_min; j <= caps->usage_max; ++j) pid_init_caps( impl, caps, j, TRUE );
    }
}

static LONG scale_to_logical_value( LONG value, struct hid_value_caps *caps )
{
    LONG log_min, log_max, phy_min, phy_max;

    if (!caps) return value;

    log_min = caps->logical_min;
    log_max = caps->logical_max;
    phy_min = caps->physical_min;
    phy_max = caps->physical_max;

    if (phy_max || phy_min)
    {
        if (value > phy_max || value < phy_min) value = -1;
        else value = log_min + (value - phy_min) * (log_max - log_min) / (phy_max - phy_min);
    }

    return value;
}

static LONG clamp_to_physical_value( LONG value, struct hid_value_caps *caps )
{
    LONG phy_min, phy_max;

    if (!caps) return value;

    phy_min = caps->physical_min;
    phy_max = caps->physical_max;
    return max( min( value, phy_max ), phy_min );
}

static void set_report_value( struct pid_driver *impl, char *report_buf, struct hid_value_caps *caps, LONG value )
{
    ULONG report_len = impl->caps.OutputReportByteLength;
    NTSTATUS status;

    if (!caps) return;

    status = HidP_SetUsageValue( HidP_Output, caps->usage_page, caps->link_collection,
                                 caps->usage_min, value, impl->preparsed, report_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS) WARN( "HidP_SetUsageValue %04x:%04x returned %#lx\n",
                                             caps->usage_page, caps->usage_min, status );
}

static void set_parameter_value( struct pid_driver *impl, char *report_buf, struct hid_value_caps *caps, LONG value )
{
    value = scale_to_logical_value( value, caps );
    set_report_value( impl, report_buf, caps, value );
}

static void set_parameter_value_clamp( struct pid_driver *impl, char *report_buf, struct hid_value_caps *caps, LONG value )
{
    value = clamp_to_physical_value( value, caps );
    set_parameter_value( impl, report_buf, caps, value );
}

static void set_parameter_value_angle( struct pid_driver *impl, char *report_buf, struct hid_value_caps *caps, LONG value )
{
    LONG exp;
    if (!caps) return;
    exp = caps->units_exp;
    if (caps->units != 0x14) WARN( "unknown angle unit caps %#lx\n", caps->units );
    else if (exp < -2) while (exp++ < -2) value *= 10;
    else if (exp > -2) while (exp-- > -2) value /= 10;
    set_parameter_value_clamp( impl, report_buf, caps, value );
}

static void set_parameter_value_us( struct pid_driver *impl, char *report_buf, struct hid_value_caps *caps, LONG value )
{
    LONG exp;

    if (!caps) return;
    if (value == INFINITE)
    {
        set_report_value( impl, report_buf, caps, caps->physical_min - 1 );
        return;
    }

    exp = caps->units_exp;
    if (caps->units != 0x1003) WARN( "unknown time unit caps %#lx\n", caps->units );
    else if (exp < -6) while (exp++ < -6) value *= 10;
    else if (exp > -6) while (exp-- > -6) value /= 10;

    /* testing shows that duration values are not clamped, any out-of-range values becomes -1 */
    set_parameter_value( impl, report_buf, caps, value );
}

static BOOL pid_write_report( struct pid_driver *impl, char *report_buf, ULONG report_len )
{
    DWORD written;
    return WriteFile( impl->device, report_buf, report_len, &written, NULL );
}

static BOOL pid_get_report_id( struct pid_driver *impl, UINT collection, USAGE usage, BYTE *id )
{
    HIDP_VALUE_CAPS value_caps;
    HIDP_BUTTON_CAPS button_caps;
    USHORT count = 1;
    NTSTATUS status;

    status = HidP_GetSpecificValueCaps( HidP_Feature, HID_USAGE_PAGE_PID, collection, usage,
                                        &value_caps, &count, impl->preparsed );
    if (status == HIDP_STATUS_SUCCESS || status == HIDP_STATUS_BUFFER_TOO_SMALL)
    {
        *id = value_caps.ReportID;
        return TRUE;
    }

    count = 1;
    status = HidP_GetSpecificButtonCaps( HidP_Feature, HID_USAGE_PAGE_PID, collection, usage,
                                         &button_caps, &count, impl->preparsed );
    if (status == HIDP_STATUS_SUCCESS || status == HIDP_STATUS_BUFFER_TOO_SMALL)
    {
        *id = button_caps.ReportID;
        return TRUE;
    }

    return FALSE;
}

static BOOL pid_get_feature( struct pid_driver *impl, UINT collection, USAGE usage )
{
    ULONG report_len = impl->caps.FeatureReportByteLength;
    NTSTATUS status;
    BYTE id;

    if (!collection) return FALSE;
    if (!pid_get_report_id( impl, collection, usage, &id )) return FALSE;

    memset( impl->feature_report_buf, 0, report_len );
    status = HidP_InitializeReportForID( HidP_Feature, id, impl->preparsed, impl->feature_report_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS) return FALSE;
    return HidD_GetFeature( impl->device, impl->feature_report_buf, report_len );
}

static void pid_parse_state_report( struct pid_driver *impl )
{
    ULONG index, count, report_len = impl->caps.InputReportByteLength;
    char *report_buf = impl->input_report_buf;
    struct pid_effect *effect;
    UINT device_state, effect_state;
    NTSTATUS status;

    if (!impl->pid_effect_state.id || report_buf[0] != impl->pid_effect_state.id) return;

    count = impl->usages_count;
    memset( impl->usages_buf, 0, count * sizeof(*impl->usages_buf) );
    status = HidP_GetUsagesEx( HidP_Input, 0, impl->usages_buf, &count, impl->preparsed, report_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS) WARN( "HidP_GetUsagesEx returned %#lx\n", status );

    status = HidP_GetUsageValue( HidP_Input, HID_USAGE_PAGE_PID, 0, PID_USAGE_EFFECT_BLOCK_INDEX,
                                 &index, impl->preparsed, report_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS) WARN( "HidP_GetUsageValue EFFECT_BLOCK_INDEX returned %#lx\n", status );

    effect_state = 0;
    device_state = 0;
    while (count--)
    {
        USAGE_AND_PAGE *button = impl->usages_buf + count;
        if (button->UsagePage != HID_USAGE_PAGE_PID)
            FIXME( "unimplemented usage page %#04x.\n", button->UsagePage );
        else switch (button->Usage)
        {
        case PID_USAGE_DEVICE_PAUSED: device_state |= DIGFFS_PAUSED; break;
        case PID_USAGE_ACTUATORS_ENABLED: device_state |= DIGFFS_ACTUATORSON; break;
        case PID_USAGE_SAFETY_SWITCH: device_state |= DIGFFS_SAFETYSWITCHON; break;
        case PID_USAGE_ACTUATOR_OVERRIDE_SWITCH: device_state |= DIGFFS_USERFFSWITCHON; break;
        case PID_USAGE_ACTUATOR_POWER: device_state |= DIGFFS_POWERON; break;
        case PID_USAGE_EFFECT_PLAYING: effect_state = DIEGES_PLAYING; break;
        default: FIXME( "unimplemented usage %#04x\n", button->Usage ); break;
        }
    }
    if (!(device_state & DIGFFS_ACTUATORSON)) device_state |= DIGFFS_ACTUATORSOFF;
    if (!(device_state & DIGFFS_SAFETYSWITCHON) && impl->pid_effect_state.safety_switch_caps)
        device_state |= DIGFFS_SAFETYSWITCHOFF;
    if (!(device_state & DIGFFS_USERFFSWITCHON) && impl->pid_effect_state.actuator_override_switch_caps)
        device_state |= DIGFFS_USERFFSWITCHOFF;
    if (!(device_state & DIGFFS_POWERON) && impl->pid_effect_state.actuator_power_caps)
        device_state |= DIGFFS_POWEROFF;

    TRACE( "effect %lu state %#x, device state %#x\n", index, effect_state, device_state );

    LIST_FOR_EACH_ENTRY( effect, &impl->effect_list, struct pid_effect, entry )
        if (effect->index == index) effect->status = effect_state;
    impl->state = device_state;
}

static void pid_read_input_reports( struct pid_driver *impl )
{
    ULONG report_len = impl->caps.InputReportByteLength;
    DWORD count;

    assert( pid_driver_is_locked( impl ) );

    if (impl->read_device == INVALID_HANDLE_VALUE) return;

    for (;;)
    {
        if (impl->read_pending)
        {
            if (!GetOverlappedResult( impl->read_device, &impl->read_ovl, &count, FALSE ))
            {
                if (GetLastError() == ERROR_IO_INCOMPLETE) return;
                WARN( "GetOverlappedResult failed, error %lu\n", GetLastError() );
                impl->read_pending = FALSE;
                return;
            }
            impl->read_pending = FALSE;
            pid_parse_state_report( impl );
        }

        memset( &impl->read_ovl, 0, sizeof(impl->read_ovl) );
        impl->read_ovl.hEvent = impl->read_event;
        if (ReadFile( impl->read_device, impl->input_report_buf, report_len, &count, &impl->read_ovl ))
        {
            pid_parse_state_report( impl );
            continue;
        }
        if (GetLastError() != ERROR_IO_PENDING)
        {
            WARN( "ReadFile failed, error %lu\n", GetLastError() );
            return;
        }
        impl->read_pending = TRUE;
    }
}

static void pid_effect_destroy( struct pid_effect *effect )
{
    list_remove( &effect->entry );
    free( effect->set_envelope_buf );
    free( effect->type_specific_buf );
    free( effect->effect_update_buf );
    free( effect->effect_control_buf );
    free( effect );
}

static void pid_driver_close( struct pid_driver *impl )
{
    struct pid_effect *effect, *next;

    LIST_FOR_EACH_ENTRY_SAFE( effect, next, &impl->effect_list, struct pid_effect, entry )
        pid_effect_destroy( effect );

    if (impl->read_device != INVALID_HANDLE_VALUE)
    {
        if (impl->read_pending && CancelIoEx( impl->read_device, &impl->read_ovl ))
        {
            DWORD count;
            GetOverlappedResult( impl->read_device, &impl->read_ovl, &count, TRUE );
        }
        CloseHandle( impl->read_device );
    }
    impl->read_device = INVALID_HANDLE_VALUE;
    impl->read_pending = FALSE;
    if (impl->device != INVALID_HANDLE_VALUE) CloseHandle( impl->device );
    impl->device = INVALID_HANDLE_VALUE;
    if (impl->preparsed) HidD_FreePreparsedData( impl->preparsed );
    impl->preparsed = NULL;

    free( impl->input_report_buf );
    impl->input_report_buf = NULL;
    free( impl->output_report_buf );
    impl->output_report_buf = NULL;
    free( impl->feature_report_buf );
    impl->feature_report_buf = NULL;
    free( impl->usages_buf );
    impl->usages_buf = NULL;
    free( impl->objects );
    impl->objects = NULL;
    impl->object_count = 0;
    impl->objects_init = FALSE;

    memset( &impl->pid_device_control, 0, offsetof(struct pid_driver, pid_effect_state) +
            sizeof(impl->pid_effect_state) - offsetof(struct pid_driver, pid_device_control) );
    memset( impl->effect_inuse, 0, sizeof(impl->effect_inuse) );
    impl->state = 0;
}

static BOOL pid_has_collection( struct pid_driver *impl, USAGE usage )
{
    struct hid_preparsed_data *preparsed = (struct hid_preparsed_data *)impl->preparsed;
    struct hid_collection_node *node = HID_COLLECTION_NODES( preparsed );
    UINT i;

    for (i = 0; i < preparsed->number_link_collection_nodes; ++i)
        if (node[i].usage_page == HID_USAGE_PAGE_PID && node[i].usage == usage) return TRUE;
    return FALSE;
}

static BOOL pid_has_value( struct pid_driver *impl, USAGE usage )
{
    HIDP_VALUE_CAPS caps;
    USHORT count = 1;
    NTSTATUS status;

    status = HidP_GetSpecificValueCaps( HidP_Output, HID_USAGE_PAGE_PID, 0, usage, &caps, &count, impl->preparsed );
    return status == HIDP_STATUS_SUCCESS || status == HIDP_STATUS_BUFFER_TOO_SMALL;
}

static BOOL pid_has_button( struct pid_driver *impl, USAGE usage )
{
    HIDP_BUTTON_CAPS caps;
    USHORT count = 1;
    NTSTATUS status;

    status = HidP_GetSpecificButtonCaps( HidP_Output, HID_USAGE_PAGE_PID, 0, usage, &caps, &count, impl->preparsed );
    return status == HIDP_STATUS_SUCCESS || status == HIDP_STATUS_BUFFER_TOO_SMALL;
}

static const struct
{
    DIEFFECTATTRIBUTES attributes;
    const GUID *guid;
    const WCHAR *name;
}
pid_effect_attributes[] =
{
    {{MAKELONG(PID_USAGE_ET_CONSTANT_FORCE, HID_USAGE_PAGE_PID), 0x8601, 0x3fd, 0x3fd, 0x20}, &GUID_ConstantForce, L"GUID_ConstantForce"},
    {{MAKELONG(PID_USAGE_ET_RAMP, HID_USAGE_PAGE_PID), 0x8602, 0x3fd, 0x3fd, 0x20}, &GUID_RampForce, L"GUID_RampForce"},
    {{MAKELONG(PID_USAGE_ET_SQUARE, HID_USAGE_PAGE_PID), 0x8603, 0x3fd, 0x3fd, 0x20}, &GUID_Square, L"GUID_Square"},
    {{MAKELONG(PID_USAGE_ET_SINE, HID_USAGE_PAGE_PID), 0x8603, 0x3fd, 0x3fd, 0x20}, &GUID_Sine, L"GUID_Sine"},
    {{MAKELONG(PID_USAGE_ET_TRIANGLE, HID_USAGE_PAGE_PID), 0x8603, 0x3fd, 0x3fd, 0x20}, &GUID_Triangle, L"GUID_Triangle"},
    {{MAKELONG(PID_USAGE_ET_SAWTOOTH_UP, HID_USAGE_PAGE_PID), 0x8603, 0x3fd, 0x3fd, 0x20}, &GUID_SawtoothUp, L"GUID_SawtoothUp"},
    {{MAKELONG(PID_USAGE_ET_SAWTOOTH_DOWN, HID_USAGE_PAGE_PID), 0x8603, 0x3fd, 0x3fd, 0x20}, &GUID_SawtoothDown, L"GUID_SawtoothDown"},
    {{MAKELONG(PID_USAGE_ET_SPRING, HID_USAGE_PAGE_PID), 0xc804, 0x365, 0x365, 0x20}, &GUID_Spring, L"GUID_Spring"},
    {{MAKELONG(PID_USAGE_ET_DAMPER, HID_USAGE_PAGE_PID), 0xc804, 0x365, 0x365, 0x20}, &GUID_Damper, L"GUID_Damper"},
    {{MAKELONG(PID_USAGE_ET_INERTIA, HID_USAGE_PAGE_PID), 0xc804, 0x365, 0x365, 0x20}, &GUID_Inertia, L"GUID_Inertia"},
    {{MAKELONG(PID_USAGE_ET_FRICTION, HID_USAGE_PAGE_PID), 0xc804, 0x365, 0x365, 0x20}, &GUID_Friction, L"GUID_Friction"},
    {{MAKELONG(PID_USAGE_ET_CUSTOM_FORCE_DATA, HID_USAGE_PAGE_PID), 0xc805, 0x3fd, 0x3fd, 0x20}, &GUID_CustomForce, L"GUID_CustomForce"},
};

static void pid_get_supported_flags( struct pid_driver *impl, DWORD *type_mask, DWORD *params_mask, DWORD *coords_mask )
{
    *type_mask = 0;
    if (pid_has_collection( impl, PID_USAGE_SET_CONSTANT_FORCE_REPORT )) *type_mask |= DIEFT_CONSTANTFORCE;
    if (pid_has_collection( impl, PID_USAGE_SET_RAMP_FORCE_REPORT )) *type_mask |= DIEFT_RAMPFORCE;
    if (pid_has_collection( impl, PID_USAGE_SET_PERIODIC_REPORT )) *type_mask |= DIEFT_PERIODIC;
    if (pid_has_collection( impl, PID_USAGE_SET_CONDITION_REPORT )) *type_mask |= DIEFT_CONDITION;
    if (pid_has_collection( impl, PID_USAGE_SET_CUSTOM_FORCE_REPORT )) *type_mask |= DIEFT_CUSTOMFORCE;
    if (pid_has_value( impl, PID_USAGE_ATTACK_LEVEL )) *type_mask |= DIEFT_FFATTACK;
    if (pid_has_value( impl, PID_USAGE_FADE_LEVEL )) *type_mask |= DIEFT_FFFADE;
    if (pid_has_value( impl, PID_USAGE_POSITIVE_SATURATION )) *type_mask |= DIEFT_SATURATION;
    if (pid_has_value( impl, PID_USAGE_NEGATIVE_COEFFICIENT )) *type_mask |= DIEFT_POSNEGCOEFFICIENTS;
    if (pid_has_value( impl, PID_USAGE_NEGATIVE_SATURATION )) *type_mask |= DIEFT_POSNEGSATURATION;
    if (pid_has_value( impl, PID_USAGE_DEAD_BAND )) *type_mask |= DIEFT_DEADBAND;
    if (pid_has_value( impl, PID_USAGE_START_DELAY )) *type_mask |= DIEFT_STARTDELAY;

    *params_mask = DIEP_TYPESPECIFICPARAMS;
    if (pid_has_value( impl, PID_USAGE_DURATION )) *params_mask |= DIEP_DURATION;
    if (pid_has_value( impl, PID_USAGE_SAMPLE_PERIOD )) *params_mask |= DIEP_SAMPLEPERIOD;
    if (pid_has_value( impl, PID_USAGE_GAIN )) *params_mask |= DIEP_GAIN;
    if (pid_has_value( impl, PID_USAGE_TRIGGER_BUTTON )) *params_mask |= DIEP_TRIGGERBUTTON;
    if (pid_has_value( impl, PID_USAGE_TRIGGER_REPEAT_INTERVAL )) *params_mask |= DIEP_TRIGGERREPEATINTERVAL;
    if (pid_has_collection( impl, PID_USAGE_AXES_ENABLE )) *params_mask |= DIEP_AXES;
    if (pid_has_collection( impl, PID_USAGE_DIRECTION )) *params_mask |= DIEP_DIRECTION;
    if (pid_has_collection( impl, PID_USAGE_SET_ENVELOPE_REPORT )) *params_mask |= DIEP_ENVELOPE;
    if (pid_has_value( impl, PID_USAGE_START_DELAY )) *params_mask |= DIEP_STARTDELAY;

    *coords_mask = 0;
    if (pid_has_button( impl, PID_USAGE_DIRECTION_ENABLE )) *coords_mask |= DIEFF_POLAR;
}

static void pid_init_registry( struct pid_driver *impl )
{
    static const WCHAR oem_path[] = L"System\\CurrentControlSet\\Control\\MediaProperties\\PrivateProperties"
                                    "\\Joystick\\OEM\\VID_%04X&PID_%04X\\OEMForceFeedback";
    static const BYTE created_by[4] = {0x00, 0x08, 0x00, 0x00};
    DIFFDEVICEATTRIBUTES device_attributes = {.dwFFSamplePeriod = 1000000, .dwFFMinTimeResolution = 1000000};
    DWORD i, size, type, value, type_mask, params_mask, coords_mask;
    WCHAR path[MAX_PATH], guid[39];
    HKEY key, effects, effect;

    swprintf( path, ARRAY_SIZE(path), oem_path, impl->attrs.VendorID, impl->attrs.ProductID );

    if (!RegOpenKeyExW( HKEY_CURRENT_USER, path, 0, KEY_READ, &key ))
    {
        size = sizeof(value);
        if (!RegQueryValueExW( key, L"CreatedBy", NULL, NULL, (BYTE *)&value, &size ) && value >= 0x720)
        {
            RegCloseKey( key );
            return;
        }
        RegCloseKey( key );
    }

    if (RegCreateKeyExW( HKEY_CURRENT_USER, path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &key, NULL )) return;

    pid_get_supported_flags( impl, &type_mask, &params_mask, &coords_mask );
    if (!RegCreateKeyExW( key, L"Effects", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &effects, NULL ))
    {
        for (i = 0; i < ARRAY_SIZE(pid_effect_attributes); ++i)
        {
            DIEFFECTATTRIBUTES attributes = pid_effect_attributes[i].attributes;
            const WCHAR *name = pid_effect_attributes[i].name;

            if (!pid_has_button( impl, LOWORD(attributes.dwEffectId) )) continue;

            StringFromGUID2( pid_effect_attributes[i].guid, guid, ARRAY_SIZE(guid) );
            if (RegCreateKeyExW( effects, guid, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &effect, NULL )) continue;
            RegSetValueExW( effect, NULL, 0, REG_SZ, (const BYTE *)name, (wcslen( name ) + 1) * sizeof(WCHAR) );
            attributes.dwEffType &= type_mask;
            attributes.dwStaticParams &= params_mask;
            attributes.dwDynamicParams &= params_mask;
            attributes.dwCoords &= coords_mask;
            RegSetValueExW( effect, L"Attributes", 0, REG_BINARY, (const BYTE *)&attributes, sizeof(attributes) );
            RegCloseKey( effect );
        }
        RegCloseKey( effects );
    }

    size = 0;
    if (RegQueryValueExW( key, L"CLSID", NULL, &type, NULL, &size ) || type != REG_SZ || size < 0x26)
    {
        StringFromGUID2( &IID_IDirectInputPIDDriver, guid, ARRAY_SIZE(guid) );
        RegSetValueExW( key, L"CLSID", 0, REG_SZ, (const BYTE *)guid, sizeof(guid) );
    }
    RegSetValueExW( key, L"CreatedBy", 0, REG_BINARY, created_by, sizeof(created_by) );
    RegSetValueExW( key, L"Attributes", 0, REG_BINARY, (const BYTE *)&device_attributes, sizeof(device_attributes) );
    RegCloseKey( key );
}

static HRESULT pid_driver_open( struct pid_driver *impl )
{
    ULONG size;

    impl->device = CreateFileW( impl->path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, 0, NULL );
    if (impl->device == INVALID_HANDLE_VALUE) return E_HANDLE;

    impl->attrs.Size = sizeof(impl->attrs);
    if (!HidD_GetAttributes( impl->device, &impl->attrs )) return DIERR_DRIVERFIRST + 3;
    if (!HidD_GetPreparsedData( impl->device, &impl->preparsed )) return DIERR_DRIVERFIRST + 3;
    if (HidP_GetCaps( impl->preparsed, &impl->caps ) != HIDP_STATUS_SUCCESS) return DIERR_DRIVERFIRST + 3;

    if (!(impl->input_report_buf = calloc( 1, max( impl->caps.InputReportByteLength, 1 ) ))) return E_OUTOFMEMORY;
    if (!(impl->output_report_buf = calloc( 1, max( impl->caps.OutputReportByteLength, 1 ) ))) return E_OUTOFMEMORY;
    if (!(impl->feature_report_buf = calloc( 1, max( impl->caps.FeatureReportByteLength, 1 ) ))) return E_OUTOFMEMORY;
    impl->usages_count = HidP_MaxUsageListLength( HidP_Input, 0, impl->preparsed );
    size = max( impl->usages_count, 1 ) * sizeof(USAGE_AND_PAGE);
    if (!(impl->usages_buf = calloc( 1, size ))) return E_OUTOFMEMORY;

    pid_init_reports( impl );
    pid_init_registry( impl );

    pid_get_feature( impl, impl->pid_device_pool.collection, PID_USAGE_SIMULTANEOUS_EFFECTS_MAX );
    pid_get_feature( impl, impl->pid_parameter_block_size.collection, PID_USAGE_SET_CONSTANT_FORCE_REPORT );

    impl->read_device = CreateFileW( impl->path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                     NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL );
    if (impl->read_device != INVALID_HANDLE_VALUE) pid_read_input_reports( impl );

    TRACE( "device control id %u, coll %u, control coll %u\n", impl->pid_device_control.id,
           impl->pid_device_control.collection, impl->pid_device_control.control_coll );
    TRACE( "effect update id %u, coll %u, type_coll %u\n", impl->pid_effect_update.id,
           impl->pid_effect_update.collection, impl->pid_effect_update.type_coll );
    TRACE( "device pool id %u, coll %u\n", impl->pid_device_pool.id, impl->pid_device_pool.collection );
    return DI_OK;
}

static BOOL CALLBACK pid_enum_object( const DIDEVICEOBJECTINSTANCEW *instance, void *context )
{
    struct pid_driver *impl = context;
    struct pid_object *objects;

    if (!(objects = realloc( impl->objects, (impl->object_count + 1) * sizeof(*objects) ))) return DIENUM_STOP;
    impl->objects = objects;
    objects[impl->object_count].type = instance->dwType;
    objects[impl->object_count].usages = MAKELONG( instance->wUsage, instance->wUsagePage );
    impl->object_count++;
    return DIENUM_CONTINUE;
}

static void pid_init_objects( struct pid_driver *impl )
{
    HRESULT (WINAPI *create)( HINSTANCE, DWORD, REFIID, void **, IUnknown * );
    IDirectInputDevice8W *device;
    IDirectInput8W *dinput;
    HMODULE module;

    if (impl->objects_init) return;
    impl->objects_init = TRUE;

    if (!(module = LoadLibraryW( L"dinput8.dll" ))) return;
    if ((create = (void *)GetProcAddress( module, "DirectInput8Create" )) &&
        SUCCEEDED(create( pid_instance, 0x800, &IID_IDirectInput8W, (void **)&dinput, NULL )))
    {
        if (SUCCEEDED(IDirectInput8_CreateDevice( dinput, &impl->instance, &device, NULL )))
        {
            IDirectInputDevice8_EnumObjects( device, pid_enum_object, impl, DIDFT_AXIS | DIDFT_BUTTON );
            IDirectInputDevice8_Release( device );
        }
        IDirectInput8_Release( dinput );
    }
    FreeLibrary( module );
}

static DWORD pid_object_usages( struct pid_driver *impl, DWORD type )
{
    DWORD i;

    pid_init_objects( impl );
    for (i = 0; i < impl->object_count; ++i)
        if ((impl->objects[i].type & 0x00ffffff) == (type & 0x00ffffff)) return impl->objects[i].usages;
    return 0;
}

static struct pid_effect *pid_find_effect( struct pid_driver *impl, DWORD index )
{
    struct pid_effect *effect;

    assert( pid_driver_is_locked( impl ) );

    LIST_FOR_EACH_ENTRY( effect, &impl->effect_list, struct pid_effect, entry )
        if (effect->index == index) return effect;
    return NULL;
}

static HRESULT find_next_effect_id( struct pid_driver *impl, ULONG *index, USAGE type )
{
    struct pid_device_pool *device_pool = &impl->pid_device_pool;
    struct pid_new_effect *new_effect = &impl->pid_new_effect;
    struct pid_block_load *block_load = &impl->pid_block_load;
    ULONG i, count, report_len = impl->caps.FeatureReportByteLength;
    NTSTATUS status;
    USAGE usage;

    assert( pid_driver_is_locked( impl ) );
    if (!device_pool->device_managed_caps)
    {
        for (i = 0; i < ARRAY_SIZE(impl->effect_inuse); ++i)
            if (!impl->effect_inuse[i]) break;
        if (i == ARRAY_SIZE(impl->effect_inuse)) return DIERR_DEVICEFULL;
        impl->effect_inuse[i] = TRUE;
        *index = i + 1;
    }
    else
    {
        status = HidP_InitializeReportForID( HidP_Feature, new_effect->id, impl->preparsed,
                                             impl->feature_report_buf, report_len );
        if (status != HIDP_STATUS_SUCCESS) return status;

        count = 1;
        status = HidP_SetUsages( HidP_Feature, HID_USAGE_PAGE_PID, new_effect->type_coll,
                                 &type, &count, impl->preparsed, impl->feature_report_buf, report_len );
        if (status != HIDP_STATUS_SUCCESS) return status;

        if (!HidD_SetFeature( impl->device, impl->feature_report_buf, report_len )) return DIERR_INPUTLOST;

        status = HidP_InitializeReportForID( HidP_Feature, block_load->id, impl->preparsed,
                                             impl->feature_report_buf, report_len );
        if (status != HIDP_STATUS_SUCCESS) return status;

        if (!HidD_GetFeature( impl->device, impl->feature_report_buf, report_len )) return DIERR_INPUTLOST;

        count = 1;
        status = HidP_GetUsages( HidP_Feature, HID_USAGE_PAGE_PID, block_load->status_coll,
                                 &usage, &count, impl->preparsed, impl->feature_report_buf, report_len );
        if (status != HIDP_STATUS_SUCCESS) return status;

        if (count != 1 || usage == PID_USAGE_BLOCK_LOAD_ERROR) return DIERR_INPUTLOST;
        if (usage == PID_USAGE_BLOCK_LOAD_FULL) return DIERR_DEVICEFULL;

        status = HidP_GetUsageValue( HidP_Feature, HID_USAGE_PAGE_PID, 0, PID_USAGE_EFFECT_BLOCK_INDEX,
                                     index, impl->preparsed, impl->feature_report_buf, report_len );
        if (status != HIDP_STATUS_SUCCESS) return status;
    }

    return DI_OK;
}

static HRESULT pid_effect_create( struct pid_driver *impl, USAGE type, struct pid_effect **out )
{
    ULONG count, report_len = impl->caps.OutputReportByteLength;
    struct pid_effect *effect;
    NTSTATUS status;
    HRESULT hr;

    assert( pid_driver_is_locked( impl ) );
    if (!(effect = calloc( 1, sizeof(*effect) ))) return DIERR_OUTOFMEMORY;
    list_init( &effect->entry );
    effect->type = type;
    if (!(effect->effect_control_buf = calloc( 1, report_len )) ||
        !(effect->effect_update_buf = calloc( 1, report_len )) ||
        !(effect->type_specific_buf = calloc( 1, report_len )) ||
        !(effect->set_envelope_buf = calloc( 1, report_len )))
    {
        pid_effect_destroy( effect );
        return DIERR_OUTOFMEMORY;
    }

    hr = DIERR_DEVICENOTREG;
    status = HidP_InitializeReportForID( HidP_Output, impl->pid_effect_update.id, impl->preparsed,
                                         effect->effect_update_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS) goto failed;

    switch (type)
    {
    case PID_USAGE_ET_SQUARE:
    case PID_USAGE_ET_SINE:
    case PID_USAGE_ET_TRIANGLE:
    case PID_USAGE_ET_SAWTOOTH_UP:
    case PID_USAGE_ET_SAWTOOTH_DOWN:
        status = HidP_InitializeReportForID( HidP_Output, impl->pid_set_periodic.id, impl->preparsed,
                                             effect->type_specific_buf, report_len );
        break;
    case PID_USAGE_ET_SPRING:
    case PID_USAGE_ET_DAMPER:
    case PID_USAGE_ET_INERTIA:
    case PID_USAGE_ET_FRICTION:
        status = HidP_InitializeReportForID( HidP_Output, impl->pid_set_condition.id, impl->preparsed,
                                             effect->type_specific_buf, report_len );
        break;
    case PID_USAGE_ET_CONSTANT_FORCE:
        status = HidP_InitializeReportForID( HidP_Output, impl->pid_set_constant_force.id, impl->preparsed,
                                             effect->type_specific_buf, report_len );
        break;
    case PID_USAGE_ET_RAMP:
        status = HidP_InitializeReportForID( HidP_Output, impl->pid_set_ramp_force.id, impl->preparsed,
                                             effect->type_specific_buf, report_len );
        break;
    case PID_USAGE_ET_CUSTOM_FORCE_DATA:
        /* TODO: custom force data download */
        FIXME( "effect type %#x not implemented!\n", type );
        status = HIDP_STATUS_SUCCESS;
        break;
    default:
        goto failed;
    }
    if (status != HIDP_STATUS_SUCCESS) goto failed;

    switch (type)
    {
    case PID_USAGE_ET_SQUARE:
    case PID_USAGE_ET_SINE:
    case PID_USAGE_ET_TRIANGLE:
    case PID_USAGE_ET_SAWTOOTH_UP:
    case PID_USAGE_ET_SAWTOOTH_DOWN:
    case PID_USAGE_ET_CONSTANT_FORCE:
    case PID_USAGE_ET_RAMP:
        status = HidP_InitializeReportForID( HidP_Output, impl->pid_set_envelope.id, impl->preparsed,
                                             effect->set_envelope_buf, report_len );
        if (status != HIDP_STATUS_SUCCESS) goto failed;
        break;
    }

    count = 1;
    status = HidP_SetUsages( HidP_Output, HID_USAGE_PAGE_PID, impl->pid_effect_update.type_coll,
                             &type, &count, impl->preparsed, effect->effect_update_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS) goto failed;

    if (FAILED(hr = find_next_effect_id( impl, &effect->index, type ))) goto failed;

    if (effect->type_specific_buf[0])
    {
        status = HidP_SetUsageValue( HidP_Output, HID_USAGE_PAGE_PID, 0, PID_USAGE_EFFECT_BLOCK_INDEX,
                                     effect->index, impl->preparsed, effect->type_specific_buf, report_len );
        if (status != HIDP_STATUS_SUCCESS) WARN( "HidP_SetUsageValue returned %#lx\n", status );
    }
    if (effect->set_envelope_buf[0])
    {
        status = HidP_SetUsageValue( HidP_Output, HID_USAGE_PAGE_PID, 0, PID_USAGE_EFFECT_BLOCK_INDEX,
                                     effect->index, impl->preparsed, effect->set_envelope_buf, report_len );
        if (status != HIDP_STATUS_SUCCESS) WARN( "HidP_SetUsageValue returned %#lx\n", status );
    }
    status = HidP_SetUsageValue( HidP_Output, HID_USAGE_PAGE_PID, 0, PID_USAGE_EFFECT_BLOCK_INDEX,
                                 effect->index, impl->preparsed, effect->effect_update_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS)
    {
        hr = status;
        if (!impl->pid_device_pool.device_managed_caps) impl->effect_inuse[effect->index - 1] = FALSE;
        goto failed;
    }

    list_add_tail( &impl->effect_list, &effect->entry );
    *out = effect;
    return DI_OK;

failed:
    pid_effect_destroy( effect );
    return hr;
}

static void convert_directions_to_spherical( const DIEFFECT *in, DIEFFECT *out )
{
    DWORD i, j, direction_flags = DIEFF_CARTESIAN | DIEFF_POLAR | DIEFF_SPHERICAL;
    double tmp;

    switch (in->dwFlags & direction_flags)
    {
    case DIEFF_CARTESIAN:
        for (i = 1; i < in->cAxes; ++i)
        {
            tmp = in->rglDirection[0];
            for (j = 1; j < i; ++j) tmp = sqrt( tmp * tmp + in->rglDirection[j] * in->rglDirection[j] );
            tmp = atan2( in->rglDirection[i], tmp );
            out->rglDirection[i - 1] = tmp * 18000 / M_PI;
            if (out->rglDirection[i - 1] < 0) out->rglDirection[i - 1] += 36000;
        }
        if (in->cAxes) out->rglDirection[in->cAxes - 1] = 0;
        out->cAxes = in->cAxes;
        break;
    case DIEFF_POLAR:
        out->rglDirection[0] = (in->rglDirection[0] % 36000) - 9000;
        if (out->rglDirection[0] < 0) out->rglDirection[0] += 36000;
        for (i = 1; i < in->cAxes; ++i) out->rglDirection[i] = 0;
        out->cAxes = in->cAxes;
        break;
    case DIEFF_SPHERICAL:
        if (!in->cAxes) i = 0;
        else for (i = 0; i < in->cAxes - 1; ++i)
        {
            out->rglDirection[i] = in->rglDirection[i] % 36000;
            if (out->rglDirection[i] < 0) out->rglDirection[i] += 36000;
        }
        out->rglDirection[i] = 0;
        out->cAxes = in->cAxes;
        break;
    }
}

static HRESULT pid_write_type_specific( struct pid_driver *impl, struct pid_effect *effect, const DIEFFECT *params )
{
    struct pid_set_constant_force *set_constant_force = &impl->pid_set_constant_force;
    struct pid_set_ramp_force *set_ramp_force = &impl->pid_set_ramp_force;
    struct pid_set_condition *set_condition = &impl->pid_set_condition;
    struct pid_set_periodic *set_periodic = &impl->pid_set_periodic;
    ULONG report_len = impl->caps.OutputReportByteLength;
    char *report_buf = effect->type_specific_buf;
    const DICONSTANTFORCE *constant_force;
    const DIRAMPFORCE *ramp_force;
    const DICONDITION *condition;
    const DIPERIODIC *periodic;
    HRESULT hr = DI_OK;
    NTSTATUS status;
    DWORD i;

    switch (effect->type)
    {
    case PID_USAGE_ET_SQUARE:
    case PID_USAGE_ET_SINE:
    case PID_USAGE_ET_TRIANGLE:
    case PID_USAGE_ET_SAWTOOTH_UP:
    case PID_USAGE_ET_SAWTOOTH_DOWN:
        if (params->cbTypeSpecificParams != sizeof(DIPERIODIC)) return DIERR_INVALIDPARAM;
        periodic = params->lpvTypeSpecificParams;
        set_parameter_value_clamp( impl, report_buf, set_periodic->magnitude_caps, periodic->dwMagnitude );
        set_parameter_value_us( impl, report_buf, set_periodic->period_caps, periodic->dwPeriod );
        set_parameter_value_clamp( impl, report_buf, set_periodic->phase_caps, periodic->dwPhase );
        set_parameter_value_clamp( impl, report_buf, set_periodic->offset_caps, periodic->lOffset );
        if (!pid_write_report( impl, report_buf, report_len )) hr = DIERR_INPUTLOST;
        break;
    case PID_USAGE_ET_SPRING:
    case PID_USAGE_ET_DAMPER:
    case PID_USAGE_ET_INERTIA:
    case PID_USAGE_ET_FRICTION:
        condition = params->lpvTypeSpecificParams;
        for (i = 0; i < params->cbTypeSpecificParams / sizeof(DICONDITION); ++i)
        {
            status = HidP_SetUsageValue( HidP_Output, HID_USAGE_PAGE_PID, 0, PID_USAGE_PARAMETER_BLOCK_OFFSET,
                                         i, impl->preparsed, report_buf, report_len );
            if (status != HIDP_STATUS_SUCCESS) WARN( "HidP_SetUsageValue %04x:%04x returned %#lx\n",
                                                     HID_USAGE_PAGE_PID, PID_USAGE_PARAMETER_BLOCK_OFFSET, status );
            set_parameter_value_clamp( impl, report_buf, set_condition->center_point_offset_caps,
                                       condition[i].lOffset );
            set_parameter_value_clamp( impl, report_buf, set_condition->positive_coefficient_caps,
                                       condition[i].lPositiveCoefficient );
            set_parameter_value_clamp( impl, report_buf, set_condition->negative_coefficient_caps,
                                       condition[i].lNegativeCoefficient );

            /* testing shows that saturation values are not clamped, any out-of-range values becomes -1 */
            set_parameter_value( impl, report_buf, set_condition->positive_saturation_caps,
                                 condition[i].dwPositiveSaturation );
            set_parameter_value( impl, report_buf, set_condition->negative_saturation_caps,
                                 condition[i].dwNegativeSaturation );

            set_parameter_value_clamp( impl, report_buf, set_condition->dead_band_caps, condition[i].lDeadBand );

            if (!pid_write_report( impl, report_buf, report_len )) hr = DIERR_INPUTLOST;
        }
        break;
    case PID_USAGE_ET_CONSTANT_FORCE:
        if (params->cbTypeSpecificParams != sizeof(DICONSTANTFORCE)) return DIERR_INVALIDPARAM;
        constant_force = params->lpvTypeSpecificParams;
        set_parameter_value_clamp( impl, report_buf, set_constant_force->magnitude_caps, constant_force->lMagnitude );
        if (!pid_write_report( impl, report_buf, report_len )) hr = DIERR_INPUTLOST;
        break;
    case PID_USAGE_ET_RAMP:
        if (params->cbTypeSpecificParams != sizeof(DIRAMPFORCE)) return DIERR_INVALIDPARAM;
        ramp_force = params->lpvTypeSpecificParams;
        set_parameter_value_clamp( impl, report_buf, set_ramp_force->start_caps, ramp_force->lStart );
        set_parameter_value_clamp( impl, report_buf, set_ramp_force->end_caps, ramp_force->lEnd );
        if (!pid_write_report( impl, report_buf, report_len )) hr = DIERR_INPUTLOST;
        break;
    }

    return hr;
}

static HRESULT pid_write_envelope( struct pid_driver *impl, struct pid_effect *effect, const DIENVELOPE *envelope )
{
    struct pid_set_envelope *set_envelope = &impl->pid_set_envelope;
    ULONG report_len = impl->caps.OutputReportByteLength;
    char *report_buf = effect->set_envelope_buf;

    switch (effect->type)
    {
    case PID_USAGE_ET_SQUARE:
    case PID_USAGE_ET_SINE:
    case PID_USAGE_ET_TRIANGLE:
    case PID_USAGE_ET_SAWTOOTH_UP:
    case PID_USAGE_ET_SAWTOOTH_DOWN:
    case PID_USAGE_ET_CONSTANT_FORCE:
    case PID_USAGE_ET_RAMP:
        break;
    default:
        return DI_OK;
    }

    set_parameter_value_clamp( impl, report_buf, set_envelope->attack_level_caps, envelope->dwAttackLevel );
    set_parameter_value_us( impl, report_buf, set_envelope->attack_time_caps, envelope->dwAttackTime );
    set_parameter_value_clamp( impl, report_buf, set_envelope->fade_level_caps, envelope->dwFadeLevel );
    set_parameter_value_us( impl, report_buf, set_envelope->fade_time_caps, envelope->dwFadeTime );

    if (!pid_write_report( impl, report_buf, report_len )) return DIERR_INPUTLOST;
    return DI_OK;
}

static HRESULT pid_write_effect_update( struct pid_driver *impl, struct pid_effect *effect, const DIEFFECT *params )
{
    struct pid_effect_update *effect_update = &impl->pid_effect_update;
    ULONG report_len = impl->caps.OutputReportByteLength;
    char *report_buf = effect->effect_update_buf;
    LONG directions[MAX_PID_AXES] = {0};
    DWORD i, tmp, count, usages, trigger_button;
    BOOL has_x = FALSE, has_y = FALSE;
    DIEFFECT spherical = {0};
    struct hid_value_caps *caps;
    NTSTATUS status;
    USAGE usage;

    set_parameter_value_us( impl, report_buf, effect_update->duration_caps, params->dwDuration );
    set_parameter_value_clamp( impl, report_buf, effect_update->gain_caps, params->dwGain );
    set_parameter_value_us( impl, report_buf, effect_update->sample_period_caps, params->dwSamplePeriod );
    if (params->dwSize == sizeof(DIEFFECT_DX6))
        set_parameter_value_us( impl, report_buf, effect_update->start_delay_caps, params->dwStartDelay );
    set_parameter_value_us( impl, report_buf, effect_update->trigger_repeat_interval_caps,
                            params->dwTriggerRepeatInterval );

    count = 1;
    usage = PID_USAGE_DIRECTION_ENABLE;
    status = HidP_SetUsages( HidP_Output, HID_USAGE_PAGE_PID, 0, &usage, &count, impl->preparsed, report_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS) WARN( "HidP_SetUsages returned %#lx\n", status );

    for (i = 0; i < params->cAxes && i < MAX_PID_AXES; ++i)
    {
        usages = pid_object_usages( impl, params->rgdwAxes[i] );
        if (usages == MAKELONG( HID_USAGE_GENERIC_X, HID_USAGE_PAGE_GENERIC )) has_x = TRUE;
        if (usages == MAKELONG( HID_USAGE_GENERIC_Y, HID_USAGE_PAGE_GENERIC )) has_y = TRUE;
    }

    spherical.rglDirection = directions;
    if (params->cAxes <= MAX_PID_AXES) convert_directions_to_spherical( params, &spherical );

    /* FIXME: as far as the test cases go, directions are only written if
     * either X or Y axes are enabled, maybe need more tests though */
    if (!has_x && !has_y) WARN( "neither X or Y axes are selected, skipping direction\n" );
    else for (i = 0; i < min( effect_update->direction_count, spherical.cAxes ); ++i)
    {
        tmp = directions[i] + (i == 0 ? 9000 : 0);
        caps = effect_update->direction_caps[effect_update->direction_count - i - 1];
        set_parameter_value_angle( impl, report_buf, caps, tmp % 36000 );
    }

    if (params->dwTriggerButton == DIEB_NOTRIGGER) trigger_button = -1;
    else if (!(trigger_button = pid_object_usages( impl, params->dwTriggerButton ))) trigger_button = -1;
    status = HidP_SetUsageValue( HidP_Output, HID_USAGE_PAGE_PID, 0, PID_USAGE_TRIGGER_BUTTON,
                                 trigger_button, impl->preparsed, report_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS) WARN( "HidP_SetUsageValue returned %#lx\n", status );

    if (!pid_write_report( impl, report_buf, report_len )) return DIERR_INPUTLOST;
    return DI_OK;
}

static HRESULT pid_write_effect_operation( struct pid_driver *impl, struct pid_effect *effect, USAGE control,
                                           DWORD iterations )
{
    struct pid_control_report *effect_control = &impl->pid_effect_control;
    ULONG count, report_len = impl->caps.OutputReportByteLength;
    char *report_buf = effect->effect_control_buf;
    NTSTATUS status;

    count = 1;
    status = HidP_InitializeReportForID( HidP_Output, effect_control->id, impl->preparsed, report_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS) return status;
    status = HidP_SetUsageValue( HidP_Output, HID_USAGE_PAGE_PID, 0, PID_USAGE_EFFECT_BLOCK_INDEX,
                                 effect->index, impl->preparsed, report_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS) return status;
    status = HidP_SetUsages( HidP_Output, HID_USAGE_PAGE_PID, effect_control->control_coll,
                             &control, &count, impl->preparsed, report_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS) return status;
    status = HidP_SetUsageValue( HidP_Output, HID_USAGE_PAGE_PID, 0, PID_USAGE_LOOP_COUNT,
                                 iterations, impl->preparsed, report_buf, report_len );
    if (status != HIDP_STATUS_SUCCESS) return status;

    if (!pid_write_report( impl, report_buf, report_len )) return DIERR_INPUTLOST;
    return DI_OK;
}

static HRESULT pid_destroy_effect( struct pid_driver *impl, struct pid_effect *effect )
{
    struct pid_device_pool *device_pool = &impl->pid_device_pool;
    struct pid_block_free *block_free = &impl->pid_block_free;
    ULONG report_len = impl->caps.OutputReportByteLength;
    NTSTATUS status;
    HRESULT hr;

    assert( pid_driver_is_locked( impl ) );
    assert( effect->index );
    hr = pid_write_effect_operation( impl, effect, PID_USAGE_OP_EFFECT_STOP, 0 );
    effect->status &= ~DIEGES_PLAYING;
    if (FAILED(hr)) return hr;

    if (!device_pool->device_managed_caps)
        impl->effect_inuse[effect->index - 1] = FALSE;
    else if (block_free->id)
    {
        status = HidP_InitializeReportForID( HidP_Output, block_free->id, impl->preparsed,
                                             impl->output_report_buf, report_len );
        if (status != HIDP_STATUS_SUCCESS) hr = status;
        else status = HidP_SetUsageValue( HidP_Output, HID_USAGE_PAGE_PID, 0, PID_USAGE_EFFECT_BLOCK_INDEX,
                                          effect->index, impl->preparsed, impl->output_report_buf, report_len );
        if (status != HIDP_STATUS_SUCCESS) hr = status;
        else if (!pid_write_report( impl, impl->output_report_buf, report_len )) hr = DIERR_INPUTLOST;
    }

    pid_effect_destroy( effect );
    return hr;
}

static HRESULT WINAPI pid_driver_QueryInterface( IDirectInputEffectDriver *iface, REFIID iid, void **out )
{
    TRACE( "iface %p, iid %s, out %p\n", iface, debugstr_guid( iid ), out );

    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IDirectInputEffectDriver ))
    {
        IDirectInputEffectDriver_AddRef( iface );
        *out = iface;
        return S_OK;
    }

    WARN( "%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid( iid ) );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI pid_driver_AddRef( IDirectInputEffectDriver *iface )
{
    struct pid_driver *impl = impl_from_IDirectInputEffectDriver( iface );
    ULONG ref = InterlockedIncrement( &impl->ref );
    TRACE( "iface %p, ref %lu.\n", iface, ref );
    assert( ref > 1 );
    return ref;
}

static ULONG WINAPI pid_driver_Release( IDirectInputEffectDriver *iface )
{
    struct pid_driver *impl = impl_from_IDirectInputEffectDriver( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );
    TRACE( "iface %p, ref %lu.\n", iface, ref );
    assert( ref != ~0u );
    if (!ref)
    {
        pid_driver_close( impl );
        if (impl->read_event) CloseHandle( impl->read_event );
        impl->cs.DebugInfo->Spare[0] = 0;
        DeleteCriticalSection( &impl->cs );
        free( impl );
    }
    return ref;
}

static HRESULT WINAPI pid_driver_DeviceID( IDirectInputEffectDriver *iface, DWORD version, DWORD external_id,
                                           DWORD begin, DWORD internal_id, void *info )
{
    struct pid_driver *impl = impl_from_IDirectInputEffectDriver( iface );
    DIHIDFFINITINFO *init_info = info;
    HRESULT hr;

    TRACE( "iface %p, version %#lx, external_id %lu, begin %lu, internal_id %lu, info %p.\n", iface, version,
           external_id, begin, internal_id, info );

    if (!init_info || init_info->dwSize < sizeof(DIHIDFFINITINFO)) return DIERR_DRIVERFIRST + 3;
    if (!init_info->pwszDeviceInterface) return DIERR_DRIVERFIRST + 3;

    EnterCriticalSection( &impl->cs );
    pid_driver_close( impl );
    lstrcpynW( impl->path, init_info->pwszDeviceInterface, ARRAY_SIZE(impl->path) );
    impl->instance = init_info->GuidInstance;
    impl->version = version;
    impl->external_id = external_id;
    if (IsEqualGUID( &impl->instance, &GUID_NULL )) hr = DIERR_DRIVERFIRST + 3;
    else if (FAILED(hr = pid_driver_open( impl ))) pid_driver_close( impl );
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static HRESULT WINAPI pid_driver_GetVersions( IDirectInputEffectDriver *iface, DIDRIVERVERSIONS *versions )
{
    struct pid_driver *impl = impl_from_IDirectInputEffectDriver( iface );

    TRACE( "iface %p, versions %p.\n", iface, versions );

    if (versions->dwSize < sizeof(DIDRIVERVERSIONS)) return E_INVALIDARG;

    EnterCriticalSection( &impl->cs );
    versions->dwSize = sizeof(DIDRIVERVERSIONS);
    versions->dwFirmwareRevision = 0;
    versions->dwHardwareRevision = impl->attrs.VersionNumber;
    versions->dwFFDriverVersion = 1;
    LeaveCriticalSection( &impl->cs );

    return DI_OK;
}

static HRESULT WINAPI pid_driver_Escape( IDirectInputEffectDriver *iface, DWORD id, DWORD effect, DIEFFESCAPE *escape )
{
    TRACE( "iface %p, id %lu, effect %lu, escape %p.\n", iface, id, effect, escape );
    return E_NOTIMPL;
}

static HRESULT WINAPI pid_driver_SetGain( IDirectInputEffectDriver *iface, DWORD id, DWORD gain )
{
    struct pid_driver *impl = impl_from_IDirectInputEffectDriver( iface );
    struct pid_device_gain *report = &impl->pid_device_gain;
    ULONG report_len = impl->caps.OutputReportByteLength;
    HRESULT hr = DI_OK;
    NTSTATUS status;
    LONG value;

    TRACE( "iface %p, id %lu, gain %lu.\n", iface, id, gain );

    EnterCriticalSection( &impl->cs );
    if (impl->device == INVALID_HANDLE_VALUE) hr = DIERR_NOTINITIALIZED;
    else if (report->id && report->device_gain_caps)
    {
        status = HidP_InitializeReportForID( HidP_Output, report->id, impl->preparsed,
                                             impl->output_report_buf, report_len );
        if (status != HIDP_STATUS_SUCCESS) hr = status;
        else
        {
            value = clamp_to_physical_value( gain, report->device_gain_caps );
            value = scale_to_logical_value( value, report->device_gain_caps );
            set_report_value( impl, impl->output_report_buf, report->device_gain_caps, value );
            if (!pid_write_report( impl, impl->output_report_buf, report_len )) hr = DIERR_INPUTLOST;
        }
    }
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static HRESULT WINAPI pid_driver_SendForceFeedbackCommand( IDirectInputEffectDriver *iface, DWORD id, DWORD command )
{
    struct pid_driver *impl = impl_from_IDirectInputEffectDriver( iface );
    struct pid_control_report *report = &impl->pid_device_control;
    ULONG count = 0, report_len = impl->caps.OutputReportByteLength;
    struct pid_effect *effect, *next;
    USAGE usages[6];
    NTSTATUS status;
    HRESULT hr;

    TRACE( "iface %p, id %lu, command %#lx.\n", iface, id, command );

    EnterCriticalSection( &impl->cs );
    if (impl->device == INVALID_HANDLE_VALUE)
    {
        LeaveCriticalSection( &impl->cs );
        return DIERR_NOTINITIALIZED;
    }

    if (command & DISFFC_RESET)
    {
        usages[count++] = PID_USAGE_DC_DEVICE_RESET;
        LIST_FOR_EACH_ENTRY_SAFE( effect, next, &impl->effect_list, struct pid_effect, entry )
            pid_destroy_effect( impl, effect );
        impl->state = DIGFFS_STOPPED;
    }
    if (command & DISFFC_STOPALL)
    {
        impl->state = DIGFFS_STOPPED;
        usages[count++] = PID_USAGE_DC_STOP_ALL_EFFECTS;
    }
    if (command & DISFFC_PAUSE) usages[count++] = PID_USAGE_DC_DEVICE_PAUSE;
    if (command & DISFFC_CONTINUE) usages[count++] = PID_USAGE_DC_DEVICE_CONTINUE;
    if (command & DISFFC_SETACTUATORSON) usages[count++] = PID_USAGE_DC_ENABLE_ACTUATORS;
    if (command & DISFFC_SETACTUATORSOFF) usages[count++] = PID_USAGE_DC_DISABLE_ACTUATORS;

    if (!count) hr = E_NOTIMPL;
    else if ((status = HidP_InitializeReportForID( HidP_Output, report->id, impl->preparsed,
                                                   impl->output_report_buf, report_len )) != HIDP_STATUS_SUCCESS)
        hr = status;
    else if ((status = HidP_SetUsages( HidP_Output, HID_USAGE_PAGE_PID, report->control_coll, usages, &count,
                                       impl->preparsed, impl->output_report_buf, report_len )) != HIDP_STATUS_SUCCESS)
        hr = status;
    else if (!pid_write_report( impl, impl->output_report_buf, report_len )) hr = DIERR_INPUTLOST;
    else hr = DI_OK;
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static HRESULT WINAPI pid_driver_GetForceFeedbackState( IDirectInputEffectDriver *iface, DWORD id, DIDEVICESTATE *state )
{
    struct pid_driver *impl = impl_from_IDirectInputEffectDriver( iface );
    ULONG pool_size = 0, report_len = impl->caps.FeatureReportByteLength;
    NTSTATUS status;
    HRESULT hr;

    TRACE( "iface %p, id %lu, state %p.\n", iface, id, state );

    EnterCriticalSection( &impl->cs );
    if (impl->device == INVALID_HANDLE_VALUE) hr = DIERR_NOTINITIALIZED;
    else if (!pid_get_feature( impl, impl->pid_device_pool.collection, PID_USAGE_SIMULTANEOUS_EFFECTS_MAX ))
        hr = DIERR_DRIVERFIRST + 1;
    else
    {
        status = HidP_GetUsageValue( HidP_Feature, HID_USAGE_PAGE_PID, 0, PID_USAGE_RAM_POOL_SIZE, &pool_size,
                                     impl->preparsed, impl->feature_report_buf, report_len );
        if (status != HIDP_STATUS_SUCCESS) pool_size = 0;

        pid_read_input_reports( impl );
        state->dwState = impl->state;
        if (list_empty( &impl->effect_list ))
        {
            state->dwState |= DIGFFS_EMPTY;
            if (!(state->dwState & DIGFFS_PAUSED)) state->dwState |= DIGFFS_STOPPED;
        }

        if (!pool_size) hr = E_FAIL;
        else
        {
            /* FIXME: the load is not computed from the pool memory the downloaded effects use */
            state->dwLoad = 0;
            hr = DI_OK;
        }
    }
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static HRESULT WINAPI pid_driver_DownloadEffect( IDirectInputEffectDriver *iface, DWORD id, DWORD effect_id,
                                                 DWORD *handle, const DIEFFECT *params, DWORD flags )
{
    struct pid_driver *impl = impl_from_IDirectInputEffectDriver( iface );
    struct pid_effect *effect = NULL;
    HRESULT hr = DI_OK;

    TRACE( "iface %p, id %lu, effect_id %#lx, handle %p, params %p, flags %#lx.\n", iface, id, effect_id, handle,
           params, flags );

    if (!handle || !params) return E_POINTER;
    if (HIWORD(effect_id) != HID_USAGE_PAGE_PID) return DIERR_DEVICENOTREG;
    if (params->dwSize != sizeof(DIEFFECT_DX6) && params->dwSize != sizeof(DIEFFECT_DX5)) return DIERR_INVALIDPARAM;
    if (params->cAxes > MAX_PID_AXES) return DIERR_INVALIDPARAM;

    EnterCriticalSection( &impl->cs );
    if (impl->device == INVALID_HANDLE_VALUE) hr = DIERR_NOTINITIALIZED;
    else if (*handle)
    {
        if (!(effect = pid_find_effect( impl, *handle ))) hr = E_HANDLE;
        else if (effect->type != LOWORD(effect_id)) hr = DIERR_INVALIDPARAM;
    }
    else if (SUCCEEDED(hr = pid_effect_create( impl, LOWORD(effect_id), &effect )))
    {
        *handle = effect->index;
        flags = ~0u;
    }

    if (hr == DI_OK && (flags & DIEP_TYPESPECIFICPARAMS))
    {
        if (!params->lpvTypeSpecificParams) hr = E_POINTER;
        else if (SUCCEEDED(hr = pid_write_type_specific( impl, effect, params ))) flags &= ~DIEP_TYPESPECIFICPARAMS;
    }
    if (hr == DI_OK && (flags & DIEP_ENVELOPE) && params->lpEnvelope)
    {
        if (SUCCEEDED(hr = pid_write_envelope( impl, effect, params->lpEnvelope ))) flags &= ~DIEP_ENVELOPE;
    }
    if (hr == DI_OK && flags) hr = pid_write_effect_update( impl, effect, params );
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static HRESULT WINAPI pid_driver_DestroyEffect( IDirectInputEffectDriver *iface, DWORD id, DWORD handle )
{
    struct pid_driver *impl = impl_from_IDirectInputEffectDriver( iface );
    struct pid_effect *effect;
    HRESULT hr;

    TRACE( "iface %p, id %lu, handle %lu.\n", iface, id, handle );

    EnterCriticalSection( &impl->cs );
    if (!(effect = pid_find_effect( impl, handle ))) hr = E_HANDLE;
    else hr = pid_destroy_effect( impl, effect );
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static HRESULT WINAPI pid_driver_StartEffect( IDirectInputEffectDriver *iface, DWORD id, DWORD handle,
                                              DWORD mode, DWORD count )
{
    struct pid_driver *impl = impl_from_IDirectInputEffectDriver( iface );
    struct pid_effect *effect;
    USAGE control;
    HRESULT hr;

    TRACE( "iface %p, id %lu, handle %lu, mode %#lx, count %lu.\n", iface, id, handle, mode, count );

    if (mode & DIES_SOLO) control = PID_USAGE_OP_EFFECT_START_SOLO;
    else control = PID_USAGE_OP_EFFECT_START;

    EnterCriticalSection( &impl->cs );
    if (!(effect = pid_find_effect( impl, handle ))) hr = E_HANDLE;
    else
    {
        hr = pid_write_effect_operation( impl, effect, control, count );
        if (SUCCEEDED(hr)) effect->status |= DIEGES_PLAYING;
        else effect->status &= ~DIEGES_PLAYING;
    }
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static HRESULT WINAPI pid_driver_StopEffect( IDirectInputEffectDriver *iface, DWORD id, DWORD handle )
{
    struct pid_driver *impl = impl_from_IDirectInputEffectDriver( iface );
    struct pid_effect *effect;
    HRESULT hr;

    TRACE( "iface %p, id %lu, handle %lu.\n", iface, id, handle );

    EnterCriticalSection( &impl->cs );
    if (!(effect = pid_find_effect( impl, handle ))) hr = E_HANDLE;
    else
    {
        hr = pid_write_effect_operation( impl, effect, PID_USAGE_OP_EFFECT_STOP, 0 );
        effect->status &= ~DIEGES_PLAYING;
    }
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static HRESULT WINAPI pid_driver_GetEffectStatus( IDirectInputEffectDriver *iface, DWORD id, DWORD handle,
                                                  DWORD *status )
{
    struct pid_driver *impl = impl_from_IDirectInputEffectDriver( iface );
    struct pid_effect *effect;
    HRESULT hr = DI_OK;

    TRACE( "iface %p, id %lu, handle %lu, status %p.\n", iface, id, handle, status );

    if (!status) return E_POINTER;
    *status = 0;

    EnterCriticalSection( &impl->cs );
    pid_read_input_reports( impl );
    if (!(effect = pid_find_effect( impl, handle ))) hr = E_HANDLE;
    else *status = effect->status;
    LeaveCriticalSection( &impl->cs );

    return hr;
}

static const IDirectInputEffectDriverVtbl pid_driver_vtbl =
{
    pid_driver_QueryInterface,
    pid_driver_AddRef,
    pid_driver_Release,
    pid_driver_DeviceID,
    pid_driver_GetVersions,
    pid_driver_Escape,
    pid_driver_SetGain,
    pid_driver_SendForceFeedbackCommand,
    pid_driver_GetForceFeedbackState,
    pid_driver_DownloadEffect,
    pid_driver_DestroyEffect,
    pid_driver_StartEffect,
    pid_driver_StopEffect,
    pid_driver_GetEffectStatus,
};

static HRESULT pid_driver_create( IUnknown *outer, REFIID iid, void **out )
{
    struct pid_driver *impl;
    HRESULT hr;

    if (outer) return CLASS_E_NOAGGREGATION;
    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IDirectInputEffectDriver_iface.lpVtbl = (IDirectInputEffectDriverVtbl *)&pid_driver_vtbl;
    impl->ref = 1;
    impl->device = INVALID_HANDLE_VALUE;
    impl->read_device = INVALID_HANDLE_VALUE;
    list_init( &impl->effect_list );
    InitializeCriticalSectionEx( &impl->cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO );
    impl->cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": pid_driver.cs");

    if (!(impl->read_event = CreateEventW( NULL, TRUE, FALSE, NULL )))
    {
        IDirectInputEffectDriver_Release( &impl->IDirectInputEffectDriver_iface );
        return E_OUTOFMEMORY;
    }

    hr = IDirectInputEffectDriver_QueryInterface( &impl->IDirectInputEffectDriver_iface, iid, out );
    IDirectInputEffectDriver_Release( &impl->IDirectInputEffectDriver_iface );
    return hr;
}

static HRESULT WINAPI class_factory_QueryInterface( IClassFactory *iface, REFIID iid, void **out )
{
    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IClassFactory ))
    {
        IClassFactory_AddRef( iface );
        *out = iface;
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI class_factory_AddRef( IClassFactory *iface )
{
    return 2;
}

static ULONG WINAPI class_factory_Release( IClassFactory *iface )
{
    return 1;
}

static HRESULT WINAPI class_factory_CreateInstance( IClassFactory *iface, IUnknown *outer, REFIID iid, void **out )
{
    TRACE( "iface %p, outer %p, iid %s, out %p.\n", iface, outer, debugstr_guid( iid ), out );
    *out = NULL;
    return pid_driver_create( outer, iid, out );
}

static HRESULT WINAPI class_factory_LockServer( IClassFactory *iface, BOOL lock )
{
    return S_OK;
}

static const IClassFactoryVtbl class_factory_vtbl =
{
    class_factory_QueryInterface,
    class_factory_AddRef,
    class_factory_Release,
    class_factory_CreateInstance,
    class_factory_LockServer,
};

static IClassFactory class_factory = {(IClassFactoryVtbl *)&class_factory_vtbl};

HRESULT WINAPI DllGetClassObject( REFCLSID clsid, REFIID iid, void **out )
{
    TRACE( "clsid %s, iid %s, out %p.\n", debugstr_guid( clsid ), debugstr_guid( iid ), out );

    *out = NULL;
    if (!IsEqualCLSID( clsid, &IID_IDirectInputPIDDriver )) return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface( &class_factory, iid, out );
}

BOOL WINAPI DllMain( HINSTANCE instance, DWORD reason, void *reserved )
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        pid_instance = instance;
        DisableThreadLibraryCalls( instance );
    }
    return TRUE;
}
