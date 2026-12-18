/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Audio endpoints of the kernel streaming filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* "ks:loopback:", sixteen digits and the terminator */
#define KS_DEVICE_NAME_SIZE 32

/* Looks for endpoints again. An endpoint keeps its index for the life of the process, also when its device is gone. */
void ks_refresh_endpoints(void);
BOOL ks_interfaces_changed(void);

UINT ks_endpoint_count(EDataFlow flow);
BOOL ks_find_endpoint(EDataFlow flow, const char *id, DWORD *index);
BOOL ks_endpoint_id(EDataFlow flow, DWORD index, char *id, size_t size);
DWORD ks_endpoint_state(EDataFlow flow, DWORD index);

/* The caller frees the path: of the filter that streams, which may be absent, or of the filter with the connector */
WCHAR *ks_wave_filter(EDataFlow flow, DWORD index, ULONG *pin);
WCHAR *ks_connector_filter(EDataFlow flow, DWORD index, ULONG *pin);

BOOL ks_endpoint_name(EDataFlow flow, DWORD index, WCHAR *name, UINT length);
BOOL ks_default_format(EDataFlow flow, DWORD index, WAVEFORMATEXTENSIBLE *format);
BOOL ks_supports_format(EDataFlow flow, DWORD index, const WAVEFORMATEX *format);

HANDLE ks_open_filter(const WCHAR *path);
BOOL ks_ioctl(HANDLE object, DWORD code, void *input, DWORD input_size, void *output, DWORD output_size, DWORD *returned);
HRESULT ks_open_pin(EDataFlow flow, DWORD index, const WAVEFORMATEXTENSIBLE *format, HANDLE *pin);
BOOL ks_set_pin_state(HANDLE pin, KSSTATE state);
BOOL ks_pin_position(HANDLE pin, KSAUDIO_POSITION *position);
