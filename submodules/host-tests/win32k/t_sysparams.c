/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System parameters: registry loading, the value source of each action, metrics and colours
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/sysparams.c"
#include <hostrt.h>
#include "session.h"

static const PCW32K_SESSION_PART HostBaseParts[] = { &W32kSysParamSessionPart };
#include <stdio.h>
#include <string.h>

W32K_FULL_CALLBACKS W32kFullCallbacks;

BOOLEAN NTAPI W32kSessionOwnsConsole(VOID) { return TRUE; }

static LONG LockDepth;
static ULONG LastError;
static W32K_USER_SYSTEM_INFO Shared;
static RECT PrimaryRect = { 0, 0, 1280, 720 };
static RECT PrimaryWork = { 0, 0, 1280, 720 };
static ULONG ColorCallbacks;
static COLORREF CallbackWindowColor;
static COLORREF CallbackLightColor;
static W32K_PROCESS TestProcess;
static BOOLEAN JobRestricted;
static UINT PrivateAction;
static ULONG PrivateSize;
static BOOLEAN PrivateLocked;
static BOOLEAN PrivateAnswer;
static LNTWINDOWSHADOW PrivateShadow;
static LNTMENUARROW ArrowSetting;
static LNTMENUGLASS GlassSetting;

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kEnterUserShared(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
PW32K_PROCESS NTAPI W32kGetCurrentProcess(VOID) { return &TestProcess; }
VOID NTAPI W32kSetLastError(ULONG Error) { LastError = Error; }
VOID NTAPI W32kSetLastNtError(NTSTATUS Status) { (VOID)Status; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return NULL; }
VOID W32kLoadMonitorScales(BOOLEAN DefaultUser)
{
    HOST_CHECK(!DefaultUser);
    HOST_CHECK_MSG(LockDepth == 0, "the monitor scales are read with the user lock held");
}
PW32K_USER_SYSTEM_INFO W32kGetSharedSystemInfo(VOID) { return &Shared; }
ULONG W32kGetMonitorCountLocked(VOID) { return 1; }
BOOLEAN W32kGetPrimaryMonitorLocked(PRECT Monitor, PRECT Work)
{
    HOST_CHECK(LockDepth > 0);
    *Monitor = PrimaryRect;
    *Work = PrimaryWork;
    return TRUE;
}
VOID W32kGetVirtualScreenLocked(PRECT Rect) { *Rect = PrimaryRect; }
BOOLEAN W32kSetMonitorWorkAreaLocked(const RECT *Work)
{
    HOST_CHECK(LockDepth > 0);
    PrimaryWork = *Work;
    return TRUE;
}
VOID W32kPublishMonitorsLocked(PW32K_USER_SYSTEM_INFO System)
{
    HOST_CHECK(LockDepth > 0);
    System->MonitorCount = 1;
    System->PrimaryMonitor = PrimaryRect;
    System->VirtualScreen = PrimaryRect;
    System->WorkArea = PrimaryWork;
}
KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return KernelMode; }

BOOLEAN NTAPI W32kIsJobRestricted(ULONG Restriction)
{
    HOST_CHECK(Restriction == JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS);
    return JobRestricted;
}

typedef struct _FAKE_VALUE
{
    const WCHAR *Key;
    const WCHAR *Name;
    ULONG Type;
    UCHAR Data[128];
    ULONG Size;
} FAKE_VALUE;

static FAKE_VALUE Values[64];
static ULONG ValueCount;
static const WCHAR UserRoot[] = L"\\Registry\\User\\S-1-5-21-1";

#define ROOT_HANDLE ((HANDLE)(ULONG_PTR)0x100)
#define KEY_HANDLE(Index) ((HANDLE)(ULONG_PTR)(0x200 + (Index)))

static const WCHAR *OpenKeys[32];
static ULONG OpenKeyCount;

static VOID AddValue(const WCHAR *Key, const WCHAR *Name, ULONG Type, const VOID *Data, ULONG Size)
{
    FAKE_VALUE *Value = &Values[ValueCount++];

    HOST_CHECK(ValueCount <= RTL_NUMBER_OF(Values));
    HOST_CHECK(Size <= sizeof(Value->Data));
    Value->Key = Key;
    Value->Name = Name;
    Value->Type = Type;
    memcpy(Value->Data, Data, Size);
    Value->Size = Size;
}

static VOID AddString(const WCHAR *Key, const WCHAR *Name, const WCHAR *Text)
{
    AddValue(Key, Name, REG_SZ, Text, (ULONG)(wcslen(Text) + 1) * sizeof(WCHAR));
}

