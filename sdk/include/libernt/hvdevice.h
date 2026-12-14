/*
 * PROJECT:     LiberNT Headers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interface between winhvplatform.dll and the hypervisor of the kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define HV_DEVICE_NAME L"\\Device\\LntHypervisor"

#define HV_CONTROL_CODE(Function) CTL_CODE(FILE_DEVICE_UNKNOWN, 0x900 + (Function), METHOD_NEITHER, FILE_ANY_ACCESS)

#define IOCTL_HV_GET_CAPABILITY HV_CONTROL_CODE(0)
#define IOCTL_HV_GET_PROPERTY HV_CONTROL_CODE(1)
#define IOCTL_HV_SET_PROPERTY HV_CONTROL_CODE(2)
#define IOCTL_HV_SETUP HV_CONTROL_CODE(3)
#define IOCTL_HV_MAP_GPA HV_CONTROL_CODE(4)
#define IOCTL_HV_UNMAP_GPA HV_CONTROL_CODE(5)
#define IOCTL_HV_CREATE_VP HV_CONTROL_CODE(6)
#define IOCTL_HV_DELETE_VP HV_CONTROL_CODE(7)
#define IOCTL_HV_RUN_VP HV_CONTROL_CODE(8)
#define IOCTL_HV_CANCEL_VP HV_CONTROL_CODE(9)
#define IOCTL_HV_GET_REGISTERS HV_CONTROL_CODE(10)
#define IOCTL_HV_SET_REGISTERS HV_CONTROL_CODE(11)
#define IOCTL_HV_REQUEST_INTERRUPT HV_CONTROL_CODE(12)
#define IOCTL_HV_TRANSLATE_GVA HV_CONTROL_CODE(13)
#define IOCTL_HV_GET_STATE HV_CONTROL_CODE(14)
#define IOCTL_HV_SET_STATE HV_CONTROL_CODE(15)
#define IOCTL_HV_GET_CPUID HV_CONTROL_CODE(16)
#define IOCTL_HV_RESET HV_CONTROL_CODE(17)
#define IOCTL_HV_SUSPEND_TIME HV_CONTROL_CODE(18)
#define IOCTL_HV_RESUME_TIME HV_CONTROL_CODE(19)
#define IOCTL_HV_PCI_CREATE HV_CONTROL_CODE(32)
#define IOCTL_HV_PCI_DELETE HV_CONTROL_CODE(33)
#define IOCTL_HV_PCI_QUERY HV_CONTROL_CODE(34)
#define IOCTL_HV_PCI_MAP_VIEWS HV_CONTROL_CODE(35)
#define IOCTL_HV_PCI_UNMAP_VIEWS HV_CONTROL_CODE(36)
#define IOCTL_HV_PCI_READ HV_CONTROL_CODE(37)
#define IOCTL_HV_PCI_WRITE HV_CONTROL_CODE(38)
#define IOCTL_HV_PCI_MAP_INTERRUPT HV_CONTROL_CODE(39)
#define IOCTL_HV_PCI_UNMAP_INTERRUPT HV_CONTROL_CODE(40)
#define IOCTL_HV_PCI_RETARGET_INTERRUPT HV_CONTROL_CODE(41)
#define IOCTL_HV_PCI_RAISE_INTERRUPT HV_CONTROL_CODE(42)

/* Code of a capability, of a partition property or of a kind of state; the data is in the other buffer */
typedef struct _HV_ITEM
{
    ULONG Code;
    ULONG Index;
    ULONG64 Buffer;
    ULONG Length;
    ULONG Reserved;
} HV_ITEM, *PHV_ITEM;

typedef struct _HV_GPA_REQUEST
{
    ULONG64 Address;
    ULONG64 Gpa;
    ULONG64 Size;
    ULONG Flags;
    ULONG Reserved;
} HV_GPA_REQUEST, *PHV_GPA_REQUEST;

typedef struct _HV_REGISTER_REQUEST
{
    ULONG Index;
    ULONG Count;
    ULONG64 Names;
    ULONG64 Values;
} HV_REGISTER_REQUEST, *PHV_REGISTER_REQUEST;

typedef struct _HV_TRANSLATE_REQUEST
{
    ULONG Index;
    ULONG Flags;
    ULONG64 Gva;
} HV_TRANSLATE_REQUEST, *PHV_TRANSLATE_REQUEST;

typedef struct _HV_TRANSLATE_RESULT
{
    ULONG ResultCode;
    ULONG Reserved;
    ULONG64 Gpa;
} HV_TRANSLATE_RESULT, *PHV_TRANSLATE_RESULT;

typedef struct _HV_CPUID_REQUEST
{
    ULONG Index;
    ULONG Function;
    ULONG SubFunction;
    ULONG Reserved;
} HV_CPUID_REQUEST, *PHV_CPUID_REQUEST;

#define HV_PCI_REQUEST_VIEWS 16

/* Used in both directions */
typedef struct _HV_PCI_REQUEST
{
    ULONG64 DeviceId;
    union
    {
        struct
        {
            ULONG64 Resource;
            ULONG64 Event;
            ULONG Flags;
            ULONG Reserved;
        } Create;
        struct
        {
            LONG Location;
            ULONG Length;
            ULONG64 Offset;
            ULONG64 Data;
        } Register;
        struct
        {
            ULONG Index;
            ULONG Count;
            ULONG Vector;
            ULONG Flags;
            ULONG64 Processors;
            ULONG64 Address;
            ULONG Data;
            ULONG Reserved;
        } Interrupt;
        struct
        {
            ULONG Code;
            ULONG Reserved;
            union
            {
                WHV_VPCI_HARDWARE_IDS Ids;
                WHV_VPCI_PROBED_BARS Bars;
            } Value;
        } Property;
        struct
        {
            ULONG Count;
            ULONG Reserved;
            WHV_VPCI_MMIO_MAPPING Mapping[HV_PCI_REQUEST_VIEWS];
        } Views;
    };
} HV_PCI_REQUEST, *PHV_PCI_REQUEST;
