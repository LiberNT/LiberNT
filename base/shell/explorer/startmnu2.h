#pragma once

enum SM2RCMD
{
    SM2C_PROFILE,
    SM2C_DOCUMENTS,
    SM2C_PICTURES,
    SM2C_MUSIC,
    SM2C_GAMES,
    SM2C_COMPUTER,
    SM2C_CONTROL,
    SM2C_PRINTERS,
#ifdef REMOTE_ASSISTANCE
    SM2C_ASSIST,
#endif
    SM2C_RUN,
    SM2C_GAP
};

struct SM2ITEM
{
    CStringW szName;
    CStringW szPath;
    CStringW szTargetPath;
    ULONGLONG Created;
    ULONGLONG Written;
    BOOL bFolder;
    BOOL bExpanded;
    HICON hSmallIcon;
    HICON hLargeIcon;
    HICON hTileIcon;
    BOOL bSmallTried;
    BOOL bTargetTried;
    CAtlArray<SM2ITEM*> Children;

    SM2ITEM() : Created(0), Written(0), bFolder(FALSE), bExpanded(FALSE), hSmallIcon(NULL), hLargeIcon(NULL),
                hTileIcon(NULL), bSmallTried(FALSE), bTargetTried(FALSE) {}

    ~SM2ITEM()
    {
        Clear();
    }

    VOID Clear()
    {
        for (SIZE_T i = 0; i < Children.GetCount(); i++)
            delete Children[i];
        Children.SetCount(0);
        if (hSmallIcon) { DestroyIcon(hSmallIcon); hSmallIcon = NULL; }
        if (hLargeIcon) { DestroyIcon(hLargeIcon); hLargeIcon = NULL; }
        if (hTileIcon) { DestroyIcon(hTileIcon); hTileIcon = NULL; }
        bSmallTried = FALSE;
        bTargetTried = FALSE;
        szTargetPath.Empty();
        bExpanded = FALSE;
    }
};

typedef struct _SM2_FLYOUT_PALETTE
{
    COLORREF PanelBg;
    COLORREF PanelText;
    COLORREF DimText;
    COLORREF HotFill;
    COLORREF HotBorder;
    COLORREF Border;
    COLORREF AccentBg;
    COLORREF AccentText;
} SM2_FLYOUT_PALETTE;

typedef struct _SM2_EARZU_PALETTE
{
    BOOL Dark;
    COLORREF Back;
    COLORREF Ink;
    COLORREF Text1;
    COLORREF Text2;
    COLORREF Text3;
    COLORREF SubtleHover;
    COLORREF SubtlePressed;
    COLORREF Tile;
    COLORREF TileHover;
    COLORREF ControlStroke;
    COLORREF Divider;
    COLORREF ControlAlt;
    COLORREF Control;
    COLORREF ControlHover;
    COLORREF Input;
    COLORREF InputFocus;
    COLORREF Track;
    COLORREF FatFill;
    COLORREF FatIcon;
    COLORREF Accent;
    COLORREF OnAccent;
    COLORREF AccentRing;
} SM2_EARZU_PALETTE;

#define SM2_EARZU_FLYOUT_CURVE DWM_TRANSITION_CURVE(26, 230, 51, 255)

enum SM2SHUTCMD
{
    SM2F_SHUTDOWN = 1,
    SM2F_RESTART,
    SM2F_LOGOFF,
    SM2F_LOCK,
    SM2F_SLEEP,
    SM2F_HIBERNATE
};

VOID StartMenu2_GetFlyoutPalette(OUT SM2_FLYOUT_PALETTE *pPal);
BOOL StartMenu2_DockDesign(VOID);
VOID StartMenu2_GetEarzuPalette(OUT SM2_EARZU_PALETTE *pPal);
VOID StartMenu2_SetEarzuBackdrop(IN OUT SM2_EARZU_PALETTE *pPal, IN COLORREF crBack);
VOID StartMenu2_DoPowerCommand(IN HWND hwndOwner, IN INT nCmd);
BOOL StartMenu2_IsPowerCommandAllowed(IN INT nCmd);

HRESULT StartMenu2_Create(IN ITrayWindow *Tray, IN HWND hwndTray);
HRESULT StartMenu2_Popup(IN HWND hwndPanel, IN const RECT *prcStartBtn, IN UINT uPosition, IN BOOL bFromClick);
VOID StartMenu2_Hide(VOID);
BOOL StartMenu2_IsVisible(VOID);
VOID StartMenu2_RecordUsage(IN HWND hWnd);
VOID StartMenu2_ClearHistory(VOID);
VOID StartMenu2_Destroy(VOID);

typedef struct _SM2_DATA
{
    SM2ITEM *Root;
    const CAtlArray<SM2ITEM*> *Apps;
    const CAtlArray<SM2ITEM*> *Recent;
    const CAtlArray<SM2ITEM*> *RecentFiles;
    PCWSTR UserName;
} SM2_DATA;

BOOL StartMenu2_RefreshData(OUT SM2_DATA *pData);
const CAtlArray<SM2ITEM*> *StartMenu2_Search(IN PCWSTR pszQuery);
VOID StartMenu2_LaunchItem(IN SM2ITEM *pItem);
BOOL StartMenu2_Execute(IN PCWSTR pszVerb, IN PCWSTR pszFile);
HICON StartMenu2_LoadItemIcon(IN SM2ITEM *pItem, IN INT cxIcon);
VOID StartMenu2_OpenPlace(IN INT nCmd);

HRESULT Kickoff_Popup(IN ITrayWindow *Tray, IN HWND hwndTray, IN HWND hwndPanel, IN const RECT *prcStartBtn,
                      IN UINT uPosition, IN BOOL bFromClick);
BOOL Kickoff_IsVisible(VOID);
VOID Kickoff_Hide(VOID);
VOID Kickoff_Destroy(VOID);

HRESULT AeroStart_Popup(IN ITrayWindow *Tray, IN HWND hwndTray, IN HWND hwndPanel, IN const RECT *prcStartBtn,
                        IN UINT uPosition, IN BOOL bFromClick);
BOOL AeroStart_IsVisible(VOID);
VOID AeroStart_Hide(VOID);
VOID AeroStart_Destroy(VOID);