static FAKE_VALUE *FindValue(const WCHAR *Key, const UNICODE_STRING *Name)
{
    ULONG Index;

    for (Index = 0; Index < ValueCount; Index++)
    {
        if (_wcsicmp(Values[Index].Key, Key) == 0 && wcslen(Values[Index].Name) * sizeof(WCHAR) == Name->Length &&
            _wcsnicmp(Values[Index].Name, Name->Buffer, Name->Length / sizeof(WCHAR)) == 0)
        {
            return &Values[Index];
        }
    }
    return NULL;
}

static const WCHAR *HandleKey(HANDLE Handle)
{
    ULONG_PTR Index = (ULONG_PTR)Handle - 0x200;

    HOST_CHECK_MSG(Index < OpenKeyCount, "a key handle the fake registry did not open");
    return Index < OpenKeyCount ? OpenKeys[Index] : L"";
}

NTSTATUS NTAPI RtlFormatCurrentUserKeyPath(PUNICODE_STRING Path)
{
    Path->Buffer = (PWSTR)UserRoot;
    Path->Length = (USHORT)(wcslen(UserRoot) * sizeof(WCHAR));
    Path->MaximumLength = Path->Length + sizeof(WCHAR);
    return STATUS_SUCCESS;
}

VOID NTAPI RtlFreeUnicodeString(PUNICODE_STRING String) { (VOID)String; }

static NTSTATUS OpenKey(PHANDLE Handle, POBJECT_ATTRIBUTES Attributes)
{
    static WCHAR Names[32][128];
    ULONG Index;

    if (Attributes->RootDirectory == NULL)
    {
        *Handle = ROOT_HANDLE;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Attributes->RootDirectory == ROOT_HANDLE);
    for (Index = 0; Index < OpenKeyCount; Index++)
    {
        if (wcslen(OpenKeys[Index]) * sizeof(WCHAR) == Attributes->ObjectName->Length &&
            _wcsnicmp(OpenKeys[Index], Attributes->ObjectName->Buffer, Attributes->ObjectName->Length / sizeof(WCHAR)) == 0)
        {
            *Handle = KEY_HANDLE(Index);
            return STATUS_SUCCESS;
        }
    }
    HOST_CHECK(OpenKeyCount < RTL_NUMBER_OF(OpenKeys));
    memcpy(Names[OpenKeyCount], Attributes->ObjectName->Buffer, Attributes->ObjectName->Length);
    Names[OpenKeyCount][Attributes->ObjectName->Length / sizeof(WCHAR)] = 0;
    OpenKeys[OpenKeyCount] = Names[OpenKeyCount];
    *Handle = KEY_HANDLE(OpenKeyCount);
    OpenKeyCount++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    (VOID)Access;
    return OpenKey(Handle, Attributes);
}

NTSTATUS NTAPI ZwCreateKey(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG TitleIndex,
                           PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    (VOID)Access;
    (VOID)TitleIndex;
    (VOID)Class;
    (VOID)Options;
    (VOID)Disposition;
    return OpenKey(Handle, Attributes);
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    (VOID)Handle;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Information,
                               ULONG Length, PULONG ResultLength)
{
    PKEY_VALUE_PARTIAL_INFORMATION Partial = Information;
    FAKE_VALUE *Value;

    HOST_CHECK(Class == KeyValuePartialInformation);
    Value = FindValue(HandleKey(Key), Name);
    if (Value == NULL)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *ResultLength = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Value->Size;
    if (*ResultLength > Length)
        return STATUS_BUFFER_OVERFLOW;
    Partial->TitleIndex = 0;
    Partial->Type = Value->Type;
    Partial->DataLength = Value->Size;
    memcpy(Partial->Data, Value->Data, Value->Size);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG TitleIndex, ULONG Type, PVOID Data, ULONG Size)
{
    static WCHAR Names[16][64];
    static ULONG NameCount;
    const WCHAR *KeyName = HandleKey(Key);
    FAKE_VALUE *Value;

    (VOID)TitleIndex;
    Value = FindValue(KeyName, Name);
    if (Value == NULL)
    {
        HOST_CHECK(NameCount < RTL_NUMBER_OF(Names));
        memcpy(Names[NameCount], Name->Buffer, Name->Length);
        Names[NameCount][Name->Length / sizeof(WCHAR)] = 0;
        AddValue(KeyName, Names[NameCount++], Type, Data, Size);
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Size <= sizeof(Value->Data));
    Value->Type = Type;
    memcpy(Value->Data, Data, Size);
    Value->Size = Size;
    return STATUS_SUCCESS;
}

static VOID NTAPI ColorsChanged(const COLORREF *Colors, const COLORREF *LightColors, ULONG Count)
{
    HOST_CHECK_MSG(LockDepth > 0, "the colour callback runs without the user lock");
    HOST_CHECK(Count == W32K_SYSTEM_COLOR_COUNT);
    ColorCallbacks++;
    CallbackWindowColor = Colors[COLOR_WINDOW];
    CallbackLightColor = LightColors[COLOR_WINDOW];
}

