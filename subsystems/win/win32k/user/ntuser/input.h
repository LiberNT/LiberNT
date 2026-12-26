#pragma once

#include <ndk/kbd.h>
 
typedef struct tagKBDNLSLAYER
{
    USHORT OEMIdentifier;
    USHORT LayoutInformation;
    UINT NumOfVkToF;
    struct _VK_TO_FUNCTION_TABLE *pVkToF;
    INT NumOfMouseVKey;
    PUSHORT pusMouseVKey;
} KBDNLSLAYER, *PKBDNLSLAYER;
 
typedef struct tagKBDFILE
{
    HEAD head;
    struct tagKBDFILE *pkfNext;
    WCHAR awchKF[20];
    HANDLE hBase;
    struct _KBDTABLES *pKbdTbl;
    ULONG Size;
    PKBDNLSLAYER pKbdNlsTbl;
} KBDFILE, *PKBDFILE;

typedef struct tagKL
{
    HEAD head;
    struct tagKL *pklNext;
    struct tagKL *pklPrev;
    DWORD dwKL_Flags;
    HKL hkl;
    PKBDFILE spkf;
    DWORD dwFontSigs;
    UINT iBaseCharset;
    USHORT CodePage;
    WCHAR wchDiacritic;
    PIMEINFOEX piiex;
} KL, *PKL;

typedef struct _ATTACHINFO
{
  struct _ATTACHINFO *paiNext;
  PTHREADINFO pti1;
  PTHREADINFO pti2;
} ATTACHINFO, *PATTACHINFO;

extern PATTACHINFO gpai;

/* Key States */
#define KS_DOWN_BIT      0x80
#define KS_LOCK_BIT      0x01
/* Scan Codes */
#define SC_KEY_UP        0x8000
/* lParam bits */
#define LP_DO_NOT_CARE_BIT (1<<25) // For GetKeyNameText

/* General */
CODE_SEG("INIT") NTSTATUS NTAPI InitInputImpl(PDRIVER_OBJECT DriverObject);
VOID NTAPI FreeInputImpl(VOID);
VOID NTAPI RawInputThreadMain(VOID);
BOOLEAN NTAPI UserChangeConsoleInput(VOID);
BOOL FASTCALL IntBlockInput(PTHREADINFO W32Thread, BOOL BlockIt);
NTSTATUS FASTCALL UserAttachThreadInput(PTHREADINFO,PTHREADINFO,BOOL);
BOOL FASTCALL IsRemoveAttachThread(PTHREADINFO);
VOID FASTCALL DoTheScreenSaver(VOID);
#define ThreadHasInputAccess(W32Thread) (TRUE)

/* Keyboard */
CODE_SEG("INIT") NTSTATUS NTAPI InitKeyboardImpl(VOID);
VOID NTAPI UserInitKeyboard(HANDLE hKeyboardDevice);
VOID NTAPI UserGetKeyboardTypematic(PULONG Delay, PULONG Rate);
VOID NTAPI UserSetKeyboardTypematic(VOID);
BOOL NTAPI UserKeyboardPresent(VOID);
VOID NTAPI UserRefreshKeyboardIndicators(VOID);
VOID NTAPI UserSendKeyboardControl(ULONG IoControlCode, PVOID Input, ULONG InputLength);
PKL W32kGetDefaultKeyLayout(VOID);
VOID co_UserInitFallbackKeyLayout(VOID);
VOID NTAPI UserProcessKeyboardInput(PKEYBOARD_INPUT_DATA pKeyInput);
BOOL NTAPI UserSendKeyboardInput(KEYBDINPUT *pKbdInput, BOOL bInjected);
PKL NTAPI UserHklToKbl(HKL hKl);
PKL NTAPI UserHklToTranslationKbl(HKL hKl);
BOOL NTAPI UserSetDefaultInputLang(HKL hKl);
VOID FASTCALL co_IntSyncForegroundKeyboardLayout(_Inout_ PTHREADINFO pti);
VOID FASTCALL IntSetForegroundKeyboardLayout(_In_ HKL hKL);
typedef enum _KEYBOARD_LAYOUT_FILTER
{
    KeyboardLayoutOtherLanguages,
    KeyboardLayoutSameLanguage,
    KeyboardLayoutAnyLanguage
} KEYBOARD_LAYOUT_FILTER;

