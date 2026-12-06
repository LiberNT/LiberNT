#ifndef _MUPTYPES_H
#define _MUPTYPES_H

//
// Dependencies
//
#include <umtypes.h>

//
// FSCTL sent to MUP for UNC provider registration
//
#define FSCTL_MUP_REGISTER_PROVIDER CTL_CODE(FILE_DEVICE_MULTI_UNC_PROVIDER, 1, METHOD_BUFFERED, FILE_ANY_ACCESS)

//
// Input buffer for FSCTL_MUP_REGISTER_PROVIDER, as FsRtl builds it for every registration routine: the
// redirector name is copied right after the structure. DeviceObject is NULL for FsRtlRegisterUncProvider
// (MUP opens the name and queries it with IOCTL_REDIR_QUERY_PATH); FsRtlRegisterUncProviderEx/Ex2 pass the
// provider's device, which MUP queries with IOCTL_REDIR_QUERY_PATH_EX. Registration points to the caller's
// FSRTL_UNC_PROVIDER_REGISTRATION (version 0x0100, 0x0101 or 0x0200 and later) and is valid only during the call.
//
typedef struct _MUP_PROVIDER_REGISTRATION
{
    UNICODE_STRING RedirectorDeviceName;
    struct _DEVICE_OBJECT *DeviceObject;
    const struct _FSRTL_UNC_PROVIDER_REGISTRATION *Registration;
} MUP_PROVIDER_REGISTRATION, *PMUP_PROVIDER_REGISTRATION;

//
// FSRTL_UNC_PROVIDER_REGISTRATION versions the FsRtl routines build
//
#define MUP_REGISTRATION_VERSION_LEGACY 0x0100  /* FsRtlRegisterUncProvider */
#define MUP_REGISTRATION_VERSION_EX     0x0101  /* FsRtlRegisterUncProviderEx */

#endif // _MUPTYPES_H
