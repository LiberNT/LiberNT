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

WCHAR *get_full_path(const WCHAR *parent, const WCHAR *path);
#ifdef __REACTOS__
HRESULT Trigger_create(TASK_TRIGGER_TYPE2 type, ITrigger **trigger);
HRESULT taskschd_create_repetition(IRepetitionPattern **pattern);
#endif

HRESULT dispatch_get_typeinfo(REFIID iid, UINT index, ITypeInfo **info);
HRESULT dispatch_get_ids_of_names(REFIID iid, LPOLESTR *names, UINT count, DISPID *dispid);
HRESULT dispatch_invoke(REFIID iid, IDispatch *iface, DISPID dispid, REFIID riid, WORD flags,
                        DISPPARAMS *params, VARIANT *result, EXCEPINFO *excepinfo, UINT *argerr);

#endif /* __WINE_TASKSCHD_PRIVATE_H__ */
