/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The raw input manager contract: input readers, observers, device properties and injection devices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifndef _RIM_EXT_H_
#define _RIM_EXT_H_

#ifdef __cplusplus
extern "C" {
#endif

#define RIM_INPUT_TYPE_MOUSE    0x00000001
#define RIM_INPUT_TYPE_KEYBOARD 0x00000002
#define RIM_INPUT_TYPE_HID_PEN  0x00000004
#define RIM_INPUT_TYPE_HID_PTP  0x00000008
#define RIM_INPUT_TYPE_HID_TCH  0x00000010
#define RIM_INPUT_TYPE_HID_GEN  0x00000020
#define RIM_INPUT_TYPE_HID      (RIM_INPUT_TYPE_HID_PEN | RIM_INPUT_TYPE_HID_PTP | RIM_INPUT_TYPE_HID_TCH)
#define RIM_INPUT_TYPE_ALL      (RIM_INPUT_TYPE_MOUSE | RIM_INPUT_TYPE_KEYBOARD | RIM_INPUT_TYPE_HID | RIM_INPUT_TYPE_HID_GEN)

typedef struct _RIM_USAGE_ANDPAGE
{
    USHORT Usage;
    USHORT UsagePage;
} RIM_USAGE_AND_PAGE, *PRIM_USAGE_AND_PAGE;

#define RIM_DEVICE_CREATED      1
#define RIM_DEVICE_OPENED       2
#define RIM_DEVICE_CLOSED       3
#define RIM_DEVICE_DESTROYED    4
#define RIM_DEVICE_RESET        5
#define RIM_DEVICE_QUERY_REMOVE 6

typedef BOOL (CALLBACK *RIMDEVCHANGECALLBACKPROC)(HANDLE hRim, HANDLE hRimDev, DWORD dwDeviceIdentity, DWORD dwCode,
                                                  DWORD dwDeviceType, DWORD dwRimInputType, USHORT usage,
                                                  USHORT usagePage, PVOID pvContext);

typedef struct tagRIMDEVCHANGECALLBACK
{
    HANDLE hRim;
    HANDLE hRimDev;
    DWORD dwCode;
    DWORD dwDeviceType;
    DWORD dwRimInputType;
    USHORT usage;
    USHORT usagePage;
    PVOID pContext;
} RIMDEVCHANGECALLBACK;

#define RIMOBSERVERFLAGS_NONE           0x0000
#define RIMOBSERVERFLAGS_OBSERVE_INPUT  0x0001
#define RIMOBSERVERFLAGS_SUPPRESS_INPUT 0x0002

typedef enum tagRIMOBSERVERMESSAGETYPE
{
    RIMMSG_DATA,
    RIMMSG_ERR,
    RIMMSG_MAX = RIMMSG_ERR
} RIMOBSERVERMESSAGETYPE, *PRIMOBSERVERMESSAGETYPE;

typedef enum tagRIMOBSERVERERRORCODE
{
    RIMERR_BUFFER_TOO_SMALL,
    RIMERR_INPUT_INTERCEPTED,
    RIMERR_DROPPED_INPUT,
    RIMERR_MAX = RIMERR_DROPPED_INPUT
} RIMOBSERVERERRORCODE, *PRIMOBSERVERERRORCODE;

typedef struct tagRIMOBSERVERMESSAGE
{
    RIMOBSERVERMESSAGETYPE type;
    union
    {
        struct
        {
            HANDLE hRimDev;
            IO_STATUS_BLOCK iosb;
            DWORD dwInputType;
            PVOID pInputData;
        } data;
        struct
        {
            RIMOBSERVERERRORCODE code;
            DWORD dwInformation;
        } err;
    } DUMMYUNIONNAME;
} RIMOBSERVERMESSAGE, *PRIMOBSERVERMESSAGE;

typedef struct _RIM_KEYBOARD_TYPEMATIC_PARAMETERS
{
    USHORT UnitId;
    USHORT Rate;
    USHORT Delay;
} RIM_KEYBOARD_TYPEMATIC_PARAMETERS, *PRIM_KEYBOARD_TYPEMATIC_PARAMETERS;

typedef struct _RIM_KEYBOARD_ID
{
    UCHAR Type;
    UCHAR Subtype;
} RIM_KEYBOARD_ID, *PRIM_KEYBOARD_ID;

typedef struct _RIM_KEYBOARD_ATTRIBUTES
{
    RIM_KEYBOARD_ID KeyboardIdentifier;
    USHORT KeyboardMode;
    USHORT NumberOfFunctionKeys;
    USHORT NumberOfIndicators;
    USHORT NumberOfKeysTotal;
    ULONG InputDataQueueLength;
    RIM_KEYBOARD_TYPEMATIC_PARAMETERS KeyRepeatMinimum;
    RIM_KEYBOARD_TYPEMATIC_PARAMETERS KeyRepeatMaximum;
} RIM_KEYBOARD_ATTRIBUTES, *PRIM_KEYBOARD_ATTRIBUTES;

typedef struct _RIM_MOUSE_ATTRIBUTES
{
    USHORT MouseIdentifier;
    USHORT NumberOfButtons;
    USHORT SampleRate;
    ULONG InputDataQueueLength;
} RIM_MOUSE_ATTRIBUTES, *PRIM_MOUSE_ATTRIBUTES;

typedef struct _RIM_HID_ATTRIBUTES
{
    USHORT VendorID;
    USHORT ProductID;
    USHORT VersionNumber;
    LUID AdapterLuid;
    DWORD VidPnTargetId;
} RIM_HID_ATTRIBUTES, *PRIM_HID_ATTRIBUTES;

typedef struct _RIM_POINTER_ATTRIBUTES
{
    HANDLE PointerDevice;
} RIM_POINTER_ATTRIBUTES, *PRIM_POINTER_ATTRIBUTES;

typedef struct _RIM_DEVICE_ATTRIBUTES
{
    BOOLEAN IsInjectionDevice;
} RIM_DEVICE_ATTRIBUTES, *PRIM_DEVICE_ATTRIBUTES;

#define RIM_DEVICE_PROP_KEYBOARD          1
#define RIM_DEVICE_PROP_MOUSE             2
#define RIM_DEVICE_PROP_HID               3
#define RIM_DEVICE_PROP_PNP_INSTANCE_PATH 4
#define RIM_DEVICE_PROP_POINTER           5
#define RIM_DEVICE_PROP_DEVICE            6

typedef struct _RIM_PNP_INSTANCE_PATH
{
    ULONG cbBufferSize;
    LPVOID pData;
} RIM_PNP_INSTANCE_PATH;

typedef struct RIM_DEVICE_PROPERTIES
{
    DWORD dwDevicePropType;
    union
    {
        RIM_KEYBOARD_ATTRIBUTES keyboard;
        RIM_MOUSE_ATTRIBUTES mouse;
        RIM_HID_ATTRIBUTES hid;
        RIM_PNP_INSTANCE_PATH pnpInstancePath;
        RIM_POINTER_ATTRIBUTES pointer;
        RIM_DEVICE_ATTRIBUTES device;
    } DUMMYUNIONNAME;
} RIMDEVICEPROPERTIES, *PRIMDEVICEPROPERTIES;

typedef struct _RIMIDE_GENERIC_HID_DEVICE_PROPERTIES
{
    USHORT VendorID;
    USHORT ProductID;
    USHORT VersionNumber;
    GUID ContainerID;
    HANDLE DeviceParent;
    PUCHAR ReportDescriptor;
    USHORT ReportDescriptorLength;
    PUCHAR FeatureReport;
    USHORT FeatureReportLength;
} RIMIDE_GENERIC_HID_DEVICE_PROPERTIES, *PRIMIDE_GENERIC_HID_DEVICE_PROPERTIES;

WINUSERAPI NTSTATUS WINAPI RIMRegisterForInput(DWORD dwInputType, PUNICODE_STRING pusDeviceName, DWORD cRimUsages,
                                               RIM_USAGE_AND_PAGE *pRimUsages, HANDLE hPnpNotificationEvent,
                                               HANDLE hTimer, PVOID pContext,
                                               RIMDEVCHANGECALLBACKPROC pfnRimDevChangeCbProc, PHANDLE phRimHandle);
WINUSERAPI NTSTATUS WINAPI RIMRegisterForInputEx(DWORD dwInputType, PUNICODE_STRING pusDeviceName, DWORD cRimUsages,
                                                 RIM_USAGE_AND_PAGE *pRimUsages, HANDLE hPnpNotificationEvent,
                                                 HANDLE hTimer, HANDLE hAsyncPnpWorkNotificationSemaphore,
                                                 PVOID pContext, RIMDEVCHANGECALLBACKPROC pfnRimDevChangeCbProc,
                                                 PHANDLE phRimHandle);
WINUSERAPI NTSTATUS WINAPI RIMReadInput(HANDLE hRimHandle, PVOID *ppBuffer, ULONG ulLengthToRead,
                                        HANDLE hReadCompletionEvent, PHANDLE phRimDevice, PDWORD pdwInputTypeRead,
                                        PIO_STATUS_BLOCK pioSb);
WINUSERAPI NTSTATUS WINAPI RIMAddInputObserver(PVOID pBuffer, DWORD dwBufferSize, HANDLE hInputReadyEvent,
                                               DWORD dwInputType, DWORD dwUsagePage, DWORD dwUsage, DWORD dwFlags,
                                               PHANDLE phInputObserver);
WINUSERAPI NTSTATUS WINAPI RIMUpdateInputObserverRegistration(HANDLE hInputObserver, DWORD dwFlags, PVOID pBuffer,
                                                              DWORD dwBufferSize);
WINUSERAPI NTSTATUS WINAPI RIMRemoveInputObserver(HANDLE hInputObserver);
WINUSERAPI NTSTATUS WINAPI RIMObserveNextInput(HANDLE hInputObserver);
WINUSERAPI NTSTATUS WINAPI RIMGetDevicePreparsedDataLockfree(HANDLE hRimDev, PVOID pBuffer, PDWORD pdwBufferSize);
WINUSERAPI NTSTATUS WINAPI RIMGetDevicePreparsedData(HANDLE hRimHandle, HANDLE hRimDev, PVOID pBuffer,
                                                     PDWORD pdwBufferSize);
WINUSERAPI NTSTATUS WINAPI RIMGetDevicePropertiesLockfree(HANDLE hRimDev, PRIMDEVICEPROPERTIES pRimDevProps);
WINUSERAPI NTSTATUS WINAPI RIMGetDeviceProperties(HANDLE hRimHandle, HANDLE hRimDev,
                                                  PRIMDEVICEPROPERTIES pRimDevProps);
WINUSERAPI VOID WINAPI RIMFreeInputBuffer(HANDLE hRimHandle, PVOID pvInputBuffer);
WINUSERAPI NTSTATUS WINAPI RIMOnPnpNotification(HANDLE hRimHandle);
WINUSERAPI NTSTATUS WINAPI RIMOnAsyncPnpWorkNotification(HANDLE hRimHandle);
WINUSERAPI NTSTATUS WINAPI RIMUnregisterForInput(HANDLE hRimHandle);
WINUSERAPI NTSTATUS WINAPI RIMSetExtendedDeviceProperty(HANDLE hRimDev, PVOID pProperty, DWORD dwPropSize);
WINUSERAPI NTSTATUS WINAPI RIMQueryDevicePath(PUNICODE_STRING pusDevicePath, PHANDLE phRimDev);

WINUSERAPI BOOL WINAPI InitializeInputDeviceInjection(USHORT page, USHORT caUsage, CONST PUSAGE_PROPERTIES usages,
                                                      ULONG cUsages, HMONITOR monitor, DWORD visualMode,
                                                      HANDLE *device);
WINUSERAPI BOOL WINAPI InitializePointerDeviceInjection(POINTER_INPUT_TYPE type, ULONG contactCount, HMONITOR monitor,
                                                        DWORD visualMode, HANDLE *device);
WINUSERAPI BOOL WINAPI InitializePointerDeviceInjectionEx(POINTER_INPUT_TYPE type, ULONG contactCount,
                                                          HMONITOR monitor, DWORD visualMode, DWORD workspaceId,
                                                          HANDLE *device);
WINUSERAPI BOOL WINAPI RemoveInjectionDevice(HANDLE hDevice);
WINUSERAPI BOOL WINAPI SetFeatureReportResponse(HANDLE device, CONST PINPUT_INJECTION_VALUE values, UINT32 count);
WINUSERAPI BOOL WINAPI InjectDeviceInput(HANDLE device, CONST PINPUT_INJECTION_VALUE values, UINT32 count);
WINUSERAPI BOOL WINAPI InjectMouseInput(CONST PMOUSEINPUT pMouseInput, UINT32 count);
WINUSERAPI BOOL WINAPI InjectKeyboardInput(CONST PKEYBDINPUT pKeyboardInput, UINT32 count);
WINUSERAPI BOOL WINAPI InjectPointerInput(HANDLE device, CONST POINTER_TYPE_INFO *pointerInfo, UINT32 count);
WINUSERAPI BOOL WINAPI InitializeGenericHidInjection(PRIMIDE_GENERIC_HID_DEVICE_PROPERTIES pDeviceProperties,
                                                     HANDLE *phDevice);
WINUSERAPI BOOL WINAPI InjectGenericHidInput(HANDLE hDevice, CONST PUCHAR pInputReport, ULONG ulInputReportLength);

#ifdef __cplusplus
}
#endif

#endif /* _RIM_EXT_H_ */
