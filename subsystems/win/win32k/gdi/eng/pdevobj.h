#ifndef __WIN32K_PDEVOBJ_H
#define __WIN32K_PDEVOBJ_H

/* PDEVOBJ flags */
enum _PDEVFLAGS
{
    PDEV_DISPLAY             = 0x00000001, /* Display device */
    PDEV_HARDWARE_POINTER    = 0x00000002, /* Supports hardware cursor */
    PDEV_SOFTWARE_POINTER    = 0x00000004,
    PDEV_GOTFONTS            = 0x00000040, /* Has font driver */
    PDEV_PRINTER             = 0x00000080,
    PDEV_ALLOCATEDBRUSHES    = 0x00000100,
    PDEV_HTPAL_IS_DEVPAL     = 0x00000200,
    PDEV_DISABLED            = 0x00000400,
    PDEV_SYNCHRONIZE_ENABLED = 0x00000800,
    PDEV_FONTDRIVER          = 0x00002000, /* Font device */
    PDEV_GAMMARAMP_TABLE     = 0x00004000,
    PDEV_UMPD                = 0x00008000,
    PDEV_SHARED_DEVLOCK      = 0x00010000,
    PDEV_META_DEVICE         = 0x00020000,
    PDEV_DRIVER_PUNTED_CALL  = 0x00040000, /* Driver calls back to GDI engine */
    PDEV_CLONE_DEVICE        = 0x00080000
};

/* Type definitions ***********************************************************/

typedef struct _GDIPOINTER /* should stay private to ENG? No, part of PDEVOBJ aka HDEV aka PDEV. */
{
  /* Private GDI pointer handling information, required for software emulation */
  BOOL     Enabled;
  SIZEL    Size;
  POINTL   HotSpot;
  SURFACE  *psurfColor;
  SURFACE  *psurfMask;
  SURFACE  *psurfSave;
  SURFOBJ  *psoCursorBatch; /* CPU-accessible primary receiving a batched cursor update */
  SURFOBJ  *psoSafetyBatch; /* Primary held until cursor exclusion is restored */
  FLONG    flags;

  /* Public pointer information */
  RECTL    Exclude; /* Required publicly for SPS_ACCEPT_EXCLUDE */
} GDIPOINTER, *PGDIPOINTER;

typedef struct _DEVMODEINFO
{
    struct _DEVMODEINFO *pdmiNext;
    struct _LDEVOBJ *pldev;
    ULONG cbdevmode;
    DEVMODEW adevmode[1];
} DEVMODEINFO, *PDEVMODEINFO;

typedef struct _DEVMODEENTRY
{
    DWORD dwFlags;
    PDEVMODEW pdm;

} DEVMODEENTRY, *PDEVMODEENTRY;

typedef struct _GRAPHICS_DEVICE
{
    WCHAR            szNtDeviceName[CCHDEVICENAME/2];
    WCHAR            szWinDeviceName[CCHDEVICENAME/2];
    struct _GRAPHICS_DEVICE * pNextGraphicsDevice;
    struct _GRAPHICS_DEVICE * pVgaDevice;
    PDEVICE_OBJECT   DeviceObject;
    PDEVICE_OBJECT   PhysDeviceHandle;
    DWORD            hkClassDriverConfig;
    DWORD            StateFlags;                     /* See DISPLAY_DEVICE_* */
    ULONG            cbdevmodeInfo;
    PDEVMODEINFO     pdevmodeInfo;
    ULONG            cDevModes;
    PDEVMODEENTRY    pDevModeList;
    LPWSTR           pDiplayDrivers;
    LPWSTR           pwszDescription;
    DWORD            dwMonCnt;
    PVIDEO_MONITOR_DEVICE pvMonDev;
    PFILE_OBJECT     FileObject;
    DWORD            ProtocolType;
    volatile LONG    lMonitorEvent;
    struct _GRAPHICS_DEVICE * pNextEventDevice;     /* Protected by the lock of the monitor events */
    BOOLEAN          bLeftThisSession;
    BOOLEAN          bRemoved;                       /* Plug and Play removed it; it is freed once nothing uses it */
    BOOLEAN          bSourceOff;                     /* This session switched its source off */
    BOOLEAN          bSourceOnToJoin;                /* Its source went on for a join that is still running */
    BOOLEAN          bSourceLeftOn;                  /* Its driver failed to switch the source off, which the next join tries again */
    BOOLEAN          bEventTried;                    /* Its monitor event was tried before the join that is running */
    BOOLEAN          bMonitorSeen;                   /* It had a monitor when the session last looked for displays that join */
    SIZEL            sizlOwn;                        /* The size it showed before it was duplicated */
    SIZEL            sizlStart;                      /* The mode it first joined the desktop in, or joined in as a new display */
    ULONG            ulStartFrequency;
} GRAPHICS_DEVICE, *PGRAPHICS_DEVICE;

