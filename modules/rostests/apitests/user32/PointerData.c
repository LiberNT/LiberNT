/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the pointer history, transform and device data functions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static BOOL (WINAPI *pGetPointerDeviceProperties)(HANDLE, UINT32 *, POINTER_DEVICE_PROPERTY *);
static BOOL (WINAPI *pGetPointerFramePenInfoHistory)(UINT32, UINT32 *, UINT32 *, POINTER_PEN_INFO *);
static BOOL (WINAPI *pGetPointerFrameTouchInfoHistory)(UINT32, UINT32 *, UINT32 *, POINTER_TOUCH_INFO *);
static BOOL (WINAPI *pGetPointerFrameInfoHistory)(UINT32, UINT32 *, UINT32 *, POINTER_INFO *);
static BOOL (WINAPI *pGetPointerInputTransform)(UINT32, UINT32, void *);
static BOOL (WINAPI *pGetRawPointerDeviceData)(UINT32, UINT32, UINT32, POINTER_DEVICE_PROPERTY *, LONG *);
static BOOL (WINAPI *pInitializeTouchInjection)(UINT32, DWORD);
static BOOL (WINAPI *pInjectTouchInput)(UINT32, const POINTER_TOUCH_INFO *);

#define CONTACT 3

static UINT Messages;

