#[=[
PROJECT:     LiberNT SMB client tools
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the SMB client tools
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

add_executable(smb-share smb-share.c smb-session.c)
set_module_type(smb-share win32cui UNICODE)
target_compile_definitions(smb-share PRIVATE _WINDOWS)
target_include_directories(smb-share PRIVATE ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/libsmb2/include)
add_importlibs(smb-share smb2 ws2_32 bcrypt msvcrt kernel32)
add_cd_file(TARGET smb-share DESTINATION reactos/system32 FOR all)

# Development check of the library's random source; built with the same private header as smb2.dll, not shipped.
add_executable(smb2-random-test smb2-random-test.c)
set_module_type(smb2-random-test win32cui)
target_compile_definitions(smb2-random-test PRIVATE _WINDOWS)
target_include_directories(smb2-random-test PRIVATE ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/libsmb2/include
    ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/libsmb2/lib)
add_importlibs(smb2-random-test smb2 msvcrt kernel32)

# Development check of the mrxsmb channel; not shipped.
add_executable(smbc-echo smbc-echo.c)
set_module_type(smbc-echo win32cui)
target_include_directories(smbc-echo PRIVATE ${REACTOS_SOURCE_DIR}/drivers/filesystems/mrxsmb)
add_importlibs(smbc-echo msvcrt kernel32)

# Terminate the engine by image name (taskkill cannot open the SYSTEM engine from the logon user's shell);
# in the image so the engine-death recovery can be exercised by hand.
add_executable(smbc-kill smbc-kill.c)
set_module_type(smbc-kill win32cui UNICODE)
add_importlibs(smbc-kill advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET smbc-kill DESTINATION reactos/system32 FOR all)
# Transfer speed of the redirector on a UNC file (plan B4's proof); carried in the image for the test shares.
add_executable(smb-bench smb-bench.c)
set_module_type(smb-bench win32cui)
target_compile_definitions(smb-bench PRIVATE _WINDOWS)
add_importlibs(smb-bench bcrypt msvcrt kernel32)
add_cd_file(TARGET smb-bench DESTINATION reactos/system32 FOR all)
# Development proof of the write path (M1b) on a share; in the image for the same reason.
add_executable(smb-wtest smb-wtest.c)
set_module_type(smb-wtest win32cui UNICODE)
target_compile_definitions(smb-wtest PRIVATE _WINDOWS)
add_importlibs(smb-wtest msvcrt kernel32)
add_cd_file(TARGET smb-wtest DESTINATION reactos/system32 FOR all)
