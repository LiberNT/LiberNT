/*
 * PROJECT:     LiberNT DXGI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate factory status notification targets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <winternl.h>

static BOOL dxgi_factory_status_event(HANDLE event)
{
    static const WCHAR event_name[] = L"Event";
    struct
    {
        OBJECT_TYPE_INFORMATION type;
        WCHAR name[ARRAY_SIZE(event_name)];
    } info;
    OBJECT_BASIC_INFORMATION basic;

    if (!event || NtQueryObject(event, ObjectBasicInformation, &basic, sizeof(basic), NULL) < 0
            || !(basic.GrantedAccess & EVENT_MODIFY_STATE))
        return FALSE;
    if (NtQueryObject(event, ObjectTypeInformation, &info, sizeof(info), NULL) < 0)
        return FALSE;

    assert(info.type.TypeName.Length <= info.type.TypeName.MaximumLength);
    assert(!(info.type.TypeName.Length % sizeof(WCHAR)));
    return info.type.TypeName.Length == sizeof(event_name) - sizeof(WCHAR)
            && !memcmp(info.type.TypeName.Buffer, event_name, info.type.TypeName.Length);
}

static BOOL dxgi_factory_status_message(UINT message)
{
    return message <= 0x1ffff;
}
