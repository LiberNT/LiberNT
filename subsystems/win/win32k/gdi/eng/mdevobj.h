#ifndef __WIN32K_MDEVOBJ_H
#define __WIN32K_MDEVOBJ_H

/* Type definitions ***********************************************************/

typedef struct _PDEVOBJ *PPDEVOBJ;
struct _GRAPHICS_DEVICE;

typedef struct _MDEVDISPLAY
{
    PPDEVOBJ ppdev;
} MDEVDISPLAY, *PMDEVDISPLAY;

typedef struct _MDEVOBJ
{
    ULONG cDev;
    PPDEVOBJ ppdevGlobal;
    MDEVDISPLAY dev[0];
} MDEVOBJ, *PMDEVOBJ;

/* Globals ********************************************************************/

extern PMDEVOBJ gpmdev; /* FIXME: should be stored in gpDispInfo->pmdev */

/* Function prototypes ********************************************************/

VOID
MDEVOBJ_vEnable(
    _Inout_ PMDEVOBJ pmdev);

BOOL
MDEVOBJ_bDisable(
    _Inout_ PMDEVOBJ pmdev);

/* Create a new MDEV:
 * - pustrDeviceName: name of the device to put in MDEV. If NULL, will put all graphics devices in MDEV
 * - pdm: settings associated to pustrDeviceName. Unused if pustrDeviceName is NULL.
 * Return value: the new MDEV (or NULL in case of error)
 */
PMDEVOBJ
MDEVOBJ_Create(
    _In_opt_ PUNICODE_STRING pustrDeviceName,
    _In_opt_ PDEVMODEW pdm);

BOOL
NTAPI
MDEVOBJ_bNewDisplayMode(
    _In_ PMDEVOBJ pmdev,
    _Inout_ struct _GRAPHICS_DEVICE *pGraphicsDevice,
    _Inout_ PDEVMODEW pdm);

VOID
MDEVOBJ_vDestroy(
    _Inout_ PMDEVOBJ pmdev);

/* Desktop rectangle of a display of an MDEV, from its position and resolution */
VOID
MultiDisplayRect(
    _In_ PPDEVOBJ ppdev,
    _Out_ PRECTL prcl);

/* Monitors of an MDEV; displays duplicated over each other are one */
ULONG
MultiMonitorCount(
    _In_ PMDEVOBJ pmdev);

/* The display of an MDEV at the desktop origin */
PPDEVOBJ
MultiPrimaryDisplay(
    _In_ PMDEVOBJ pmdev);

PPDEVOBJ
MultiScreenDevice(
    _In_ PPDEVOBJ ppdev);

VOID
NTAPI
MultiDetachDisplays(
    _In_ DHPDEV dhpdev);

#endif /* !__WIN32K_MDEVOBJ_H */
