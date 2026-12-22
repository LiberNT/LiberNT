#define STANDALONE
#include <apitest.h>

extern void func_Avc420(void);
extern void func_BitmapUpdate(void);
extern void func_BlankPassword(void);
extern void func_ClearCodec(void);
extern void func_ConsoleContention(void);
extern void func_ConsoleMove(void);
extern void func_ConsoleReturn(void);
extern void func_ConsoleTakeover(void);
extern void func_ControllerMode(void);
extern void func_ControllerSecret(void);
extern void func_Experience(void);
extern void func_FrameMove(void);
extern void func_GfxBatch(void);
extern void func_GfxCachePolicy(void);
extern void func_GfxCaps(void);
extern void func_GfxClearBands(void);
extern void func_GfxSolidFill(void);
extern void func_GfxStartup(void);
extern void func_GfxWindowDrag(void);
extern void func_OpenH264(void);
extern void func_LogonScreenSize(void);
extern void func_NativeNla(void);
extern void func_OtherUser(void);
extern void func_PasswordMemory(void);
extern void func_PipeSquat(void);
extern void func_PreAuthSession(void);
extern void func_StalledHandshake(void);
extern void func_RemoteContention(void);
extern void func_RemoteDisplayOff(void);
extern void func_RemoteLogonType(void);
extern void func_EarlyAuthorization(void);
extern void func_SameUser(void);
extern void func_SessionStart(void);
extern void func_SameUserEarly(void);
extern void func_SessionBusy(void);
extern void func_SessionBusyNo(void);
extern void func_SessionBusyYes(void);
extern void func_SessionBusyMany(void);
extern void func_SessionControl(void);
extern void func_ServiceStop(void);
extern void func_TileKey(void);
extern void func_TransferFiles(void);
extern void func_VideoDetect(void);
extern void func_Zgfx(void);

const struct test winetest_testlist[] =
{
    { "Avc420", func_Avc420 },
    { "BitmapUpdate", func_BitmapUpdate },
    { "BlankPassword", func_BlankPassword },
    { "ClearCodec", func_ClearCodec },
    { "ConsoleContention", func_ConsoleContention },
    { "ConsoleMove", func_ConsoleMove },
    { "ConsoleReturn", func_ConsoleReturn },
    { "ConsoleTakeover", func_ConsoleTakeover },
    { "ControllerMode", func_ControllerMode },
    { "ControllerSecret", func_ControllerSecret },
    { "Experience", func_Experience },
    { "FrameMove", func_FrameMove },
    { "GfxBatch", func_GfxBatch },
    { "GfxCachePolicy", func_GfxCachePolicy },
    { "GfxCaps", func_GfxCaps },
    { "GfxClearBands", func_GfxClearBands },
    { "GfxSolidFill", func_GfxSolidFill },
    { "GfxStartup", func_GfxStartup },
    { "GfxWindowDrag", func_GfxWindowDrag },
    { "OpenH264", func_OpenH264 },
    { "LogonScreenSize", func_LogonScreenSize },
    { "NativeNla", func_NativeNla },
    { "OtherUser", func_OtherUser },
    { "PasswordMemory", func_PasswordMemory },
    { "PipeSquat", func_PipeSquat },
    { "PreAuthSession", func_PreAuthSession },
    { "StalledHandshake", func_StalledHandshake },
    { "RemoteContention", func_RemoteContention },
    { "RemoteDisplayOff", func_RemoteDisplayOff },
    { "RemoteLogonType", func_RemoteLogonType },
    { "EarlyAuthorization", func_EarlyAuthorization },
    { "SameUser", func_SameUser },
    { "SessionStart", func_SessionStart },
    { "SameUserEarly", func_SameUserEarly },
    { "SessionBusy", func_SessionBusy },
    { "SessionBusyNo", func_SessionBusyNo },
    { "SessionBusyYes", func_SessionBusyYes },
    { "SessionBusyMany", func_SessionBusyMany },
    { "SessionControl", func_SessionControl },
    { "ServiceStop", func_ServiceStop },
    { "TileKey", func_TileKey },
    { "TransferFiles", func_TransferFiles },
    { "VideoDetect", func_VideoDetect },
    { "Zgfx", func_Zgfx },
    { 0, 0 }
};