static const FAKE_VALUE *Lookup(const WCHAR *Key, const WCHAR *Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return FindValue(Key, &String);
}

static VOID Seed(VOID)
{
    static const WCHAR Metrics[] = L"Control Panel\\Desktop\\WindowMetrics";
    static const WCHAR Desktop[] = L"Control Panel\\Desktop";
    static const UCHAR Preferences[8] = { 0x9E, 0x1E, 0x07, 0x80, 0x12, 0x00, 0x00, 0x00 };
    LOGFONTW Font;

    AddString(Metrics, L"BorderWidth", L"-15");
    AddString(Metrics, L"PaddedBorderWidth", L"-60");
    AddString(Metrics, L"CaptionHeight", L"-330");
    AddString(Metrics, L"CaptionWidth", L"-330");
    AddString(Metrics, L"MenuHeight", L"-285");
    AddString(Metrics, L"MenuWidth", L"-285");
    AddString(Metrics, L"ScrollWidth", L"17");
    AddString(Metrics, L"ScrollHeight", L"-255");
    AddString(Metrics, L"SmCaptionHeight", L"-330");
    AddString(Metrics, L"SmCaptionWidth", L"-330");
    AddString(Metrics, L"IconSpacing", L"-1125");
    memset(&Font, 0, sizeof(Font));
    Font.lfHeight = -12;
    Font.lfWeight = FW_NORMAL;
    wcscpy(Font.lfFaceName, L"Segoe UI");
    AddValue(Metrics, L"CaptionFont", REG_BINARY, &Font, sizeof(Font));
    AddValue(Metrics, L"MenuFont", REG_BINARY, &Font, sizeof(Font));
    Font.lfHeight = 9;
    AddValue(Metrics, L"MessageFont", REG_BINARY, &Font, sizeof(Font));
    AddString(L"Control Panel\\Colors", L"Hilight", L"0 120 215");
    AddString(L"Control Panel\\Colors", L"Window", L"bad");
    AddString(Desktop, L"DragFullWindows", L"1");
    AddString(Desktop, L"Wallpaper", L"C:\\Windows\\Web\\Wallpaper\\img0.jpg");
    AddValue(Desktop, L"UserPreferencesMask", REG_BINARY, Preferences, sizeof(Preferences));
    AddString(L"Control Panel\\Mouse", L"MouseSensitivity", L"10");
    AddString(L"Control Panel\\Sound", L"Beep", L"No");
}

static BOOL Spi(UINT Action, UINT Param, PVOID Buffer, UINT Flags)
{
    BOOL Result;

    LastError = 0;
    Result = W32kSystemParametersInfo(Action, Param, Buffer, Flags, W32K_DEFAULT_DPI);
    HOST_CHECK_MSG(LockDepth == 0, "action 0x%x leaves the user lock held", Action);
    return Result;
}

