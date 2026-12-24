/*
 * PROJECT:     LiberNT Management Infrastructure
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Helpers shared by the parts of the client
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "mi_private.h"

MI_Type MiTypeFromCim(CIMTYPE Type);
MI_Instance *MiCreateInstance(const MI_Char *ClassName);
void MiValueFree(MI_Type Type, MI_Value *Value);
BOOL MiValueFromVariant(MI_Type Type, VARIANT *Variant, MI_Value *Value);

MI_Char *MiStatusText(HRESULT Status);
MI_Instance *MiCreateClientError(HRESULT Status, MI_Result Result, const MI_Char *Message);
MI_Instance *MiCreateServerError(HRESULT Status, MI_Result Result, const MI_Char *NameSpace, const MI_Char *Call,
                                 const MI_Char *Parameter);

typedef struct _MI_CLASS_CACHE
{
    IWbemServices *Services;
    MI_Uint32 Count;
    MI_Instance *Classes[16];
    MI_Uint32 SchemaCount;
    MI_Class **Schemas;
} MI_CLASS_CACHE;

MI_Instance *MiReadClass(MI_CLASS_CACHE *Cache, const MI_Char *ClassName);
void MiFreeClassCache(MI_CLASS_CACHE *Cache);
HRESULT MiClassFromWbem(MI_CLASS_CACHE *Cache, IWbemClassObject *Object, MI_Class **Result);
HRESULT MiFindClass(MI_CLASS_CACHE *Cache, const MI_Char *Name, MI_Class **Result);
MI_Instance *MiInstanceFromPath(MI_CLASS_CACHE *Cache, const MI_Char *Path, const MI_Char *NameSpace);
MI_Char *MiAssociatorQuery(const MI_Char *Path, const MI_Char *AssocClass, const MI_Char *ResultClass,
                           const MI_Char *Role, const MI_Char *ResultRole);
MI_Char *MiReferenceQuery(const MI_Char *Path, const MI_Char *ResultClass, const MI_Char *Role);
BOOL MiPathHasKey(const MI_Char *RelativePath, const MI_Char *Name);

HRESULT MiInvokeMethod(IWbemServices *Services, const MI_Char *Path, const MI_Char *ClassName, const MI_Char *Method,
                       const MI_Instance *Arguments, MI_Char **Message, IWbemClassObject **Results);

typedef void (*MI_EVENT_DELIVER)(void *Context, IWbemClassObject *Event);
HRESULT MiRunSubscription(IWbemServices *Services, const MI_Char *Dialect, const MI_Char *Query, HANDLE Cancel,
                          MI_EVENT_DELIVER Deliver, void *Context);
