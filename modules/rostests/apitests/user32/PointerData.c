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
static BOOL (WINAPI *pGetPointerFrameTouchInfo)(UINT32, UINT32 *, POINTER_TOUCH_INFO *);
static BOOL (WINAPI *pGetPointerFrameInfo)(UINT32, UINT32 *, POINTER_INFO *);
static BOOL (WINAPI *pGetPointerFrameInfoHistory)(UINT32, UINT32 *, UINT32 *, POINTER_INFO *);
static BOOL (WINAPI *pGetPointerInputTransform)(UINT32, UINT32, void *);
static BOOL (WINAPI *pGetRawPointerDeviceData)(UINT32, UINT32, UINT32, POINTER_DEVICE_PROPERTY *, LONG *);
static BOOL (WINAPI *pInitializeTouchInjection)(UINT32, DWORD);
static BOOL (WINAPI *pInjectTouchInput)(UINT32, const POINTER_TOUCH_INFO *);

#define CONTACT 3

#define ALL_VALUES (TOUCH_MASK_CONTACTAREA | TOUCH_MASK_ORIENTATION | TOUCH_MASK_PRESSURE)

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
static const POINT FingerAt[] = { { 180, 200 }, { 330, 290 } };
static UINT Fingers;
static UINT Frames;

static const struct
{
    const char *Name;
    TOUCH_MASK Mask;
    RECT Area;
    UINT32 Orientation, Pressure;
    RECT ExpectedArea;
    UINT32 ExpectedOrientation, ExpectedPressure;
} Contacts[] =
{
    { "no values", 0, { 196, 215, 204, 225 }, 40, 300, { 200, 220, 200, 220 }, 0, 0 },
    { "area", TOUCH_MASK_CONTACTAREA, { 196, 215, 204, 225 }, 360, 300, { 196, 215, 204, 225 }, 0, 0 },
    { "orientation", TOUCH_MASK_ORIENTATION, { 196, 215, 204, 225 }, 40, 300, { 200, 220, 200, 220 }, 40, 0 },
    { "orientation 1", TOUCH_MASK_ORIENTATION, { 196, 215, 204, 225 }, 1, 300, { 200, 220, 200, 220 }, 1, 0 },
    { "orientation 180", TOUCH_MASK_ORIENTATION, { 196, 215, 204, 225 }, 180, 300, { 200, 220, 200, 220 }, 180, 0 },
    { "orientation 357", TOUCH_MASK_ORIENTATION, { 196, 215, 204, 225 }, 357, 300, { 200, 220, 200, 220 }, 357, 0 },
    { "orientation 358", TOUCH_MASK_ORIENTATION, { 196, 215, 204, 225 }, 358, 300, { 200, 220, 200, 220 }, 358, 0 },
    { "last orientation", TOUCH_MASK_ORIENTATION, { 196, 215, 204, 225 }, 359, 300, { 200, 220, 200, 220 }, 360, 0 },
    { "pressure", TOUCH_MASK_PRESSURE, { 196, 215, 204, 225 }, 40, 300, { 200, 220, 200, 220 }, 0, 300 },
    { "odd area", ALL_VALUES, { 196, 215, 205, 226 }, 0, 0, { 196, 215, 204, 225 }, 0, 0 },
    { "one pixel", ALL_VALUES, { 200, 220, 201, 221 }, 1, 1, { 200, 220, 201, 221 }, 1, 1 },
    { "one pixel wide", ALL_VALUES, { 200, 215, 201, 225 }, 1, 1, { 200, 215, 201, 225 }, 1, 1 },
    { "area elsewhere", ALL_VALUES, { 210, 230, 220, 240 }, 90, 512, { 195, 215, 205, 225 }, 90, 512 },
    { "empty area", ALL_VALUES, { 0, 0, 0, 0 }, 90, 512, { 200, 220, 200, 220 }, 90, 512 },
    { "inverted area", ALL_VALUES, { 204, 225, 196, 215 }, 90, 512, { 196, 215, 204, 225 }, 90, 512 },
    { "large area", ALL_VALUES, { -100, 130, 500, 310 }, 90, 512, { -100, 130, 500, 310 }, 90, 512 },
    { "too much pressure", ALL_VALUES, { 196, 215, 204, 225 }, 90, 1025, { 196, 215, 204, 225 }, 90, 1024 },
    { "unknown mask", 8, { 196, 215, 204, 225 }, 90, 512, { 200, 220, 200, 220 }, 0, 0 },
};
static UINT Contact = _countof(Contacts);