static VOID TestNonClientMetrics(VOID)
{
    NONCLIENTMETRICSW Nc;

    memset(&Nc, 0xCC, sizeof(Nc));
    Nc.cbSize = sizeof(Nc);
    HOST_CHECK(Spi(SPI_GETNONCLIENTMETRICS, 0, &Nc, 0));
    HOST_CHECK_MSG(Nc.cbSize == sizeof(Nc), "cbSize %u", Nc.cbSize);
    HOST_CHECK_MSG(Nc.iBorderWidth == 1, "iBorderWidth %d from -15 twips", Nc.iBorderWidth);
    HOST_CHECK_MSG(Nc.iPaddedBorderWidth == 0, "iPaddedBorderWidth %d without a visual style", Nc.iPaddedBorderWidth);
    W32kThemeActive = TRUE;
    HOST_CHECK(Spi(SPI_GETNONCLIENTMETRICS, 0, &Nc, 0));
    HOST_CHECK_MSG(Nc.iPaddedBorderWidth == 4, "iPaddedBorderWidth %d from -60 twips", Nc.iPaddedBorderWidth);
    W32kThemeActive = FALSE;
    HOST_CHECK_MSG(Nc.iCaptionHeight == 22, "iCaptionHeight %d from -330 twips", Nc.iCaptionHeight);
    HOST_CHECK_MSG(Nc.iCaptionWidth == W32kCaptionButtonWidth(Nc.iCaptionHeight), "iCaptionWidth %d", Nc.iCaptionWidth);
    HOST_CHECK_MSG(Nc.iMenuHeight == 19, "iMenuHeight %d from -285 twips", Nc.iMenuHeight);
    HOST_CHECK_MSG(Nc.iScrollWidth == 17, "iScrollWidth %d from 17 pixels", Nc.iScrollWidth);
    HOST_CHECK_MSG(Nc.iScrollHeight == 17, "iScrollHeight %d from -255 twips", Nc.iScrollHeight);
    HOST_CHECK_MSG(Nc.lfCaptionFont.lfHeight == -12, "caption font height %ld", (long)Nc.lfCaptionFont.lfHeight);
    HOST_CHECK_MSG(wcscmp(Nc.lfCaptionFont.lfFaceName, L"Segoe UI") == 0, "caption face is not Segoe UI");
    HOST_CHECK_MSG(Nc.lfMessageFont.lfHeight == -12, "a 9 point message font gives height %ld",
                   (long)Nc.lfMessageFont.lfHeight);
    HOST_CHECK_MSG(Nc.lfStatusFont.lfHeight == -11 && wcscmp(Nc.lfStatusFont.lfFaceName, L"MS Shell Dlg") == 0,
                   "a missing status font is not the default GUI font");
    HOST_CHECK_MSG(Nc.lfCaptionFont.lfCharSet == DEFAULT_CHARSET, "the caption font charset is not DEFAULT_CHARSET");

    memset(&Nc, 0xCC, sizeof(Nc));
    Nc.cbSize = FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth);
    HOST_CHECK(Spi(SPI_GETNONCLIENTMETRICS, 0, &Nc, 0));
    HOST_CHECK_MSG(Nc.iPaddedBorderWidth == (int)0xCCCCCCCC, "the short structure gets its padded border written");

    Nc.cbSize = FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth) - 1;
    HOST_CHECK_MSG(!Spi(SPI_GETNONCLIENTMETRICS, 0, &Nc, 0), "a short cbSize is accepted");
    Nc.cbSize = FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth) + 1;
    HOST_CHECK_MSG(!Spi(SPI_GETNONCLIENTMETRICS, 0, &Nc, 0), "a cbSize between the two layouts is accepted");
    HOST_CHECK_MSG(!Spi(SPI_GETNONCLIENTMETRICS, 0, NULL, 0), "a NULL structure is accepted");
}

static VOID TestMetrics(VOID)
{
    NONCLIENTMETRICSW Nc;

    Nc.cbSize = sizeof(Nc);
    HOST_CHECK(Spi(SPI_GETNONCLIENTMETRICS, 0, &Nc, 0));
    HOST_CHECK_MSG(Shared.Metrics[SM_CXSCREEN] == 1280 && Shared.Metrics[SM_CYSCREEN] == 720,
                   "screen %ldx%ld from the primary mode", (long)Shared.Metrics[SM_CXSCREEN],
                   (long)Shared.Metrics[SM_CYSCREEN]);
    HOST_CHECK_MSG(Shared.Metrics[SM_CXFRAME] == Nc.iBorderWidth + 3, "SM_CXFRAME %ld", (long)Shared.Metrics[SM_CXFRAME]);
    HOST_CHECK_MSG(Shared.Metrics[SM_CYFRAME] == Nc.iBorderWidth + 3, "SM_CYFRAME %ld", (long)Shared.Metrics[SM_CYFRAME]);
    HOST_CHECK_MSG(Shared.Metrics[SM_CYCAPTION] == Nc.iCaptionHeight + 1, "SM_CYCAPTION %ld",
                   (long)Shared.Metrics[SM_CYCAPTION]);
    HOST_CHECK_MSG(Shared.Metrics[SM_CYMENU] == Nc.iMenuHeight + 1, "SM_CYMENU %ld", (long)Shared.Metrics[SM_CYMENU]);
    HOST_CHECK_MSG(Shared.Metrics[SM_CXVSCROLL] == Nc.iScrollWidth, "SM_CXVSCROLL %ld", (long)Shared.Metrics[SM_CXVSCROLL]);
    HOST_CHECK_MSG(Shared.Metrics[SM_CYSIZE] == Nc.iCaptionHeight, "SM_CYSIZE %ld", (long)Shared.Metrics[SM_CYSIZE]);
    HOST_CHECK_MSG(Shared.Metrics[SM_CYMENUSIZE] == Nc.iMenuHeight, "SM_CYMENUSIZE %ld",
                   (long)Shared.Metrics[SM_CYMENUSIZE]);
    HOST_CHECK_MSG(Shared.Metrics[SM_CYMIN] == Shared.Metrics[SM_CYCAPTION] + 2 * Shared.Metrics[SM_CYFRAME],
                   "SM_CYMIN %ld", (long)Shared.Metrics[SM_CYMIN]);
    HOST_CHECK_MSG(Shared.Metrics[SM_CXMINTRACK] == Shared.Metrics[SM_CXMIN], "SM_CXMINTRACK differs from SM_CXMIN");
    HOST_CHECK_MSG(Shared.Metrics[SM_CXPADDEDBORDER] == Nc.iPaddedBorderWidth, "SM_CXPADDEDBORDER %ld",
                   (long)Shared.Metrics[SM_CXPADDEDBORDER]);
    HOST_CHECK(Shared.Metrics[SM_CXBORDER] == 1);
    HOST_CHECK(Shared.Metrics[SM_CXDLGFRAME] == 3);
    HOST_CHECK(Shared.Metrics[SM_CXEDGE] == Shared.Metrics[SM_CXBORDER] + 1);
    HOST_CHECK(Shared.Metrics[SM_CXICONSPACING] == 75);
    HOST_CHECK(Shared.Metrics[SM_CMONITORS] == 1);
    HOST_CHECK(Shared.Metrics[SM_CMETRICS] == SM_CMETRICS);
    HOST_CHECK(Shared.SystemDpi == 96);
}

