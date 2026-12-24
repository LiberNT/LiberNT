
add_executable(ddraw_apitest AvailableVidMem.c Direct3D3.c Direct3D7.c DirectDrawCreate.c DisplayMode.c DllGetClassObject.c EnumAttachedSurfaces.c EnumDisplayModes.c EnumSurfaces.c GetDeviceIdentifier.c GetGDISurface.c PaletteEntries.c PaletteFlags.c PaletteScreen.c PrimaryBltLatency.c QueryInterface.c ReleaseWindows.c RenderedCopies.c VerticalBlank.c WindowedPrimary.c testlist.c)
target_link_libraries(ddraw_apitest wine dxguid uuid)
set_module_type(ddraw_apitest win32cui)
add_importlibs(ddraw_apitest ddraw gdi32 user32 msvcrt kernel32)
add_rostests_file(TARGET ddraw_apitest)

# Windows 11 only emulates a windowed primary surface for programs made for older versions
target_link_options(ddraw_apitest PRIVATE "-Wl,--major-os-version=6,--minor-os-version=0,--major-subsystem-version=6,--minor-subsystem-version=0")