static void FillFinger(POINTER_TOUCH_INFO *Touch, UINT Finger, POINTER_FLAGS Flags)
{
    ZeroMemory(Touch, sizeof(*Touch));
    Touch->pointerInfo.pointerType = PT_TOUCH;
    Touch->pointerInfo.pointerId = Finger;
    Touch->pointerInfo.pointerFlags = Flags;
    Touch->pointerInfo.ptPixelLocation = FingerAt[Finger];
    Touch->touchMask = ALL_VALUES;
    SetRect(&Touch->rcContact, FingerAt[Finger].x - 4, FingerAt[Finger].y - 5, FingerAt[Finger].x + 4, FingerAt[Finger].y + 5);
    Touch->orientation = 40 + Finger * 50;
    Touch->pressure = 300 + Finger * 300;
}

static void CheckFinger(const POINTER_TOUCH_INFO *Touch, HWND Window, UINT32 FrameId)
{
    const POINTER_INFO *Information = &Touch->pointerInfo;
    UINT Finger = Information->ptPixelLocation.x == FingerAt[1].x ? 1 : 0;
    POINTER_TOUCH_INFO Expected;

    FillFinger(&Expected, Finger, 0);
    winetest_push_context("finger %u", Finger);
    ok_int(Information->pointerType, PT_TOUCH);
    ok_int(Information->frameId, FrameId);
    ok(Information->hwndTarget == Window, "the target is %p, not %p\n", Information->hwndTarget, Window);
    ok(Information->ptPixelLocation.x == FingerAt[Finger].x && Information->ptPixelLocation.y == FingerAt[Finger].y, "at %ld,%ld\n",
       Information->ptPixelLocation.x, Information->ptPixelLocation.y);
    ok(Information->pointerFlags & POINTER_FLAG_DOWN, "flags 0x%x\n", Information->pointerFlags);
    ok_int(Information->historyCount, 1);
    ok(Information->PerformanceCount != 0, "no performance count\n");
    ok_int(Information->ButtonChangeType, POINTER_CHANGE_FIRSTBUTTON_DOWN);
    ok(PtInRect(&Touch->rcContact, FingerAt[Finger]), "contact %s\n", wine_dbgstr_rect(&Touch->rcContact));
    ok_int(Touch->touchMask, Expected.touchMask);
    ok(EqualRect(&Touch->rcContact, &Expected.rcContact), "contact %s\n", wine_dbgstr_rect(&Touch->rcContact));
    ok_int(Touch->orientation, Expected.orientation);
    ok_int(Touch->pressure, Expected.pressure);
    winetest_pop_context();
}