VOID FASTCALL IntLanguageToggle(_In_ PUSER_MESSAGE_QUEUE pFocusQueue,
                                _In_ KEYBOARD_LAYOUT_FILTER Filter,
                                _In_ INT nKeyState);
extern DWORD gdwLanguageToggleKey;
extern DWORD gdwLayoutToggleKey;
extern BOOL gbEnableHexNumpad;

/* Mouse */
WORD FASTCALL UserGetMouseButtonsState(VOID);
VOID NTAPI UserProcessMouseInput(PMOUSE_INPUT_DATA pMouseInputData);
BOOL NTAPI UserSendMouseInput(MOUSEINPUT *pMouseInput, BOOL bInjected);
VOID NTAPI UserAccessKeyboardInput(KEYBDINPUT *pKbdInput);
VOID NTAPI UserAccessMouseButtonUp(VOID);
VOID NTAPI UserAccessSettingsChanged(VOID);
VOID NTAPI UserRecordMousePointerInput(const POINT *ppt, DWORD dwEventFlags, DWORD dwTime);

/* Raw input */
VOID NTAPI RawInputProcessKeyboard(WORD wScanCode, WORD wVk, DWORD dwFlags, UINT uMsg, ULONG_PTR dwExtraInfo, BOOL bInjected, DWORD dwTime);
VOID NTAPI RawInputProcessMouseData(PMOUSE_INPUT_DATA pMouseInputData);
VOID NTAPI RawInputProcessMouseInput(const MOUSEINPUT *pMouseInput);
VOID NTAPI RawInputSetMouseAttributes(HANDLE hMouseDevice);
VOID NTAPI RawInputSetSourceDevice(PCUNICODE_STRING Path);
VOID NTAPI RawInputUpdateDevices(VOID);
BOOL FASTCALL RawInputIsNoLegacy(PPROCESSINFO ppi, DWORD dwType);
VOID FASTCALL RawInputSetThreadData(PTHREADINFO pti, PUSER_MESSAGE Message, BOOL bRemove);
VOID FASTCALL RawInputCleanupThread(PTHREADINFO pti);
VOID FASTCALL RawInputCleanupProcess(PPROCESSINFO ppi);

typedef struct _RAWINPUT_HID_TARGET
{
    HANDLE hDevice;
    UNICODE_STRING Path;
    ULONG ReportLength;
    USHORT UsagePage;
    USHORT Usage;
} RAWINPUT_HID_TARGET, *PRAWINPUT_HID_TARGET;

VOID NTAPI RawInputProcessHidReport(HANDLE hDevice, const UCHAR *Report, ULONG Length);
ULONG NTAPI RawInputGetHidTargets(PRAWINPUT_HID_TARGET Targets, ULONG MaxTargets);

/* The read packet holds no reference on the file, so the file goes when its reader drops its own */
typedef struct _INPUT_READ
{
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    KEVENT Done;
} INPUT_READ, *PINPUT_READ;

NTSTATUS NTAPI InputReadOpen(PINPUT_READ Read, HANDLE Handle);
NTSTATUS NTAPI InputReadStart(PINPUT_READ Read, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length);
VOID NTAPI InputReadWait(PINPUT_READ Read);
PFILE_OBJECT NTAPI InputReadDetach(PINPUT_READ Read);
VOID NTAPI InputReadFree(PINPUT_READ Read);

/* Device files of the raw input thread that close for their device's removal */
typedef struct _INPUT_HOLD
{
    KMUTEX Lock;
    FAST_MUTEX QueueLock;
    LIST_ENTRY Requests;
    LIST_ENTRY Targets;
    PKEVENT Wake;
} INPUT_HOLD, *PINPUT_HOLD;

typedef struct _INPUT_HOLD_FILE
{
    HANDLE Handle;
    INPUT_READ Read;
    PKEVENT ReadEvent;
    struct _INPUT_HOLD_TARGET *Target;
    BOOLEAN Closed;
} INPUT_HOLD_FILE, *PINPUT_HOLD_FILE;

