/*
 * Copyright 2013 Dmitry Timoshkov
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

#ifndef __WINE_TASKSCHD_PRIVATE_H__
#define __WINE_TASKSCHD_PRIVATE_H__

HRESULT TaskService_create(void **obj);
HRESULT TaskDefinition_create(ITaskDefinition **obj);
HRESULT TaskFolder_create(const WCHAR *parent, const WCHAR *path, ITaskFolder **obj, BOOL create);
HRESULT TaskFolderCollection_create(const WCHAR *path, ITaskFolderCollection **obj);
HRESULT RegisteredTask_create(const WCHAR *path, const WCHAR *name, ITaskDefinition *definition, LONG flags,
                              TASK_LOGON_TYPE logon, IRegisteredTask **obj, BOOL create);
HRESULT RegisteredTaskCollection_create(const WCHAR *path, IRegisteredTaskCollection **obj);
HRESULT RunningTask_create(const WCHAR *path, const GUID *guid, IRunningTask **obj);

#ifdef __LIBERNT__
HRESULT get_optional_string(const VARIANT *value, BSTR *text);

#define ALL_DAYS_OF_WEEK 0x7f
#define ALL_MONTHS 0xfff
#define ALL_WEEKS 0xf
#define LAST_WEEK 0x10

typedef struct
{
    ITrigger ITrigger_iface;
    LONG ref;
    TASK_TRIGGER_TYPE2 type;
    const IID *iid;
    WCHAR *id;
    WCHAR *execution_time_limit;
    WCHAR *start_boundary;
    WCHAR *end_boundary;
    WCHAR *delay;
    WCHAR *user_id;
    WCHAR *subscription;
    IRepetitionPattern *repetition;
    ITaskNamedValueCollection *queries;
    LONG days_of_month;
    TASK_SESSION_STATE_CHANGE_TYPE state_change;
    short days_of_week;
    short weeks_of_month;
    short months;
    short interval;
    VARIANT_BOOL run_on_last;
    VARIANT_BOOL enabled;
} task_trigger;

static inline task_trigger *impl_from_ITrigger(ITrigger *iface)
{
    return CONTAINING_RECORD(iface, task_trigger, ITrigger_iface);
}

HRESULT Trigger_create(TASK_TRIGGER_TYPE2 type, ITrigger **out);
void trigger_set_type(task_trigger *trigger, TASK_TRIGGER_TYPE2 type);
HRESULT RepetitionPattern_create(IRepetitionPattern **out);
HRESULT NamedValueCollection_create(ITaskNamedValueCollection **out);
HRESULT named_values_insert(ITaskNamedValueCollection *iface, const WCHAR *name, const WCHAR *value);

HRESULT task_get_string(const WCHAR *value, BSTR *str);
HRESULT task_put_string(WCHAR **value, const WCHAR *str);
HRESULT task_get_account(const WCHAR *value, BSTR *str);

HRESULT dispatch_new_enum(IDispatch *const *items, ULONG count, IUnknown **penum);
HRESULT dispatch_get_type_info_count(UINT *count);
HRESULT dispatch_get_type_info(REFIID type, UINT index, ITypeInfo **info);
HRESULT dispatch_get_ids_of_names(REFIID type, LPOLESTR *names, UINT count, DISPID *ids);
HRESULT dispatch_invoke(void *object, REFIID type, DISPID id, WORD flags, DISPPARAMS *params, VARIANT *result,
                        EXCEPINFO *exception, UINT *bad_argument);
#endif

WCHAR *get_full_path(const WCHAR *parent, const WCHAR *path);

#endif /* __WINE_TASKSCHD_PRIVATE_H__ */