static void CheckTouchFrame(HWND Window, UINT32 Id)
{
    POINTER_TOUCH_INFO Touch[3], History[3], Unused;
    POINTER_INFO Information[3];
    UINT32 Entries, Pointers = 0, Capacity, i;

    CHECK_SUCCESS(pGetPointerFrameTouchInfo(Id, &Pointers, NULL));
    ok_int(Pointers, Fingers);

    FillMemory(Touch, sizeof(Touch), 0xcc);
    Pointers = _countof(Touch);
    CHECK_SUCCESS(pGetPointerFrameTouchInfo(Id, &Pointers, Touch));
    ok_int(Pointers, Fingers);
    if (Pointers != Fingers)
        return;
    ok(Touch[0].pointerInfo.pointerId != Touch[1].pointerInfo.pointerId, "both have the id %u\n", Touch[0].pointerInfo.pointerId);
    ok(Touch[0].pointerInfo.ptPixelLocation.x != Touch[1].pointerInfo.ptPixelLocation.x, "both are at %ld\n",
       Touch[0].pointerInfo.ptPixelLocation.x);
    for (i = 0; i < Fingers; i++)
        CheckFinger(&Touch[i], Window, Touch[0].pointerInfo.frameId);

    FillMemory(&Unused, sizeof(Unused), 0xcc);
    for (Capacity = 1; Capacity <= Fingers; Capacity++)
    {
        winetest_push_context("%u of %u", Capacity, Fingers);
        FillMemory(History, sizeof(History), 0xcc);
        FillMemory(Information, sizeof(Information), 0xcc);
        Pointers = Capacity;
        CHECK_SUCCESS(pGetPointerFrameTouchInfo(Id, &Pointers, History));
        ok_int(Pointers, Fingers);
        Pointers = Capacity;
        CHECK_SUCCESS(pGetPointerFrameInfo(Id, &Pointers, Information));
        ok_int(Pointers, Fingers);
        for (i = 0; i < _countof(Touch); i++)
        {
            const POINTER_TOUCH_INFO *Expected = i < Capacity ? &Touch[i] : &Unused;

            ok(!memcmp(&History[i], Expected, sizeof(*Expected)), "touch %u has the id %u, not %u\n", i,
               History[i].pointerInfo.pointerId, Expected->pointerInfo.pointerId);
            ok(!memcmp(&Information[i], &Expected->pointerInfo, sizeof(Information[i])),
               "pointer %u has the id %u, not %u\n", i, Information[i].pointerId, Expected->pointerInfo.pointerId);
        }

        FillMemory(History, sizeof(History), 0xcc);
        Entries = 1;
        Pointers = Capacity;
        CHECK_SUCCESS(pGetPointerFrameTouchInfoHistory(Id, &Entries, &Pointers, History));
        ok(Entries == 1 && Pointers == Fingers, "%u entries of %u pointers\n", Entries, Pointers);
        for (i = 0; i < _countof(Touch); i++)
        {
            ok(!memcmp(&History[i], i < Capacity ? &Touch[i] : &Unused, sizeof(Unused)),
               "entry %u has the id %u\n", i, History[i].pointerInfo.pointerId);
        }
        winetest_pop_context();
    }

    FillMemory(History, sizeof(History), 0xcc);
    FillMemory(Information, sizeof(Information), 0xcc);
    Entries = 1;
    Pointers = _countof(History);
    CHECK_SUCCESS(pGetPointerFrameTouchInfoHistory(Id, &Entries, &Pointers, History));
    ok(Entries == 1 && Pointers == Fingers, "%u entries of %u pointers\n", Entries, Pointers);
    Entries = 1;
    Pointers = _countof(Information);
    CHECK_SUCCESS(pGetPointerFrameInfoHistory(Id, &Entries, &Pointers, Information));
    ok(Entries == 1 && Pointers == Fingers, "%u entries of %u pointers\n", Entries, Pointers);
    for (i = 0; i < Fingers; i++)
    {
        ok(!memcmp(&History[i], &Touch[i], sizeof(Touch[i])), "the history of pointer %u is different\n", i);
        ok(!memcmp(&Information[i], &Touch[i].pointerInfo, sizeof(Information[i])), "pointer %u is different\n", i);
    }
}