#define CHECK_FAILURE(Call, Error) \
    do \
    { \
        SetLastError(0xbeef); \
        ok((Call) == FALSE, #Call " succeeded\n"); \
        ok(GetLastError() == (Error), #Call " set the error %lu\n", GetLastError()); \
    } while (0)

#define CHECK_SUCCESS(Call) \
    do \
    { \
        SetLastError(0xbeef); \
        ok((Call) == TRUE, #Call " failed with %lu\n", GetLastError()); \
        ok(GetLastError() == 0xbeef, #Call " set the error %lu\n", GetLastError()); \
    } while (0)

static void TestUnknownPointer(UINT32 Id)
{
    static BYTE Buffer[4096];
    POINTER_DEVICE_PROPERTY *Property = (POINTER_DEVICE_PROPERTY *)Buffer;
    LONG *Values = (LONG *)(Buffer + 512);
    UINT32 Entries = 1, Pointers = 1;

    CHECK_FAILURE(pGetPointerFramePenInfoHistory(Id, &Entries, &Pointers, (POINTER_PEN_INFO *)Buffer), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerFramePenInfoHistory(Id, &Entries, &Pointers, NULL), ERROR_INVALID_PARAMETER);
    Entries = 0;
    CHECK_FAILURE(pGetPointerFramePenInfoHistory(Id, &Entries, &Pointers, NULL), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerFramePenInfoHistory(Id, NULL, &Pointers, NULL), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerFramePenInfoHistory(Id, &Entries, NULL, NULL), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerInputTransform(Id, 1, Buffer), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerInputTransform(Id, 0, Buffer), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerInputTransform(Id, 1, NULL), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerInputTransform(Id, 0x10000000, Buffer), ERROR_INVALID_PARAMETER);
    ZeroMemory(Buffer, sizeof(Buffer));
    CHECK_FAILURE(pGetRawPointerDeviceData(Id, 1, 1, Property, Values), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetRawPointerDeviceData(Id, 0, 1, Property, Values), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetRawPointerDeviceData(Id, 1, 0, Property, Values), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetRawPointerDeviceData(Id, 1, 1, NULL, Values), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetRawPointerDeviceData(Id, 1, 1, Property, NULL), ERROR_INVALID_PARAMETER);
}

static void TestDeviceErrors(void)
{
    POINTER_DEVICE_PROPERTY Properties[4];
    UINT32 Count = 0;

    CHECK_FAILURE(pGetPointerDeviceProperties(NULL, &Count, NULL), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerDeviceProperties((HANDLE)0x10001, NULL, NULL), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerDeviceProperties((HANDLE)0x10001, &Count, NULL), ERROR_INVALID_HANDLE);
    Count = 4;
    CHECK_FAILURE(pGetPointerDeviceProperties((HANDLE)0x10001, &Count, NULL), ERROR_INVALID_HANDLE);
    CHECK_FAILURE(pGetPointerDeviceProperties((HANDLE)0x10001, &Count, Properties), ERROR_INVALID_HANDLE);
    ok_int(Count, 4);
}

static void CheckTouchDevice(HANDLE Device)
{
    static const struct
    {
        UINT16 Page, Usage;
        UINT32 Unit, Exponent;
    } Expected[] =
    {
        { 0x0d, 0x51, 0x33, 14 }, { 0x0d, 0x3f, 0x33, 14 }, { 0x0d, 0x48, 0x33, 14 }, { 0x0d, 0x49, 0x33, 14 },
        { 0x0d, 0x30, 0x33, 14 }, { 0x01, 0x30, 0x33, 14 }, { 0x01, 0x31, 0x33, 14 }, { 0xff00, 0xcf, 0, 0 },
        { 0x0d, 0x42, 0, 0 }, { 0x0d, 0x32, 0, 0 }
    };
    static const LONG LogicalMaximum[] = { 1, 359, 32768, 32768, 1024, 0, 0, 1, 1, 1 };
    POINTER_DEVICE_PROPERTY Properties[16];
    UINT32 Count = 0, i;

    CHECK_SUCCESS(pGetPointerDeviceProperties(Device, &Count, NULL));
    ok_int(Count, 10);
    Count = 3;
    CHECK_FAILURE(pGetPointerDeviceProperties(Device, &Count, Properties), ERROR_INSUFFICIENT_BUFFER);
    ok_int(Count, 10);
    Count = _countof(Properties);
    ZeroMemory(Properties, sizeof(Properties));
    CHECK_SUCCESS(pGetPointerDeviceProperties(Device, &Count, Properties));
    ok_int(Count, 10);
    for (i = 0; i < min(Count, 10); i++)
    {
        LONG Maximum = LogicalMaximum[i];

        if (i == 5)
            Maximum = GetSystemMetrics(SM_CXSCREEN);
        if (i == 6)
            Maximum = GetSystemMetrics(SM_CYSCREEN);
        ok(Properties[i].usagePageId == Expected[i].Page && Properties[i].usageId == Expected[i].Usage,
           "property %u is 0x%x/0x%x\n", i, Properties[i].usagePageId, Properties[i].usageId);
        ok(Properties[i].logicalMin == 0 && Properties[i].logicalMax == Maximum, "property %u: logical %d..%d\n", i,
           Properties[i].logicalMin, Properties[i].logicalMax);
        ok(Properties[i].unit == Expected[i].Unit && Properties[i].unitExponent == Expected[i].Exponent,
           "property %u: unit 0x%x, exponent %u\n", i, Properties[i].unit, Properties[i].unitExponent);
        ok(Properties[i].physicalMin == 0 && (Properties[i].physicalMax > 0) == (Expected[i].Unit != 0),
           "property %u: physical %d..%d\n", i, Properties[i].physicalMin, Properties[i].physicalMax);
    }
}

static void CheckTouchPointer(UINT32 Id, UINT Message, POINT Expected)
{
    POINTER_TOUCH_INFO Touch[4];
    POINTER_PEN_INFO Pen[4];
    POINTER_INFO Information[4];
    POINTER_DEVICE_PROPERTY Properties[16];
    UINT32 Entries, Pointers, Count = _countof(Properties);
    LONG Values[32];
    RECT Device = { 0 }, Display = { 0 };
    BYTE Transform[256];

    Entries = Pointers = 1;
    CHECK_SUCCESS(pGetPointerFrameInfoHistory(Id, &Entries, &Pointers, Information));
    ok(Entries == 1 && Pointers == 1, "%u entries of %u pointers\n", Entries, Pointers);
    ok(Information[0].pointerType == PT_TOUCH && Information[0].pointerId == Id, "type %lu id %u\n",
       Information[0].pointerType, Information[0].pointerId);
    ok(Information[0].sourceDevice != NULL && Information[0].sourceDevice != INVALID_HANDLE_VALUE, "device %p\n",
       Information[0].sourceDevice);
    ok(Information[0].historyCount == 1, "%u entries in the history\n", Information[0].historyCount);
    ok(Information[0].ptPixelLocation.x == Expected.x && Information[0].ptPixelLocation.y == Expected.y, "at %ld,%ld\n",
       Information[0].ptPixelLocation.x, Information[0].ptPixelLocation.y);
    ok(GetPointerDeviceRects(Information[0].sourceDevice, &Device, &Display), "error %lu\n", GetLastError());
    ok(Information[0].ptHimetricLocation.x == MulDiv(Expected.x, Device.right, Display.right) &&
       Information[0].ptHimetricLocation.y == MulDiv(Expected.y, Device.bottom, Display.bottom),
       "himetric %ld,%ld on a device of %ldx%ld\n", Information[0].ptHimetricLocation.x, Information[0].ptHimetricLocation.y,
       Device.right, Device.bottom);

    Entries = Pointers = 0;
    CHECK_SUCCESS(pGetPointerFrameInfoHistory(Id, &Entries, &Pointers, NULL));
    ok(Entries == 1 && Pointers == 1, "%u entries of %u pointers\n", Entries, Pointers);
    Entries = Pointers = 1;
    CHECK_SUCCESS(pGetPointerFrameTouchInfoHistory(Id, &Entries, &Pointers, Touch));

    Entries = 1;
    Pointers = 4;
    CHECK_FAILURE(pGetPointerFramePenInfoHistory(Id, &Entries, &Pointers, Pen), ERROR_DATATYPE_MISMATCH);
    Entries = Pointers = 0;
    CHECK_FAILURE(pGetPointerFramePenInfoHistory(Id, &Entries, &Pointers, NULL), ERROR_DATATYPE_MISMATCH);
    Entries = 1;
    CHECK_FAILURE(pGetPointerFramePenInfoHistory(Id, &Entries, &Pointers, Pen), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerFramePenInfoHistory(Id, NULL, &Pointers, Pen), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerFramePenInfoHistory(Id, &Entries, NULL, Pen), ERROR_INVALID_PARAMETER);

    FillMemory(Transform, sizeof(Transform), 0xcc);
    CHECK_FAILURE(pGetPointerInputTransform(Id, 1, Transform), ERROR_NO_DATA);
    ok(Transform[0] == 0xcc, "a transform was written\n");
    CHECK_FAILURE(pGetPointerInputTransform(Id, 0, Transform), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerInputTransform(Id, 1, NULL), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetPointerInputTransform(Id, 2, Transform), ERROR_NO_DATA);

    CheckTouchDevice(Information[0].sourceDevice);
    if (!pGetPointerDeviceProperties(Information[0].sourceDevice, &Count, Properties))
        return;
    FillMemory(Values, sizeof(Values), 0xcc);
    CHECK_SUCCESS(pGetRawPointerDeviceData(Id, 1, Count, Properties, Values));
    ok(Values[0] == CONTACT && Values[5] == Expected.x && Values[6] == Expected.y, "contact %ld at %ld,%ld\n", Values[0], Values[5],
       Values[6]);
    ok(Values[8] == (Message != WM_POINTERUP) && Values[9] == (Message != WM_POINTERUP), "tip %ld, in range %ld\n", Values[8], Values[9]);
    CHECK_FAILURE(pGetRawPointerDeviceData(Id, 0, Count, Properties, Values), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetRawPointerDeviceData(Id, 1, 0, Properties, Values), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetRawPointerDeviceData(Id, 1, Count, NULL, Values), ERROR_INVALID_PARAMETER);
    CHECK_FAILURE(pGetRawPointerDeviceData(Id, 1, Count, Properties, NULL), ERROR_INVALID_PARAMETER);
    Properties[0].usagePageId = 0x1234;
    CHECK_SUCCESS(pGetRawPointerDeviceData(Id, 1, 1, Properties, Values));
}

static const POINT DownAt = { 200, 220 }, MoveTo = { 250, 260 };

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM First, LPARAM Second)
{
    if (Message == WM_POINTERDOWN || Message == WM_POINTERUPDATE || Message == WM_POINTERUP)
    {
        Messages |= 1u << (Message - WM_POINTERUPDATE);
        winetest_push_context("message 0x%x", Message);
        CheckTouchPointer(GET_POINTERID_WPARAM(First), Message, Message == WM_POINTERDOWN ? DownAt : MoveTo);
        winetest_pop_context();
        return 0;
    }
    return DefWindowProcW(Window, Message, First, Second);
}

static void PumpMessages(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static void Inject(POINTER_FLAGS Flags, POINT Where)
{
    POINTER_TOUCH_INFO Touch = { { 0 } };

    Touch.pointerInfo.pointerType = PT_TOUCH;
    Touch.pointerInfo.pointerId = CONTACT;
    Touch.pointerInfo.pointerFlags = Flags;
    Touch.pointerInfo.ptPixelLocation = Where;
    ok(pInjectTouchInput(1, &Touch), "injection of 0x%x failed with %lu\n", Flags, GetLastError());
}

START_TEST(PointerData)
{
    HMODULE Module = GetModuleHandleW(L"user32.dll");
    HRESULT (WINAPI *pDwmFlush)(void) = (void *)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WNDCLASSW Class = { 0 };
    HWND Window;
    MSG Message;

#define LOAD(Name) \
    p##Name = (void *)GetProcAddress(Module, #Name); \
    ok(p##Name != NULL, #Name " is missing\n"); \
    if (!p##Name) \
        return;

    LOAD(GetPointerDeviceProperties)
    LOAD(GetPointerFramePenInfoHistory)
    LOAD(GetPointerFrameTouchInfoHistory)
    LOAD(GetPointerFrameInfoHistory)
    LOAD(GetPointerInputTransform)
    LOAD(GetRawPointerDeviceData)
    LOAD(InitializeTouchInjection)
    LOAD(InjectTouchInput)

    TestUnknownPointer(0);
    TestUnknownPointer(1);
    TestUnknownPointer(0x55);
    TestDeviceErrors();

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"PointerDataTest";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 100, 100, 400, 300, NULL, NULL,
                             Class.hInstance, NULL);
    ok(Window != NULL, "error %lu\n", GetLastError());
    SetForegroundWindow(Window);
    PumpMessages();
    /* A touch goes to the window that the compositor showed last at its place */
    if (pDwmFlush)
    {
        pDwmFlush();
        pDwmFlush();
    }
    if (!pInitializeTouchInjection(4, TOUCH_FEEDBACK_NONE))
    {
        skip("Touch injection is not available, error %lu\n", GetLastError());
    }
    else
    {
        /* Windows cancels a contact that gets no frames, so the checks start after the last injection */
        Inject(POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT, DownAt);
        Inject(POINTER_FLAG_UPDATE | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT, MoveTo);
        Inject(POINTER_FLAG_UP, MoveTo);
        while (Messages != 7 && GetMessageW(&Message, NULL, 0, 0) > 0)
            DispatchMessageW(&Message);
        ok(Messages == 7, "messages 0x%x arrived\n", Messages);
    }
    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
