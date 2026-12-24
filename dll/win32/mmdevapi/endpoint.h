/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Audio endpoints, their property stores and their notifications
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* "{0.0.0.00000000}." or "{0.0.1.00000000}.", a GUID in braces and the terminator */
#define ENDPOINT_ID_LENGTH 56

#define ENDPOINTS_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio"

struct endpoint
{
    GUID guid;
    EDataFlow flow;
};

/* An IMMDevice of this library; the device topology reads the endpoint from it */
typedef struct MMDevice
{
    IMMDevice IMMDevice_iface;
    IMMEndpoint IMMEndpoint_iface;
    LONG references;
    GUID devguid;
    EDataFlow flow;
    DWORD state; /* when the object was made; IMMDevice::GetState asks again */
    BOOL calls;
} MMDevice;

struct endpoint_state
{
    struct endpoint endpoint;
    DWORD state;
};

/* endpointkey.c */
void endpoint_format_id(const struct endpoint *endpoint, WCHAR id[ENDPOINT_ID_LENGTH]);
BOOL endpoint_parse_id(const WCHAR *id, struct endpoint *endpoint);
HRESULT endpoint_open_key(const struct endpoint *endpoint, const WCHAR *subkey, REGSAM access, HKEY *key);
HKEY endpoint_create_key(const struct endpoint *endpoint, const WCHAR *subkey);
void endpoint_guid_from_device(EDataFlow flow, const char *id, GUID *guid);
BOOL endpoint_device_guid(EDataFlow flow, DWORD index, GUID *guid);
BOOL endpoint_find_device(const GUID *guid, EDataFlow *flow, DWORD *index);

/* builder.c: which endpoints there are. A refresh asks every device, an update does so only after a device came or went. */
void endpoints_refresh(void);
void endpoints_update(void);
HRESULT endpoints_list(struct endpoint_state **list, UINT *count);
DWORD endpoint_get_state(const struct endpoint *endpoint);
BOOL endpoint_exists(const struct endpoint *endpoint);
BOOL endpoint_get_default(EDataFlow flow, ERole role, struct endpoint *endpoint);

/* devicechanges.c */
struct device_watch;
HRESULT device_watch_open(HANDLE changed, struct device_watch **watch);
void device_watch_close(struct device_watch *watch);

/* propertyvalue.c */
extern const PROPERTYKEY key_description;
extern const PROPERTYKEY key_friendly_name;
extern const PROPERTYKEY key_interface_name;
extern const PROPERTYKEY key_adapter_name;
extern const PROPERTYKEY key_device_path;
HRESULT property_read(HKEY key, const PROPERTYKEY *property, PROPVARIANT *value);
HRESULT property_write(HKEY key, const PROPERTYKEY *property, const PROPVARIANT *value);

/* propertystore.c */
HRESULT endpoint_open_store(const struct endpoint *endpoint, DWORD access, IPropertyStore **store);
HRESULT effects_open_store(const struct endpoint *endpoint, const WCHAR *subkey, const GUID *context, int kind, DWORD access,
                           IPropertyStore **store);

HRESULT effects_store_create(const struct endpoint *endpoint, const PROPVARIANT *context, void **store);
void effects_notify_property(const struct endpoint *endpoint, const GUID *context, int kind, const PROPERTYKEY *property);

/* device.c */
HRESULT device_create(const struct endpoint *endpoint, IMMDevice **device);
void device_set_calls(IMMDevice *device);
HRESULT device_collection_create(EDataFlow flow, DWORD states, IMMDeviceCollection **collection);

/* enumerator.c */
HRESULT enumerator_create(REFIID iid, void **object);
void enumerator_notify_property(const struct endpoint *endpoint, const PROPERTYKEY *property);
