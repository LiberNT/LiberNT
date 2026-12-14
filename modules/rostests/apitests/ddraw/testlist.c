#define STANDALONE
#include <wine/test.h>

extern void func_AvailableVidMem(void);
extern void func_DirectDrawCreate(void);
extern void func_DllGetClassObject(void);
extern void func_EnumAttachedSurfaces(void);
extern void func_EnumDisplayModes(void);
extern void func_EnumSurfaces(void);
extern void func_GetDeviceIdentifier(void);
extern void func_GetGDISurface(void);
extern void func_PaletteEntries(void);
extern void func_PaletteFlags(void);
extern void func_PrimaryBltLatency(void);
extern void func_QueryInterface(void);
extern void func_ReleaseWindows(void);
extern void func_VerticalBlank(void);

extern void func_fallback_gate(void);

const struct test winetest_testlist[] =
{
    { "AvailableVidMem", func_AvailableVidMem },
    { "DirectDrawCreate", func_DirectDrawCreate },
    { "DllGetClassObject", func_DllGetClassObject },
    { "EnumAttachedSurfaces", func_EnumAttachedSurfaces },
    { "EnumDisplayModes", func_EnumDisplayModes },
    { "EnumSurfaces", func_EnumSurfaces },
    { "GetDeviceIdentifier", func_GetDeviceIdentifier },
    { "GetGDISurface", func_GetGDISurface },
    { "PaletteEntries", func_PaletteEntries },
    { "PaletteFlags", func_PaletteFlags },
    { "PrimaryBltLatency", func_PrimaryBltLatency },
    { "QueryInterface", func_QueryInterface },
    { "ReleaseWindows", func_ReleaseWindows },
    { "VerticalBlank", func_VerticalBlank },

    { "fallback_gate", func_fallback_gate },
    { 0, 0 }
};
