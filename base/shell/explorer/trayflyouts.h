#pragma once

VOID TaskPreview_Show(IN HWND hwndOwner, IN const RECT *prcAnchor,
                      IN const HWND *pahWnd, IN UINT cWindows, IN INT_PTR nGroupId);
VOID TaskPreview_ShowHover(IN HWND hwndOwner, IN const RECT *prcAnchor,
                           IN const HWND *pahWnd, IN UINT cWindows, IN INT_PTR nGroupId);
VOID TaskPreview_Hide(VOID);
BOOL TaskPreview_IsVisibleFor(IN INT_PTR nGroupId);
BOOL TaskPreview_IsHover(VOID);

VOID TrayCalendar_Toggle(IN HWND hwndOwner, IN const RECT *prcAnchor);
BOOL TrayCalendar_IsOpen(VOID);
VOID TrayVolume_Toggle(IN HWND hwndOwner, IN const RECT *prcAnchor);
VOID TrayVolume_SetCachedState(IN int nPercent, IN BOOL bMute);
BOOL TrayVolume_HandleAppCommand(IN UINT uAppCmd);
VOID TrayVolume_StartWatch(VOID);
VOID TrayNetwork_StartPortalWatch(VOID);
VOID TrayBrightness_StartWatch(VOID);
HWND TrayMedia_FindSession(BOOL *pbPlaying);
VOID TrayNetwork_Toggle(IN HWND hwndOwner, IN const RECT *prcAnchor);

#define TRAY_WM_NETREFRESH (WM_APP + 42)

typedef struct _TRAY_NET_ROW
{
    WCHAR szName[128];
    WCHAR szProfile[128];
    GUID ifGuid;
    INT nType;
    INT nSignal;
    INT nAuth;
    INT nCipher;
    BOOL bConnected;
    BOOL bHasProfile;
    BOOL bSecure;
    BOOL bConnectable;
} TRAY_NET_ROW;

UINT TrayNetwork_GetRows(OUT TRAY_NET_ROW *pRows, IN UINT cMax, OUT BOOL *pbWifiOn, OUT INT *pnWlanIfaces);
BOOL TrayNetwork_Refresh(IN HWND hwndNotify, IN BOOL bScan);
BOOL TrayNetwork_NeedsKey(IN const TRAY_NET_ROW *pRow);
BOOL TrayNetwork_IsEnterprise(IN const TRAY_NET_ROW *pRow);
DWORD TrayNetwork_Connect(IN const TRAY_NET_ROW *pRow, IN LPCWSTR pszKey);
DWORD TrayNetwork_Disconnect(IN const TRAY_NET_ROW *pRow);
VOID TrayNetwork_SetWifi(IN BOOL bOn);
BOOL TrayNetwork_GetAirplane(VOID);
VOID TrayNetwork_SetAirplane(IN BOOL bOn);
VOID TrayBluetooth_Toggle(IN HWND hwndOwner, IN const RECT *prcAnchor);

#define TRAY_WM_DEVICESCHANGED (WM_APP + 45)

typedef struct _TRAY_BT_DEVICE
{
    WCHAR szName[248];
    ULONGLONG ullAddress;
    ULONG ulClass;
    BOOL bConnected;
    BOOL bAuthenticated;
} TRAY_BT_DEVICE;

UINT TrayBluetooth_RadioCount(OUT BOOL *pbOn);
BOOL TrayBluetooth_SetRadio(IN HWND hwndNotify, IN BOOL bOn);
UINT TrayBluetooth_GetDevices(OUT TRAY_BT_DEVICE *pDevices, IN UINT cMax);
BOOL TrayBluetooth_SetConnection(IN HWND hwndNotify, IN ULONGLONG ullAddress, IN BOOL bConnect);
ULONGLONG TrayBluetooth_Changing(VOID);
VOID TrayMixer_Open(IN const RECT *prcAnchor);
BOOL TrayAudio_RequestVolume(IN LPCWSTR pszDeviceId, IN INT nPercent, IN INT nMute);
BOOL TrayAudio_RequestPending(VOID);
BOOL TrayAudio_SetDefaultDevice(IN LPCWSTR pszDeviceId, IN BOOL bCapture);
VOID TrayPower_Toggle(IN HWND hwndOwner, IN const RECT *prcAnchor);
INT TrayPower_GetMode(VOID);
BOOL TrayPower_SetMode(IN INT iMode);

VOID TrayNotifications_Add(IN HWND hWndOwner, IN UINT uID, IN LPCWSTR pszApp,
                           IN LPCWSTR pszTitle, IN LPCWSTR pszText, IN HICON hIcon);
