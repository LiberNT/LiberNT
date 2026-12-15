/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private interface between cfgmgr32.dll and the PnP manager's device API device
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef _CMAPI_H_
#define _CMAPI_H_

#define CMAPI_DEVICE_NAME L"\\Device\\DeviceApi\\CMApi"
#define CMAPI_USER_DEVICE_NAME L"\\\\?\\GLOBALROOT\\Device\\DeviceApi\\CMApi"

/* In: CMAPI_INTERFACE_LIST_REQUEST. Out: the symbolic links of the present interfaces of the class, a multi-string.
 * When the output is too small the request fails with STATUS_BUFFER_OVERFLOW and returns the size it needs, in bytes,
 * as one ULONG. */
#define IOCTL_CMAPI_GET_PRESENT_INTERFACES CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)

/* MAX_DEVICE_ID_LEN of cfgmgr32.h, the terminator included */
#define CMAPI_MAX_DEVICE_ID_CHARS 200

/* In: the device instance ID, a terminated string. Out: CMAPI_DEVICE_STATUS.
 * STATUS_NO_SUCH_DEVICE when the PnP manager has no such device. */
#define IOCTL_CMAPI_GET_DEVICE_STATUS CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS)

typedef struct _CMAPI_INTERFACE_LIST_REQUEST
{
    GUID InterfaceClassGuid;
} CMAPI_INTERFACE_LIST_REQUEST, *PCMAPI_INTERFACE_LIST_REQUEST;

typedef struct _CMAPI_DEVICE_STATUS
{
    ULONG Status;
    ULONG Problem;
} CMAPI_DEVICE_STATUS, *PCMAPI_DEVICE_STATUS;

#endif /* _CMAPI_H_ */
