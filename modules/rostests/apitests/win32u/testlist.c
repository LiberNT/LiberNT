
#define STANDALONE
#include <apitest.h>

extern void func_DibSectionFormats(void);
extern void func_GetDIBitsCoreTable(void);
extern void func_NtGdiArcInternal(void);
extern void func_NtGdiBitBlt(void);
extern void func_NtGdiCombineRgn(void);
extern void func_NtGdiCreateBitmap(void);
extern void func_NtGdiCreateCompatibleBitmap(void);
extern void func_NtGdiCreateCompatibleDC(void);
extern void func_NtGdiCreateDIBSection(void);
extern void func_NtGdiDeleteObjectApp(void);
extern void func_NtGdiDoPalette(void);
extern void func_NtGdiEngCreatePalette(void);
extern void func_NtGdiExcludeClipRect(void);
extern void func_NtGdiExtCreateRegion(void);
extern void func_NtGdiExtSelectClipRgn(void);
extern void func_NtGdiExtTextOutW(void);
//extern void func_NtGdiFlushUserBatch(void);
extern void func_NtGdiGetBitmapBits(void);
extern void func_NtGdiGetDIBitsInternal(void);
extern void func_NtGdiGetFontResourceInfoInternalW(void);
extern void func_NtGdiGetRandomRgn(void);
extern void func_NtGdiIntersectClipRect(void);
extern void func_NtGdiLineTo(void);
extern void func_NtGdiOffsetClipRgn(void);
extern void func_NtGdiPolyPatBlt(void);
extern void func_NtGdiPolyPolyDraw(void);
extern void func_NtGdiRestoreDC(void);
extern void func_NtGdiSaveDC(void);
extern void func_NtGdiSelectBitmap(void);
extern void func_NtGdiSelectBrush(void);
extern void func_NtGdiSelectFont(void);
extern void func_NtGdiSelectPen(void);
extern void func_NtGdiSetBitmapBits(void);
extern void func_NtGdiSetDIBitsToDeviceInternal(void);
extern void func_NtGdiSetPixel(void);
extern void func_NtGdiTransformPoints(void);
extern void func_SetDIBitsFormats(void);
//extern void func_NtUserCallHwnd(void);
//extern void func_NtUserCallHwndLock(void);
//extern void func_NtUserCallHwndOpt(void);
//extern void func_NtUserCallHwndParam(void);
//extern void func_NtUserCallHwndParamLock(void);
//extern void func_NtUserCallNoParam(void);
//extern void func_NtUserCallOneParam(void);
extern void func_ClassWindowBytes(void);
extern void func_DesktopWindowCalls(void);
extern void func_DesktopWindowCallsChild(void);
extern void func_MenuWindowCalls(void);
extern void func_MenuWindowInfoEarly(void);
extern void func_MenuWindowProcChange(void);
extern void func_NtUserConvertMemHandle(void);
extern void func_NtUserCountClipboardFormats(void);
extern void func_NtUserCreateAcceleratorTable(void);
extern void func_NtUserCreateWindowEx(void);
extern void func_NtUserEnumDisplayMonitors(void);
extern void func_NtUserEnumDisplaySettings(void);
extern void func_NtUserFindExistingCursorIcon(void);
extern void func_NtUserGetAsyncKeyState(void);
extern void func_NtUserGetComboBoxInfo(void);
extern void func_NtUserGetCursorInfo(void);
//extern void func_NtUserGetIconInfo(void);
extern void func_NtUserGetKeyboardLayoutName(void);
extern void func_NtUserGetThreadState(void);
extern void func_NtUserGetTitleBarInfo(void);
extern void func_NtUserGetWindowCompositionAttribute(void);
extern void func_NtUserMessageCall(void);
extern void func_NtUserProcessConnect(void);
extern void func_NtUserRedrawWindow(void);
extern void func_NtUserSBGetParms(void);
extern void func_NtUserScrollDC(void);
extern void func_NtUserSelectPalette(void);
extern void func_NtUserSetTimer(void);
extern void func_NtUserSetWindowsHookEx(void);
extern void func_NtUserSystemParametersInfo(void);
extern void func_NtUserToUnicodeEx(void);
extern void func_NtUserUpdatePerUserSystemParameters(void);
extern void func_SendMessageCopyDataSize(void);
#ifdef _M_AMD64
extern void func_SyscallDirectCall(void);
#endif
extern void func_Win32uExports(void);
extern void func_WindowStateCall(void);

