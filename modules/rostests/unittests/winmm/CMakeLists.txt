
add_definitions(-D_WINE -D_WINMM_ -DWINETEST_USE_WINE_DEBUG)
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/dll/win32/winmm)

list(APPEND SOURCE
    DefaultDevice.c
    ${REACTOS_SOURCE_DIR}/dll/win32/winmm/driver.c
    ${REACTOS_SOURCE_DIR}/dll/win32/winmm/joystick.c
    ${REACTOS_SOURCE_DIR}/dll/win32/winmm/lolvldrv.c
    ${REACTOS_SOURCE_DIR}/dll/win32/winmm/mci.c
    ${REACTOS_SOURCE_DIR}/dll/win32/winmm/mmio.c
    ${REACTOS_SOURCE_DIR}/dll/win32/winmm/playsound.c
    ${REACTOS_SOURCE_DIR}/dll/win32/winmm/time.c
    ${REACTOS_SOURCE_DIR}/dll/win32/winmm/winmm.c
    testlist.c)

add_executable(winmm_unittest ${SOURCE})
set_module_type(winmm_unittest win32cui)
target_link_libraries(winmm_unittest wine uuid ${PSEH_LIB} oldnames)
add_importlibs(winmm_unittest userenv advapi32 user32 ole32 msacm32 msvcrt kernel32 ntdll)
add_delay_importlibs(winmm_unittest dinput8)
add_rostests_file(TARGET winmm_unittest)