typedef struct _PDEVOBJ
{
    BASEOBJECT                BaseObject;

    struct _PDEVOBJ *         ppdevNext;
    LONG                      cPdevRefs;
    LONG                      cPdevOpenRefs;
    struct _PDEVOBJ *         ppdevParent;
    FLONG                     flFlags;  // flags
//  FLONG                     flAccelerated;
    HSEMAPHORE                hsemDevLock;    /* Device lock. */
    HSEMAPHORE                hsemPointer;    /* Pointer state; acquired after hsemDevLock when both are needed. */
    POINTL                    ptlPointer;
//  SIZEL                     szlPointer;
//  SPRITESTATE               SpriteState;
//  HFONT                     hlfntDefault;
//  HFONT                     hlfntAnsiVariable;
//  HFONT                     hlfntAnsiFixed;
    HSURF                     ahsurf[HS_DDI_MAX];
    PWSTR                     pusPrtDataFileName; // DRIVER_INFO_2->pDataFile
//  PVOID                     pDevHTInfo;
//  RFONT *                   prfntActive;
//  RFONT *                   prfntInactive;
//  ULONG                     cInactive;
//  BYTE                      ajbo[0x5C];
    ULONG                     cDirectDrawDisableLocks;
//  PVOID                     TypeOneInfo;
    PVOID                     pvGammaRamp;    /* Gamma ramp pointer. */
    PVOID                     RemoteTypeOne;
    SIZEL                     szlMetaRes;     /* if PDEV_META_DEVICE */
   // ULONG                     ulHorzRes;
   // ULONG                     ulVertRes;
//  PFN_DrvSetPointerShape    pfnDrvSetPointerShape;
//  PFN_DrvMovePointer        pfnDrvMovePointer;
    PFN_DrvMovePointer        pfnMovePointer;
    PFN_DrvMovePointer        pfnAsyncMovePointer; /* Selected hardware pointer, protected by hsemPointer. */
//  PFN_DrvSynchronize        pfnDrvSynchronize;
//  PFN_DrvSynchronizeSurface pfnDrvSynchronizeSurface;
//  PFN_DrvSetPalette         pfnDrvSetPalette;
//  PFN_DrvNotify             pfnDrvNotify;
//  ULONG                     TagSig;
    struct _LDEVOBJ *         pldev;
    DHPDEV                    dhpdev;         /* DHPDEV for device. */
    struct _PALETTE*          ppalSurf;       /* PEPALOBJ/PPALETTE for this device. */
    DEVINFO                   devinfo;
    GDIINFO                   gdiinfo;
    PSURFACE                  pSurface;       /* SURFACE for this device. */
    HANDLE                    hSpooler;       /* Handle to spooler, if spooler dev driver, DeviceObject if graphics device */
//  PVOID                     pDesktopId;
    PGRAPHICS_DEVICE          pGraphicsDevice;
    POINTL                    ptlOrigion;
    PDEVMODEW                 pdmwDev;        /* Ptr->DEVMODEW.dmSize + dmDriverExtra == alloc size. */
//  DWORD                     Unknown3;
    FLONG                     DxDd_Flags;     /* DxDD active status flags set by CapabilityOverride Registry Key while Create Info DC type */
    DWORD                     dwAccelerationLevel; /* Set by Accelerations.Level (0 - 5) Registry Key while Create Info DC type */
//  PVOID                     WatchDogContext;
//  ULONG                     WatchDogs;
    union
    {
      DRIVER_FUNCTIONS        DriverFunctions;
      DRIVER_FUNCTIONS        pfn;
      PVOID                   apfn[INDEX_LAST];         // B8C 0x0598
    };

    /* ros specific */
    GDIPOINTER    Pointer;
    /* Stuff to keep track of software cursors; win32k gdi part */
    UINT SafetyRemoveLevel; /* at what level was the cursor removed?
                              0 for not removed */
    UINT SafetyRemoveCount;
    BOOL SafetyWrote;
    struct _EDD_DIRECTDRAW_GLOBAL * pEDDgpl;
} PDEVOBJ, *PPDEVOBJ;

/* Function prototypes ********************************************************/

PPDEVOBJ
NTAPI
EngpGetPDEV(
    _In_opt_ PUNICODE_STRING pustrDevice);

FORCEINLINE
VOID
PDEVOBJ_vReference(
    _In_ PPDEVOBJ ppdev)
{
    ASSERT(ppdev);

    /* Fail if the PDEV is being destroyed */
    if (ppdev->cPdevRefs == 0)
    {
        ASSERT(FALSE);
        return;
    }
    ASSERT(ppdev->cPdevRefs > 0);

    InterlockedIncrement(&ppdev->cPdevRefs);
}

VOID
NTAPI
PDEVOBJ_vRelease(
    _Inout_ PPDEVOBJ ppdev);

PSURFACE
NTAPI
PDEVOBJ_pSurface(
    _In_ PPDEVOBJ ppdev);

VOID
NTAPI
PDEVOBJ_vGetDeviceCaps(
    _In_ PPDEVOBJ ppdev,
    _Out_ PDEVCAPS pDevCaps);

CODE_SEG("INIT")
NTSTATUS
NTAPI
InitPDEVImpl(VOID);