const struct test winetest_testlist[] =
{
    /* ntgdi */
    { "DibSectionFormats", func_DibSectionFormats },
    { "GetDIBitsCoreTable", func_GetDIBitsCoreTable },
    { "NtGdiArcInternal", func_NtGdiArcInternal },
    { "NtGdiBitBlt", func_NtGdiBitBlt },
    { "NtGdiCombineRgn", func_NtGdiCombineRgn },
    { "NtGdiCreateBitmap", func_NtGdiCreateBitmap },
    { "NtGdiCreateCompatibleBitmap", func_NtGdiCreateCompatibleBitmap },
    { "NtGdiCreateCompatibleDC", func_NtGdiCreateCompatibleDC },
    { "NtGdiCreateDIBSection", func_NtGdiCreateDIBSection },
    { "NtGdiDeleteObjectApp", func_NtGdiDeleteObjectApp },
    { "NtGdiDoPalette", func_NtGdiDoPalette },
    { "NtGdiEngCreatePalette", func_NtGdiEngCreatePalette },
    { "NtGdiExcludeClipRect", func_NtGdiExcludeClipRect },
    { "NtGdiExtCreateRegion", func_NtGdiExtCreateRegion },
    { "NtGdiExtSelectClipRgn", func_NtGdiExtSelectClipRgn },
    { "NtGdiExtTextOutW", func_NtGdiExtTextOutW },
    //{ "NtGdiFlushUserBatch", func_NtGdiFlushUserBatch },
    { "NtGdiGetBitmapBits", func_NtGdiGetBitmapBits },
    { "NtGdiGetDIBitsInternal", func_NtGdiGetDIBitsInternal },
    //{ "NtGdiGetFontResourceInfoInternalW", func_NtGdiGetFontResourceInfoInternalW },
    { "NtGdiGetRandomRgn", func_NtGdiGetRandomRgn },
    { "NtGdiIntersectClipRect", func_NtGdiIntersectClipRect },
    { "NtGdiLineTo", func_NtGdiLineTo },
    { "NtGdiOffsetClipRgn", func_NtGdiOffsetClipRgn },
    { "NtGdiPolyPatBlt", func_NtGdiPolyPatBlt },
    { "NtGdiPolyPolyDraw", func_NtGdiPolyPolyDraw },
    { "NtGdiRestoreDC", func_NtGdiRestoreDC },
    { "NtGdiSaveDC", func_NtGdiSaveDC },
    { "NtGdiSelectBitmap", func_NtGdiSelectBitmap },
    { "NtGdiSelectBrush", func_NtGdiSelectBrush },
    { "NtGdiSelectFont", func_NtGdiSelectFont },
    { "NtGdiSelectPen", func_NtGdiSelectPen },
    { "NtGdiSetBitmapBits", func_NtGdiSetBitmapBits },
    { "NtGdiSetDIBitsToDeviceInternal", func_NtGdiSetDIBitsToDeviceInternal },
    { "NtGdiSetPixel", func_NtGdiSetPixel },
    { "NtGdiTransformPoints", func_NtGdiTransformPoints },
    { "SetDIBitsFormats", func_SetDIBitsFormats },

    /* ntuser */
    //{ "NtUserCallHwnd", func_NtUserCallHwnd },
    //{ "NtUserCallHwndLock", func_NtUserCallHwndLock },
    //{ "NtUserCallHwndOpt", func_NtUserCallHwndOpt },
    //{ "NtUserCallHwndParam", func_NtUserCallHwndParam },
    //{ "NtUserCallHwndParamLock", func_NtUserCallHwndParamLock },
    //{ "NtUserCallNoParam", func_NtUserCallNoParam },
    //{ "NtUserCallOneParam", func_NtUserCallOneParam },
    { "ClassWindowBytes", func_ClassWindowBytes },
    { "DesktopWindowCalls", func_DesktopWindowCalls },
    { "DesktopWindowCallsChild", func_DesktopWindowCallsChild },
    { "MenuWindowCalls", func_MenuWindowCalls },
    { "MenuWindowInfoEarly", func_MenuWindowInfoEarly },
    { "MenuWindowProcChange", func_MenuWindowProcChange },
    { "NtUserConvertMemHandle", func_NtUserConvertMemHandle },
    { "NtUserCountClipboardFormats", func_NtUserCountClipboardFormats },
    { "NtUserCreateAcceleratorTable", func_NtUserCreateAcceleratorTable },
    { "NtUserCreateWindowEx", func_NtUserCreateWindowEx },
    { "NtUserEnumDisplayMonitors", func_NtUserEnumDisplayMonitors },
    { "NtUserEnumDisplaySettings", func_NtUserEnumDisplaySettings },
    { "NtUserFindExistingCursorIcon", func_NtUserFindExistingCursorIcon },
    { "NtUserGetAsyncKeyState", func_NtUserGetAsyncKeyState },
    { "NtUserGetComboBoxInfo", func_NtUserGetComboBoxInfo },
    { "NtUserGetCursorInfo", func_NtUserGetCursorInfo },
    //{ "NtUserGetIconInfo", func_NtUserGetIconInfo },
    { "NtUserGetKeyboardLayoutName", func_NtUserGetKeyboardLayoutName },
    { "NtUserGetThreadState", func_NtUserGetThreadState },
    { "NtUserGetTitleBarInfo", func_NtUserGetTitleBarInfo },
    { "NtUserGetWindowCompositionAttribute", func_NtUserGetWindowCompositionAttribute },
    { "NtUserMessageCall", func_NtUserMessageCall },
    { "NtUserProcessConnect", func_NtUserProcessConnect },
    { "NtUserRedrawWindow", func_NtUserRedrawWindow },
    { "NtUserSBGetParms", func_NtUserSBGetParms },
    { "NtUserScrollDC", func_NtUserScrollDC },
    { "NtUserSelectPalette", func_NtUserSelectPalette },
    { "NtUserSetTimer", func_NtUserSetTimer },
    { "NtUserSetWindowsHookEx", func_NtUserSetWindowsHookEx },
    { "NtUserSystemParametersInfo", func_NtUserSystemParametersInfo },
    { "NtUserToUnicodeEx", func_NtUserToUnicodeEx },
    { "NtUserUpdatePerUserSystemParameters", func_NtUserUpdatePerUserSystemParameters },
    { "SendMessageCopyDataSize", func_SendMessageCopyDataSize },
#ifdef _M_AMD64
    { "SyscallDirectCall", func_SyscallDirectCall },
#endif
    { "Win32uExports", func_Win32uExports },
    { "WindowStateCall", func_WindowStateCall },

    { 0, 0 }
};
