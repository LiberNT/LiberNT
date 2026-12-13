
#include <stdio.h>
#include <tchar.h>

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H

#define COBJMACROS

#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <winnls.h>
#include <wincon.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlobj_undoc.h>
#include <shlwapi.h>
#include <shlguid_undoc.h>
#include <strsafe.h>
#include <browseui_undoc.h>

#include <atlbase.h>
#include <atlcom.h>
#include <atlwin.h>
#include <undocshell.h>

#include <shellutils.h>
#include "CChangeNotifyServer.h"
#include "../shresdef.h"

#include <wine/debug.h>

extern "C"
{
extern HINSTANCE shell32_hInstance;
}

typedef struct _DESKTOP_VOLUMES *PDESKTOP_VOLUMES;

PDESKTOP_VOLUMES
DesktopVolumesStart(
    _In_ HWND Window);

VOID
DesktopVolumesStop(
    _In_opt_ PDESKTOP_VOLUMES Volumes);

BOOL
DesktopVolumeInterfaceChange(
    _In_opt_ PDESKTOP_VOLUMES Volumes,
    _In_ WPARAM Event,
    _In_ const struct _DEV_BROADCAST_HDR *Header);

LRESULT
DesktopVolumeChange(
    _In_ WPARAM Event,
    _In_ const struct _DEV_BROADCAST_VOLUME *Volume,
    _Inout_ PDWORD KnownDrives);