typedef VOID (NTAPI *PINPUT_HOLD_ENDED)(PVOID Owner, PINPUT_HOLD_FILE File, PCUNICODE_STRING Path, BOOLEAN Reopen,
                                        PVOID Context);

VOID NTAPI InputHoldInitialize(PINPUT_HOLD Hold, PKEVENT Wake);
NTSTATUS NTAPI InputHoldOpen(PINPUT_HOLD_FILE File, PUNICODE_STRING Path, ACCESS_MASK DesiredAccess, ULONG ShareAccess);
NTSTATUS NTAPI InputHoldIoctl(PINPUT_HOLD_FILE File, ULONG IoControlCode, PVOID Buffer, ULONG Length);
VOID NTAPI InputHoldFollow(PINPUT_HOLD Hold, PINPUT_HOLD_FILE File, PCUNICODE_STRING Path, PVOID Owner,
                           PDRIVER_OBJECT DriverObject);
NTSTATUS NTAPI InputHoldRead(PINPUT_HOLD Hold, PINPUT_HOLD_FILE File, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length);
VOID NTAPI InputHoldClose(PINPUT_HOLD Hold, PINPUT_HOLD_FILE File);
VOID NTAPI InputHoldProcessRequests(PINPUT_HOLD Hold, PINPUT_HOLD_ENDED Ended, PVOID Context);
VOID NTAPI InputHoldStop(PINPUT_HOLD Hold);

/* HID consumer controls */
#define HIDINPUT_MAX_DEVICES 8
#define HIDINPUT_MAX_RAW_DEVICES 16
struct _HID_COLLECTION_INFORMATION;
struct _HIDP_PREPARSED_DATA;
struct _HIDP_CAPS;
NTSTATUS NTAPI HidInputQueryCollection(PUNICODE_STRING Path, struct _HID_COLLECTION_INFORMATION *Information,
                                       struct _HIDP_PREPARSED_DATA **PreparsedData, struct _HIDP_CAPS *Caps);
VOID NTAPI HidInputRawInputChanged(VOID);
VOID NTAPI HidInputWaitRawInput(VOID);
NTSTATUS NTAPI InitHidInputImpl(PDRIVER_OBJECT DriverObject);
VOID NTAPI HidInputStart(VOID);
VOID NTAPI HidInputStop(VOID);
ULONG NTAPI HidInputPrepareWait(PVOID *WaitObjects, PULONG WaitCount);
BOOLEAN NTAPI HidInputSignaled(PVOID Object);
BOOLEAN NTAPI HidInputProcess(VOID);

/* Touch screens */
#define TOUCHINPUT_MAX_DEVICES 4
typedef struct _TOUCH_CONTACT
{
    ULONG ContactId;
    ULONG X;
    ULONG Y;
    BOOLEAN InContact;
    BOOLEAN Confidence;
    BOOLEAN Screen;
} TOUCH_CONTACT, *PTOUCH_CONTACT;
struct _POINTER_TOUCH_SOURCE;
NTSTATUS NTAPI InitTouchInputImpl(PDRIVER_OBJECT DriverObject);
VOID NTAPI TouchInputStart(VOID);
VOID NTAPI TouchInputStop(VOID);
ULONG NTAPI TouchInputPrepareWait(PVOID *WaitObjects, PULONG WaitCount);
BOOLEAN NTAPI TouchInputSignaled(PVOID Object);
BOOLEAN NTAPI TouchInputProcess(VOID);
NTSTATUS NTAPI TouchInputQueryCollection(PCUNICODE_STRING Path, struct _HID_COLLECTION_INFORMATION *Information,
                                         struct _HIDP_PREPARSED_DATA **PreparsedData, struct _HIDP_CAPS *Caps);
