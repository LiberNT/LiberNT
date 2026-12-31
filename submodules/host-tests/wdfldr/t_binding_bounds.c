/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check ordered KMDF class and type marker ranges
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include "sdk/lib/drivers/wdf/wdfdriverentry/classbind.c"
#include "sdk/lib/drivers/wdf/wdfdriverentry/inittypes.c"
#include <hostrt.h>

int
main(void)
{
    WDF_CLASS_BIND_INFO Classes[2] = {0};
    WDF_OBJECT_CONTEXT_TYPE_INFO Types[2] = {0};
    const BYTE *Class = (const BYTE *)Classes;
    const BYTE *Type = (const BYTE *)Types;

    Classes[0].Size = sizeof(Classes[0]);
    Types[0].Size = sizeof(Types[0]);
    HOST_CHECK(FxGetNextClassBindInfo(Class, Classes + 1) == Classes);
    HOST_CHECK(FxGetNextClassBindInfo(Class, Classes) == Classes);
    HOST_CHECK(FxGetNextClassBindInfo(Class + sizeof(PVOID), Classes) == NULL);
    HOST_CHECK(FxGetNextClassBindInfo(Class, (PWDF_CLASS_BIND_INFO)(Class + sizeof(PVOID))) == NULL);
    HOST_CHECK(FxGetNextObjectContextTypeInfo(Type, Types + 1) == Types);
    HOST_CHECK(FxGetNextObjectContextTypeInfo(Type, Types) == Types);
    HOST_CHECK(FxGetNextObjectContextTypeInfo(Type + sizeof(PVOID), Types) == NULL);
    HOST_CHECK(FxGetNextObjectContextTypeInfo(Type, (PWDF_OBJECT_CONTEXT_TYPE_INFO)(Type + sizeof(PVOID))) == NULL);
    Classes[0].Size = 0;
    Types[0].Size = 0;
    HOST_CHECK(FxGetNextClassBindInfo(Class, Classes + 1) == Classes + 1);
    HOST_CHECK(FxGetNextObjectContextTypeInfo(Type, Types + 1) == Types + 1);
    return HOST_CHECK_DONE();
}