static VOID TestValueSources(VOID)
{
    const FAKE_VALUE *Value;
    UINT Result;

    HOST_CHECK(Spi(SPI_GETDRAGFULLWINDOWS, 0, &Result, 0) && Result == 1);
    HOST_CHECK(Spi(SPI_SETDRAGFULLWINDOWS, 0, (PVOID)1, SPIF_UPDATEINIFILE));
    HOST_CHECK_MSG(Spi(SPI_GETDRAGFULLWINDOWS, 0, &Result, 0) && Result == 0,
                   "SPI_SETDRAGFULLWINDOWS does not take its value from uiParam");
    Value = Lookup(L"Control Panel\\Desktop", L"DragFullWindows");
    HOST_CHECK_MSG(Value != NULL && Value->Type == REG_SZ && wcscmp((const WCHAR *)Value->Data, L"0") == 0,
                   "SPIF_UPDATEINIFILE does not store DragFullWindows as the string 0");

    HOST_CHECK(Spi(SPI_SETFOREGROUNDLOCKTIMEOUT, 7, (PVOID)1234, SPIF_UPDATEINIFILE));
    HOST_CHECK_MSG(Spi(SPI_GETFOREGROUNDLOCKTIMEOUT, 0, &Result, 0) && Result == 1234,
                   "SPI_SETFOREGROUNDLOCKTIMEOUT does not take its value from pvParam (%u)", Result);
    Value = Lookup(L"Control Panel\\Desktop", L"ForegroundLockTimeout");
    HOST_CHECK_MSG(Value != NULL && Value->Type == REG_DWORD && *(const ULONG *)Value->Data == 1234,
                   "ForegroundLockTimeout is not stored as a DWORD");

    HOST_CHECK(Spi(SPI_SETMOUSESPEED, 3, (PVOID)15, 0));
    HOST_CHECK_MSG(Spi(SPI_GETMOUSESPEED, 0, &Result, 0) && Result == 15,
                   "SPI_SETMOUSESPEED does not take its value from pvParam (%u)", Result);
    Value = Lookup(L"Control Panel\\Mouse", L"MouseSensitivity");
    HOST_CHECK_MSG(Value != NULL && wcscmp((const WCHAR *)Value->Data, L"10") == 0,
                   "a set without SPIF_UPDATEINIFILE writes the registry");

    HOST_CHECK(Spi(SPI_GETCURSORSHADOW, 0, &Result, 0) && Result == 0);
    HOST_CHECK(Spi(SPI_SETCURSORSHADOW, 0, (PVOID)TRUE, SPIF_UPDATEINIFILE));
    HOST_CHECK(Spi(SPI_GETCURSORSHADOW, 0, &Result, 0) && Result == 1);
    Value = Lookup(L"Control Panel\\Desktop", L"UserPreferencesMask");
    HOST_CHECK_MSG(Value != NULL && Value->Type == REG_BINARY && Value->Size == 8 && Value->Data[1] == 0x3E,
                   "the cursor shadow bit is not stored in UserPreferencesMask");
    HOST_CHECK(Spi(SPI_GETMENUANIMATION, 0, &Result, 0) && Result == 1);

    HOST_CHECK_MSG(Spi(SPI_GETBEEP, 0, &Result, 0) && Result == 0, "Beep No reads as %u", Result);
    HOST_CHECK(Spi(SPI_SETBEEP, TRUE, NULL, SPIF_UPDATEINIFILE));
    Value = Lookup(L"Control Panel\\Sound", L"Beep");
    HOST_CHECK_MSG(Value != NULL && wcscmp((const WCHAR *)Value->Data, L"Yes") == 0, "Beep is not stored as Yes");

    HOST_CHECK_MSG(!Spi(0xFFFF, 0, &Result, 0) && LastError == ERROR_INVALID_PARAMETER,
                   "an unknown action does not fail with ERROR_INVALID_PARAMETER");
    HOST_CHECK_MSG(!Spi(SPI_GETBEEP, 0, NULL, 0), "a get into NULL succeeds");
}