BOOLEAN NTAPI TouchInputSetRawTarget(PCUNICODE_STRING Path, HANDLE hDevice);
VOID NTAPI TouchInputClearRawTarget(HANDLE hDevice);
struct _POINTER_TOUCH_SOURCE * NTAPI PointerCreateTouchSource(ULONG Capacity);
VOID NTAPI PointerDestroyTouchSource(struct _POINTER_TOUCH_SOURCE *Source);
VOID NTAPI PointerProcessTouchFrame(struct _POINTER_TOUCH_SOURCE *Source, const TOUCH_CONTACT *Contacts, ULONG Count);
VOID FASTCALL co_PointerRouteMessage(PTHREADINFO pti, MSG *Msg, LONG_PTR ExtraInfo);
VOID FASTCALL PointerDefWindowProc(PWND Wnd, UINT Msg, WPARAM wParam);
BOOLEAN FASTCALL co_PointerMouseToSink(PWND TopLevel, PWND Window, const MSG *Msg, LONG_PTR ExtraInfo);
BOOL FASTCALL PointerGetInputTransform(UINT32 PointerId, INPUT_TRANSFORM *Transform);
BOOLEAN FASTCALL PointerHasFrame(PTHREADINFO pti, UINT32 PointerId);
BOOLEAN FASTCALL PointerSeenByWindow(PTHREADINFO pti, const MSG *Msg, LONG_PTR ExtraInfo, BOOLEAN Remove);
NTSTATUS InputSinkReference(_In_ HANDLE SinkHandle, _Out_ PVOID *Sink);
HWND InputSinkGetMouseWindow(_In_ PVOID Object);
BOOL FASTCALL PointerGetTouchInfoList(UINT32 PointerId, ULONG PointerType, SIZE_T EntrySize, PULONG EntriesCount,
                                      PULONG PointerCount, PVOID PointerInfo);
BOOL FASTCALL PointerGetRawData(UINT32 PointerId, UINT32 PropertiesCount, const POINTER_DEVICE_PROPERTY *Properties, PLONG Values);
BOOL FASTCALL PointerInitializeTouchInjection(PPROCESSINFO ppi, UINT32 MaxCount, DWORD Mode);
BOOL FASTCALL PointerInjectTouchInput(PPROCESSINFO ppi, UINT32 Count, const POINTER_TOUCH_INFO *Contacts);
VOID FASTCALL PointerCleanupProcess(PPROCESSINFO ppi);
BOOL NTAPI UserSendTouchMouseInput(MOUSEINPUT *pmi);

/* IMM */
UINT FASTCALL IntImmProcessKey(
    _In_ PUSER_MESSAGE_QUEUE MessageQueue,
    _In_ PWND pWnd,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam);
VOID FASTCALL IntFreeImeHotKeys(VOID);

extern DWORD gSystemFS;
extern UINT gSystemCPCharSet; 
extern PTHREADINFO ptiRawInput;
extern BYTE gafAsyncKeyState[256 * 2 / 8]; // 2 bits per key

#define GET_KS_BYTE(vk) ((vk) * 2 / 8)
#define GET_KS_DOWN_BIT(vk) (1 << (((vk) % 4)*2))
#define GET_KS_LOCK_BIT(vk) (1 << (((vk) % 4)*2 + 1))
#define IS_KEY_DOWN(ks, vk) (((ks)[GET_KS_BYTE(vk)] & GET_KS_DOWN_BIT(vk)) ? TRUE : FALSE)
#define IS_KEY_LOCKED(ks, vk) (((ks)[GET_KS_BYTE(vk)] & GET_KS_LOCK_BIT(vk)) ? TRUE : FALSE)
#define SET_KEY_DOWN(ks, vk, down) (ks)[GET_KS_BYTE(vk)] = ((down) ? \
                                                            ((ks)[GET_KS_BYTE(vk)] | GET_KS_DOWN_BIT(vk)) : \
                                                            ((ks)[GET_KS_BYTE(vk)] & ~GET_KS_DOWN_BIT(vk)))
#define SET_KEY_LOCKED(ks, vk, down) (ks)[GET_KS_BYTE(vk)] = ((down) ? \
                                                              ((ks)[GET_KS_BYTE(vk)] | GET_KS_LOCK_BIT(vk)) : \
                                                              ((ks)[GET_KS_BYTE(vk)] & ~GET_KS_LOCK_BIT(vk)))

extern PKL gspklBaseLayout;
extern HKL ghKLSentToShell;
extern KEYBOARD_ATTRIBUTES gKeyboardInfo;