PPDEVOBJ
NTAPI
PDEVOBJ_pCreatePrinterPDEV(
    _In_ PUNICODE_STRING pustrDevice,
    _In_ PDEVMODEW pdm,
    _In_opt_ PUNICODE_STRING pustrLogAddr,
    _In_ HANDLE hSpool,
    _In_ BOOL bSurface);

BOOL
NTAPI
PDEVOBJ_bIsUserModePrinterDevice(
    _In_ HDEV hdev);

CODE_SEG("INIT")
NTSTATUS
NTAPI
InitUMPDImpl(VOID);

VOID
NTAPI
FreeUMPDImpl(VOID);

struct _LDEVOBJ *
NTAPI
UMPD_pldevLoad(VOID);

BOOL
NTAPI
UMPD_bCreateContext(
    _In_ PPDEVOBJ ppdev,
    _In_ HANDLE hSpool,
    _In_ PUNICODE_STRING pustrDevice,
    _In_opt_ PUNICODE_STRING pustrLogAddr);

VOID
NTAPI
UMPD_vDeleteContext(
    _In_ PPDEVOBJ ppdev);

BOOL
NTAPI
UMPD_bIsCurrentProcessDevice(
    _In_ PPDEVOBJ ppdev);

VOID
NTAPI
FreePDEVImpl(VOID);

PSIZEL
FASTCALL
PDEVOBJ_sizl(
    _In_ PPDEVOBJ ppdev,
    _Out_ PSIZEL psizl);

VOID
NTAPI
PDEVOBJ_vGetDeviceSize(
    _In_ PPDEVOBJ ppdev,
    _Out_ PSIZEL pszlPixel,
    _Out_ PSIZEL pszlMm);

BOOL
NTAPI
PDEVOBJ_bIsScaled(
    _In_ PPDEVOBJ ppdev);

BOOL
NTAPI
PDEVOBJ_bSwitchMode(
    PPDEVOBJ ppdev,
    PDEVMODEW pdm);

BOOL
NTAPI
PDEVOBJ_bAttachDisplay(
    _Inout_ PMDEVOBJ *ppmdev,
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ PDEVMODEW pdm,
    _Out_ PPDEVOBJ *pppdevDisplay);

BOOL
NTAPI
PDEVOBJ_bDetachDisplay(
    _Inout_ PMDEVOBJ *ppmdev,
    _In_ PPDEVOBJ ppdevDisplay,
    _Out_ PPDEVOBJ *pppdevRemaining);

BOOL
NTAPI
PDEVOBJ_bSwitchMultiDisplayMode(
    _Inout_ PMDEVOBJ pmdev,
    _In_ ULONG cDisplays,
    _In_reads_(cDisplays) PPDEVOBJ *appdevDisplay,
    _In_reads_(cDisplays) PDEVMODEW *apdm);

BOOL
NTAPI
PDEVOBJ_bDynamicModeChange(
    _Inout_ PPDEVOBJ ppdev,
    _Inout_ PPDEVOBJ ppdev2);

VOID
PDEVOBJ_vEnableDisplay(
    _Inout_ PPDEVOBJ ppdev);

BOOL
PDEVOBJ_bDisableDisplay(
    _Inout_ PPDEVOBJ ppdev);

BOOL
NTAPI
PDEVOBJ_bMoveToDisplay(
    _Inout_ PPDEVOBJ ppdev,
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ PDEVMODEW pdm);

BOOL
NTAPI
PDEVOBJ_bReturnToDetachedDisplay(
    _Inout_ PPDEVOBJ ppdev);

extern PPDEVOBJ gppdevDetached;

BOOL
NTAPI
PDEVOBJ_bParkDetachedDisplay(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ PDEVMODEW pdm);

VOID
NTAPI
PDEVOBJ_vReleaseDetachedDisplay(VOID);

PPDEVOBJ
NTAPI
EngpGetDetachedPDEV(VOID);

BOOL
PDEVOBJ_bGraphicsDeviceInUse(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

PPDEVOBJ
PDEVOBJ_Create(
    _In_opt_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_opt_ PDEVMODEW pdm,
    _In_ ULONG dwAccelerationLevel,
    _In_ ULONG ldevtype);

/* Change display settings:
 * - pustrDeviceName: name of the device to change settings. Can be NULL to specify whole display surface
 * - RequestedMode: new parameters for device. Ignored if pstrDeviceName is NULL
 * - pmdevOld: old MDEVOBJ. Can be NULL if we are creating the first one
 * - ppdevNew: MDEVOBJ created by this function, with the new settings
 * - bSearchClosestMode: do we need to search exact requested mode, or a mostly similar one
 * Return value: a DISP_CHANGE_* value
 */
LONG
PDEVOBJ_lChangeDisplaySettings(
    _In_opt_ PUNICODE_STRING pustrDeviceName,
    _In_opt_ PDEVMODEW RequestedMode,
    _In_opt_ PMDEVOBJ pmdevOld,
    _Out_ PMDEVOBJ *ppmdevNew,
    _In_ BOOL bSearchClosestMode);

#endif /* !__WIN32K_PDEVOBJ_H */