static VOID TestStructures(VOID)
{
    MINIMIZEDMETRICS Minimized;
    ICONMETRICSW Icon;
    WCHAR Path[MAX_PATH];
    RECT Rect;
    INT Mouse[3];

    Minimized.cbSize = sizeof(Minimized);
    HOST_CHECK(Spi(SPI_GETMINIMIZEDMETRICS, sizeof(Minimized), &Minimized, 0));
    HOST_CHECK(Minimized.iWidth == 154 && Minimized.iArrange == ARW_HIDE);
    Minimized.iArrange = 0x1F;
    Minimized.iWidth = -5;
    HOST_CHECK(Spi(SPI_SETMINIMIZEDMETRICS, sizeof(Minimized), &Minimized, 0));
    HOST_CHECK(Spi(SPI_GETMINIMIZEDMETRICS, sizeof(Minimized), &Minimized, 0));
    HOST_CHECK_MSG(Minimized.iArrange == 0x0F && Minimized.iWidth == 0, "iArrange %d iWidth %d", Minimized.iArrange,
                   Minimized.iWidth);
    HOST_CHECK(Shared.Metrics[SM_ARRANGE] == 0x0F);
    Minimized.cbSize = sizeof(Minimized) + 4;
    HOST_CHECK(!Spi(SPI_GETMINIMIZEDMETRICS, 0, &Minimized, 0));

    Icon.cbSize = sizeof(Icon);
    HOST_CHECK(Spi(SPI_GETICONMETRICS, sizeof(Icon), &Icon, 0));
    HOST_CHECK(Icon.iHorzSpacing == 75 && Icon.iTitleWrap == TRUE);

    HOST_CHECK(Spi(SPI_GETDESKWALLPAPER, MAX_PATH, Path, 0));
    HOST_CHECK(wcscmp(Path, L"C:\\Windows\\Web\\Wallpaper\\img0.jpg") == 0);

    HOST_CHECK(Spi(SPI_GETWORKAREA, 0, &Rect, 0));
    HOST_CHECK(Rect.left == 0 && Rect.top == 0 && Rect.right == 1280 && Rect.bottom == 720);
    Rect.bottom = 672;
    HOST_CHECK(Spi(SPI_SETWORKAREA, 0, &Rect, 0));
    HOST_CHECK(Spi(SPI_GETWORKAREA, 0, &Rect, 0) && Rect.bottom == 672);
    HOST_CHECK(Shared.WorkArea.bottom == 672);

    HOST_CHECK(Spi(SPI_GETMOUSE, 0, Mouse, 0) && Mouse[0] == 6 && Mouse[1] == 10 && Mouse[2] == 1);
}

static VOID TestColors(VOID)
{
    INT Index = COLOR_WINDOW;
    COLORREF Color = RGB(1, 2, 3);
    ULONG Before;

    HOST_CHECK_MSG(Shared.Colors[COLOR_HIGHLIGHT] == RGB(0, 120, 215), "Hilight 0 120 215 reads as %06lx",
                   (unsigned long)Shared.Colors[COLOR_HIGHLIGHT]);
    HOST_CHECK_MSG(Shared.Colors[COLOR_WINDOW] == RGB(255, 255, 255), "a bad colour string is not the default");
    HOST_CHECK(Shared.Colors[COLOR_3DDKSHADOW] == RGB(64, 64, 64));

    Before = ColorCallbacks;
    HOST_CHECK(NtUserSetSysColors(1, &Index, &Color, 0));
    HOST_CHECK(LockDepth == 0);
    HOST_CHECK(Shared.Colors[COLOR_WINDOW] == RGB(1, 2, 3));
    HOST_CHECK(ColorCallbacks == Before + 1 && CallbackWindowColor == RGB(1, 2, 3));
    HOST_CHECK_MSG(NtUserSetSysColors(0, &Index, &Color, 0), "a count of 0 fails");
    Index = 99;
    HOST_CHECK_MSG(NtUserSetSysColors(1, &Index, &Color, 0), "an index outside the colours fails the call");
    HOST_CHECK(Shared.Colors[COLOR_WINDOW] == RGB(1, 2, 3));
    HOST_CHECK(Lookup(L"Control Panel\\Colors", L"Window") != NULL &&
               wcscmp((const WCHAR *)Lookup(L"Control Panel\\Colors", L"Window")->Data, L"bad") == 0);
}