static void CheckContact(UINT32 Id)
{
    POINTER_TOUCH_INFO Touch;
    UINT32 Pointers = 1;

    CHECK_SUCCESS(pGetPointerFrameTouchInfo(Id, &Pointers, &Touch));
    ok_int(Touch.touchMask, ALL_VALUES);
    ok(EqualRect(&Touch.rcContact, &Contacts[Contact].ExpectedArea), "contact %s\n",
       wine_dbgstr_rect(&Touch.rcContact));
    ok(EqualRect(&Touch.rcContactRaw, &Contacts[Contact].ExpectedArea), "raw contact %s\n",
       wine_dbgstr_rect(&Touch.rcContactRaw));
    ok_int(Touch.orientation, Contacts[Contact].ExpectedOrientation);
    ok_int(Touch.pressure, Contacts[Contact].ExpectedPressure);
}

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM First, LPARAM Second)
{
    if (Contact < _countof(Contacts) && (Message == WM_POINTERDOWN || Message == WM_POINTERUP))
    {
        Messages++;
        winetest_push_context("%s, message 0x%x", Contacts[Contact].Name, Message);
        CheckContact(GET_POINTERID_WPARAM(First));
        winetest_pop_context();
        return 0;
    }
    if (Fingers && Message == WM_POINTERDOWN)
    {
        Frames++;
        CheckTouchFrame(Window, GET_POINTERID_WPARAM(First));
        return 0;
    }
    if (Fingers && Message == WM_POINTERUP)
    {
        Messages++;
        return 0;
    }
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

static void InjectFingers(POINTER_FLAGS Flags)
{
    POINTER_TOUCH_INFO Touch[_countof(FingerAt)];
    UINT i;

    for (i = 0; i < Fingers; i++)
        FillFinger(&Touch[i], i, Flags);
    ok(pInjectTouchInput(Fingers, Touch), "injection of 0x%x failed with %lu\n", Flags, GetLastError());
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

static void FillContact(POINTER_TOUCH_INFO *Touch, POINTER_FLAGS Flags)
{
    ZeroMemory(Touch, sizeof(*Touch));
    Touch->pointerInfo.pointerType = PT_TOUCH;
    Touch->pointerInfo.pointerId = CONTACT;
    Touch->pointerInfo.pointerFlags = Flags;
    Touch->pointerInfo.ptPixelLocation = DownAt;
    Touch->touchMask = Contacts[Contact].Mask;
    Touch->rcContact = Contacts[Contact].Area;
    Touch->orientation = Contacts[Contact].Orientation;
    Touch->pressure = Contacts[Contact].Pressure;
}

static void WaitForMessages(UINT Count)
{
    DWORD End = GetTickCount() + 10000;
    LONG Remaining;
    MSG Message;

    for (;;)
    {
        while (Messages != Count && PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        if (Messages == Count)
            return;
        Remaining = (LONG)(End - GetTickCount());
        if (Remaining <= 0 || MsgWaitForMultipleObjects(0, NULL, FALSE, Remaining, QS_ALLINPUT) != WAIT_OBJECT_0)
            break;
    }
    ok(FALSE, "only messages %#x of %#x arrived\n", Messages, Count);
}

static void TestContactValues(void)
{
    POINTER_TOUCH_INFO Down, Up;

    for (Contact = 0; Contact < _countof(Contacts); Contact++)
    {
        winetest_push_context("%s", Contacts[Contact].Name);
        FillContact(&Down, POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT);
        FillContact(&Up, POINTER_FLAG_UP);
        Messages = 0;
        CHECK_SUCCESS(pInjectTouchInput(1, &Down));
        CHECK_SUCCESS(pInjectTouchInput(1, &Up));
        winetest_pop_context();
        WaitForMessages(2);
    }

    Down.touchMask = TOUCH_MASK_ORIENTATION;
    Down.orientation = 360;
    CHECK_FAILURE(pInjectTouchInput(1, &Down), ERROR_INVALID_PARAMETER);
}

START_TEST(PointerData)
{
    HMODULE Module = GetModuleHandleW(L"user32.dll");
    HRESULT (WINAPI *pDwmFlush)(void) = (void *)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WNDCLASSW Class = { 0 };
    HWND Window;

#define LOAD(Name) \
    p##Name = (void *)GetProcAddress(Module, #Name); \
    ok(p##Name != NULL, #Name " is missing\n"); \
    if (!p##Name) \
        return;

    LOAD(GetPointerDeviceProperties)
    LOAD(GetPointerFramePenInfoHistory)
    LOAD(GetPointerFrameTouchInfoHistory)
    LOAD(GetPointerFrameTouchInfo)
    LOAD(GetPointerFrameInfo)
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
        WaitForMessages(7);
        ok(Messages == 7, "messages 0x%x arrived\n", Messages);

        TestContactValues();
        /* Windows 11 delivers no frame of three or more injected contacts to the window */
        Fingers = _countof(FingerAt);
        Frames = Messages = 0;
        InjectFingers(POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT);
        InjectFingers(POINTER_FLAG_UP);
        WaitForMessages(Fingers);
        ok_int(Frames, Fingers);
    }
    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
