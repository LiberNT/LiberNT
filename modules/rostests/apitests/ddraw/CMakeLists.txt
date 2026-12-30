
add_executable(ddraw_apitest AvailableVidMem.c ClipList.c DirectDrawCreate.c DllGetClassObject.c EnumAttachedSurfaces.c EnumDisplayModes.c EnumSurfaces.c FullscreenWindow.c LostSurfaces.c GetDeviceIdentifier.c GetGDISurface.c PaletteEntries.c PaletteFlags.c PrimaryBltLatency.c QueryInterface.c ReleaseWindows.c VerticalBlank.c testlist.c)
target_link_libraries(ddraw_apitest wine dxguid uuid)
set_module_type(ddraw_apitest win32cui)
add_importlibs(ddraw_apitest ddraw gdi32 user32 msvcrt kernel32)
add_rostests_file(TARGET ddraw_apitest)