static BOOLEAN NTAPI PrivateParameter(UINT Action, PVOID Buffer, ULONG Size)
{
    PrivateAction = Action;
    PrivateSize = Size;
    PrivateLocked = LockDepth == 1;
    if (!PrivateAnswer)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Action == SPI_SETLNTWINDOWSHADOW)
        RtlCopyMemory(&PrivateShadow, Buffer, sizeof(PrivateShadow));
    else if (Action == SPI_GETLNTWINDOWSHADOW)
        RtlCopyMemory(Buffer, &PrivateShadow, sizeof(PrivateShadow));
    return TRUE;
}

static COLORREF SysColor(INT Index)
{
    COLORREF Color;

    LockDepth++;
    Color = W32kGetSysColor(Index);
    LockDepth--;
    return Color;
}

static VOID TestLightColors(VOID)
{
    LNTSYSTEMCOLORS Table;
    LNTSWITCH Switch;
    COLORREF Dark = Shared.Colors[COLOR_WINDOW];
    COLORREF Caption = Shared.Colors[COLOR_ACTIVECAPTION];
    ULONG Before = ColorCallbacks;

    memset(&Table, 0, sizeof(Table));
    Table.cbSize = sizeof(Table);
    Table.uMask = (1u << COLOR_WINDOW) | (1u << COLOR_ACTIVECAPTION);
    Table.crColors[COLOR_WINDOW] = RGB(9, 8, 7);
    Table.crColors[COLOR_ACTIVECAPTION] = RGB(6, 5, 4);
    HOST_CHECK(Spi(SPI_SETLNTLIGHTCOLORS, 0, &Table, 0));
    HOST_CHECK(ColorCallbacks == Before + 1 && CallbackLightColor == RGB(9, 8, 7) && CallbackWindowColor == Dark);
    HOST_CHECK(Shared.LightColors[COLOR_WINDOW] == RGB(9, 8, 7));
    HOST_CHECK_MSG(SysColor(COLOR_WINDOW) == Dark, "a process that did not ask gets the light colours");

    Switch.cbSize = sizeof(Switch);
    Switch.fOn = TRUE;
    HOST_CHECK(Spi(SPI_SETLNTUSESLIGHTCOLORS, 0, &Switch, 0));
    HOST_CHECK_MSG(SysColor(COLOR_WINDOW) == Dark, "the light colours are used without a theme");
    HOST_CHECK(Spi(SPI_SETLNTTHEMEACTIVE, 0, &Switch, 0));
    HOST_CHECK(W32kIsThemeActive() && Shared.ThemeActive);
    HOST_CHECK(SysColor(COLOR_WINDOW) == RGB(9, 8, 7));
    HOST_CHECK_MSG(SysColor(COLOR_ACTIVECAPTION) == Caption, "a frame colour follows the light table");

    Table.uMask = 1u << W32K_SYSTEM_COLOR_COUNT;
    HOST_CHECK_MSG(!Spi(SPI_SETLNTLIGHTCOLORS, 0, &Table, 0), "a colour past the table is accepted");
    Switch.cbSize--;
    Switch.fOn = FALSE;
    HOST_CHECK(!Spi(SPI_SETLNTTHEMEACTIVE, 0, &Switch, 0) && W32kIsThemeActive());
    Switch.cbSize++;
    HOST_CHECK(Spi(SPI_SETLNTTHEMEACTIVE, 0, &Switch, 0) && !W32kIsThemeActive());
    HOST_CHECK(SysColor(COLOR_WINDOW) == Dark);
}