UINT TrayNotifications_GetUnread(VOID);
VOID TrayNotifications_SetSink(IN HWND hwndSink);
BOOL TrayNotifications_IsHidden(VOID);

typedef struct _TRAY_NOTIFICATION
{
    HWND hWndOwner;
    UINT uID;
    HICON hIcon;
    SYSTEMTIME stTime;
    WCHAR szApp[128];
    WCHAR szTitle[64];
    WCHAR szText[256];
} TRAY_NOTIFICATION;

UINT TrayNotifications_GetCount(VOID);
BOOL TrayNotifications_GetItem(IN UINT i, OUT TRAY_NOTIFICATION *pItem);
VOID TrayNotifications_Remove(IN UINT i, IN BOOL bActivate);
VOID TrayNotifications_RemoveAll(VOID);
VOID TrayNotifications_MarkRead(VOID);
ULONGLONG TrayNotifications_GetHideUntil(VOID);
VOID TrayNotifications_SetHideUntil(IN ULONGLONG Tick);

VOID TrayOverflow_Toggle(IN HWND hwndOwner, IN const RECT *prcAnchor, IN HWND hwndPager);
BOOL TrayOverflow_IsOpen(VOID);
BOOL TrayOverflow_GetIconRect(IN const struct _TRAYICONLIST *pList, IN HWND hWnd, IN UINT uID, OUT RECT *prcIcon);
VOID TrayOverflow_Refresh(VOID);

VOID TrayQuickSettings_Toggle(IN HWND hwndOwner, IN const RECT *prcAnchor);
BOOL PlasmaTray_Toggle(IN HWND hwndOwner, IN const RECT *prcAnchor);

typedef enum _PLASMA_TRAY_APPLET
{
    PLASMA_TRAY_NOTIFICATIONS,
    PLASMA_TRAY_AUDIO,
    PLASMA_TRAY_BLUETOOTH,
    PLASMA_TRAY_NETWORKS,
    PLASMA_TRAY_POWER,
    PLASMA_TRAY_MEDIA
} PLASMA_TRAY_APPLET;

struct TFYMEDIA
{
    HWND hwndSession;
    BOOL bPlaying;
    BOOL bNoTitle;
    ULONG Status;
    ULONG LengthMs;
    ULONG PositionMs;
    DWORD PositionTick;
    ULONG Shuffle;
    ULONG Repeat;
    ULONG Controls;
    WCHAR szTitle[160];
    WCHAR szArtist[160];
    WCHAR szApp[96];
    HICON hIcon;
};

BOOL TfyMediaQuery(TFYMEDIA *pMedia);
VOID TfyMediaFree(TFYMEDIA *pMedia);

BOOL PlasmaTray_ShowApplet(IN HWND hwndOwner, IN const RECT *prcAnchor, IN PLASMA_TRAY_APPLET Applet);
BOOL PlasmaClock_Toggle(IN const RECT *prcAnchor);
BOOL PlasmaClock_IsOpen(VOID);
VOID PlasmaClock_UpdateDate(const SYSTEMTIME &Now);
VOID PlasmaClock_Destroy(VOID);
BOOL PlasmaTray_IsOpen(VOID);
VOID PlasmaTray_Destroy(VOID);
VOID PlasmaTray_Refresh(VOID);

enum
{
    PLASMA_TOAST_RETIRED = 0,
    PLASMA_TOAST_TIMED_OUT,
    PLASMA_TOAST_CLOSED,
    PLASMA_TOAST_CLICKED
};

typedef VOID (*PFN_PLASMA_TOAST_CLOSED)(PVOID Context, PVOID Key, UINT uReason);

BOOL PlasmaToast_Available(VOID);
BOOL PlasmaToast_Show(IN PFN_PLASMA_TOAST_CLOSED pfnClosed, IN PVOID Context, IN PVOID Key, IN LPCWSTR pszApp,
                      IN HICON hAppIcon, IN LPCWSTR pszTitle, IN LPCWSTR pszText, IN DWORD dwInfoFlags);
BOOL PlasmaToast_Close(IN PVOID Key);
VOID PlasmaToast_DismissAll(VOID);
VOID PlasmaToast_DialogChanged(VOID);
VOID PlasmaToast_Destroy(VOID);
LRESULT PlasmaToast_CopyData(IN HWND hwndTray, IN HWND hwndSender, IN const COPYDATASTRUCT *pData);
BOOL TrayQuickSettings_IsOpen(VOID);

VOID TrayScreenshot_Capture(VOID);

VOID TrayFlyouts_Destroy(VOID);
VOID TrayFlyoutsAux_Destroy(VOID);
