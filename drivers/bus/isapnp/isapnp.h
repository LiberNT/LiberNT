/*
 * PROJECT:     ReactOS ISA PnP Bus driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Common header file
 * COPYRIGHT:   Copyright 2010 Cameron Gutman <cameron.gutman@reactos.org>
 *              Copyright 2020 Hervé Poussineau <hpoussin@reactos.org>
 */

#ifndef _ISAPNP_PCH_
#define _ISAPNP_PCH_

#include <ntddk.h>
#include <section_attribs.h>

#include <initguid.h>
#include <wdmguid.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TAG_ISAPNP 'pasI'

typedef struct _ISAPNP_FDO_EXTENSION
{
    PDEVICE_OBJECT Self;
    PDEVICE_OBJECT Ldo;
    PDEVICE_OBJECT Pdo;
} ISAPNP_FDO_EXTENSION, *PISAPNP_FDO_EXTENSION;

CODE_SEG("INIT")
DRIVER_INITIALIZE DriverEntry;

/* interface.c */
CODE_SEG("PAGE")
NTSTATUS
IsaFdoQueryInterface(
    _In_ PISAPNP_FDO_EXTENSION FdoExt,
    _In_ PIO_STACK_LOCATION IrpSp);

#ifdef __cplusplus
}
#endif

#endif /* _ISAPNP_PCH_ */