static VOID TestPrivateRange(VOID)
{
    static const struct
    {
        UINT Action;
        PVOID Buffer;
        ULONG Size;
    } Sizes[] =
    {
        { SPI_GETLNTMENUARROW, &ArrowSetting, sizeof(LNTMENUARROW) },
        { SPI_SETLNTMENUARROW, &ArrowSetting, sizeof(LNTMENUARROW) },
        { SPI_GETLNTMENUGLASS, &GlassSetting, sizeof(LNTMENUGLASS) },
        { SPI_SETLNTMENUGLASS, &GlassSetting, sizeof(LNTMENUGLASS) },
        { SPI_GETLNTMENUMETRICS, &GlassSetting, sizeof(LNTMENUMETRICS) },
        { SPI_SETLNTMENUMETRICS, &GlassSetting, sizeof(LNTMENUMETRICS) },
        { SPI_GETLNTSCROLLMETRICS, &GlassSetting, sizeof(LNTSCROLLMETRICS) },
        { SPI_SETLNTSCROLLMETRICS, &GlassSetting, sizeof(LNTSCROLLMETRICS) },
    };
    LONG Outstanding = (LONG)(HostPoolAllocations - HostPoolFrees);
    LNTWINDOWSHADOW Shadow;
    ULONG Index;

    HOST_CHECK_MSG(!Spi(SPI_GETLNTWINDOWSHADOW, 0, &Shadow, 0) && LastError == ERROR_INVALID_SPI_VALUE,
                   "a theme setting answers with no window manager");
    W32kFullCallbacks.PrivateSystemParameter = PrivateParameter;
    PrivateAnswer = TRUE;

    RtlZeroMemory(&Shadow, sizeof(Shadow));
    Shadow.cbSize = sizeof(Shadow);
    Shadow.Active[0].uBlur = 90;
    HOST_CHECK(Spi(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0));
    HOST_CHECK_MSG(PrivateAction == SPI_SETLNTWINDOWSHADOW && PrivateSize == sizeof(Shadow) && PrivateLocked,
                   "the window manager gets action 0x%x with %lu bytes", PrivateAction, (unsigned long)PrivateSize);
    HOST_CHECK_MSG(PrivateShadow.Active[0].uBlur == 90, "the theme setting is not captured");
    RtlFillMemory(&Shadow, sizeof(Shadow), 0xCC);
    HOST_CHECK(Spi(SPI_GETLNTWINDOWSHADOW, 0, &Shadow, 0));
    HOST_CHECK_MSG(Shadow.Active[0].uBlur == 90 && Shadow.cbSize == sizeof(Shadow), "the theme setting is not copied back");

    PrivateAnswer = FALSE;
    RtlFillMemory(&Shadow, sizeof(Shadow), 0xCC);
    HOST_CHECK(!Spi(SPI_GETLNTWINDOWSHADOW, 0, &Shadow, 0) && LastError == ERROR_INVALID_PARAMETER);
    HOST_CHECK_MSG(Shadow.cbSize == 0xCCCCCCCC, "a refused read writes the caller's buffer");
    PrivateAnswer = TRUE;

    PrivateAction = 0;
    HOST_CHECK(!Spi(SPI_GETLNTWINDOWSHADOW, 0, NULL, 0) && LastError == ERROR_INVALID_PARAMETER);
    HOST_CHECK(!Spi(SPI_LNT_LAST, 0, &Shadow, 0) && LastError == ERROR_INVALID_SPI_VALUE);
    HOST_CHECK_MSG(PrivateAction == 0, "the window manager gets a call without a structure or of an unknown action");
    JobRestricted = TRUE;
    HOST_CHECK_MSG(!Spi(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0) && LastError == ERROR_ACCESS_DENIED && PrivateAction == 0,
                   "a restricted job changes a theme setting");
    HOST_CHECK_MSG(Spi(SPI_GETLNTWINDOWSHADOW, 0, &Shadow, 0) && PrivateAction == SPI_GETLNTWINDOWSHADOW,
                   "a restricted job cannot read a theme setting");
    JobRestricted = FALSE;

    for (Index = 0; Index < ARRAYSIZE(Sizes); Index++)
    {
        PrivateSize = 0;
        HOST_CHECK(Spi(Sizes[Index].Action, 0, Sizes[Index].Buffer, 0));
        HOST_CHECK_MSG(PrivateAction == Sizes[Index].Action && PrivateSize == Sizes[Index].Size,
                       "action 0x%x reaches the window manager with %lu bytes instead of %lu", Sizes[Index].Action,
                       (unsigned long)PrivateSize, (unsigned long)Sizes[Index].Size);
    }
    HOST_CHECK_MSG((LONG)(HostPoolAllocations - HostPoolFrees) == Outstanding, "the theme setting buffers leak");
    W32kFullCallbacks.PrivateSystemParameter = NULL;
}

static BOOLEAN MbCodePage;
BOOLEAN *NlsMbCodePageTag = &MbCodePage;

VOID W32kReleaseDisplayDesktops(PW32K_DESKTOP *Desktops, ULONG Count, PW32K_DESKTOP *Fallback)
{
    UNREFERENCED_PARAMETER(Desktops);
    UNREFERENCED_PARAMETER(Fallback);
    HOST_CHECK(Count == 0);
}

int main(void)
{
    HostSessionState.UserState = HOST_SESSION_AREA(HostBaseParts);
    W32kFullCallbacks.SysColorsChanged = ColorsChanged;
    Seed();
    W32kReloadSystemParameters(FALSE);
    HOST_CHECK(LockDepth == 0);
    HOST_CHECK(ColorCallbacks == 1);

    TestNonClientMetrics();
    TestMetrics();
    TestValueSources();
    TestStructures();
    TestColors();
    TestLightColors();
    TestPrivateRange();
    return HOST_CHECK_DONE();
}
