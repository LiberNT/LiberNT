#define STANDALONE
#include <wine/test.h>

extern void func_AvailableVidMem(void);
extern void func_Direct3D3(void);
extern void func_Direct3D7(void);
extern void func_DirectDrawCreate(void);
extern void func_DisplayMode(void);
extern void func_DllGetClassObject(void);
extern void func_EnumAttachedSurfaces(void);
extern void func_EnumDisplayModes(void);
extern void func_EnumSurfaces(void);
extern void func_GetDeviceIdentifier(void);
extern void func_GetGDISurface(void);
extern void func_PaletteEntries(void);
extern void func_PaletteFlags(void);
extern void func_PaletteScreen(void);
extern void func_PrimaryBltLatency(void);
extern void func_QueryInterface(void);
extern void func_ReleaseWindows(void);
extern void func_RenderedCopies(void);
extern void func_VerticalBlank(void);
extern void func_WindowedPrimary(void);

const struct test winetest_testlist[] =
{
    { "AvailableVidMem", func_AvailableVidMem },
    { "Direct3D3", func_Direct3D3 },
    { "Direct3D7", func_Direct3D7 },
    { "DirectDrawCreate", func_DirectDrawCreate },
    { "DisplayMode", func_DisplayMode },
    { "DllGetClassObject", func_DllGetClassObject },
    { "EnumAttachedSurfaces", func_EnumAttachedSurfaces },
    { "EnumDisplayModes", func_EnumDisplayModes },
    { "EnumSurfaces", func_EnumSurfaces },
    { "GetDeviceIdentifier", func_GetDeviceIdentifier },
    { "GetGDISurface", func_GetGDISurface },
    { "PaletteEntries", func_PaletteEntries },
    { "PaletteFlags", func_PaletteFlags },
    { "PaletteScreen", func_PaletteScreen },
    { "PrimaryBltLatency", func_PrimaryBltLatency },
    { "QueryInterface", func_QueryInterface },
    { "ReleaseWindows", func_ReleaseWindows },
    { "RenderedCopies", func_RenderedCopies },
    { "VerticalBlank", func_VerticalBlank },
    { "WindowedPrimary", func_WindowedPrimary },

    { 0, 0 }
};
