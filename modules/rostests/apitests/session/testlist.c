#define STANDALONE
#include <apitest.h>

extern void func_DesktopExitClose(void);
extern void func_DisconnectedSession(void);
extern void func_LogonEnds(void);
extern void func_FocusExit(void);
extern void func_HookExit(void);
extern void func_InitFailure(void);
extern void func_KeyboardExit(void);
extern void func_KeyboardImeExit(void);
extern void func_NewSessionAdapter(void);
extern void func_PixelReadBack(void);
extern void func_PixelReadFailure(void);
extern void func_PowerCallout(void);
extern void func_RetireCascade(void);
extern void func_RetireEnabled(void);
extern void func_RetireRetained(void);
extern void func_RetireSwitchOn(void);
extern void func_SessionDisplayChange(void);
extern void func_StationAttachedParse(void);
extern void func_StationInheritCommit(void);
extern void func_StartSession(void);
extern void func_StartSessionNoCapture(void);
extern void func_StationRoot(void);

const struct test winetest_testlist[] =
{
    { "DesktopExitClose", func_DesktopExitClose },
    { "DisconnectedSession", func_DisconnectedSession },
    { "LogonEnds", func_LogonEnds },
    { "FocusExit", func_FocusExit },
    { "HookExit", func_HookExit },
    { "InitFailure", func_InitFailure },
    { "KeyboardExit", func_KeyboardExit },
    { "KeyboardImeExit", func_KeyboardImeExit },
    { "NewSessionAdapter", func_NewSessionAdapter },
    { "PixelReadBack", func_PixelReadBack },
    { "PixelReadFailure", func_PixelReadFailure },
    { "PowerCallout", func_PowerCallout },
    { "RetireCascade", func_RetireCascade },
    { "RetireEnabled", func_RetireEnabled },
    { "RetireRetained", func_RetireRetained },
    { "RetireSwitchOn", func_RetireSwitchOn },
    { "SessionDisplayChange", func_SessionDisplayChange },
    { "StationAttachedParse", func_StationAttachedParse },
    { "StationInheritCommit", func_StationInheritCommit },
    { "StartSession", func_StartSession },
    { "StartSessionNoCapture", func_StartSessionNoCapture },
    { "StationRoot", func_StationRoot },
    { 0, 0 }
};
