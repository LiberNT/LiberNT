#[=[
PROJECT:     LiberNT SMB client library
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build libsmb2 as smb2.dll
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

add_definitions(
    -D_WINDOWS
    -DWIN32_LEAN_AND_MEAN
    -D_CRT_SECURE_NO_WARNINGS
    -DHAVE_LINGER
    -DSMB2_EXTERNAL_UIO
    -DNEED_GETLOGIN_R
    -DNEED_GETPID
    -DNEED_RANDOM
    -DNEED_SRANDOM
    -DHAVE_TIME_H
    -DHAVE_FCNTL_H
    -DHAVE_STDLIB_H
    -DHAVE_STRING_H)

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/include/smb2
    ${CMAKE_CURRENT_SOURCE_DIR}/lib)

spec2def(smb2.dll smb2.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    lib/aes.c
    lib/aes_reference.c
    lib/aes128ccm.c
    lib/alloc.c
    lib/asn1-ber.c
    lib/compat.c
    lib/errors.c
    lib/hmac.c
    lib/hmac-md5.c
    lib/init.c
    lib/libsmb2.c
    lib/md4c.c
    lib/md5.c
    lib/ntlmssp.c
    lib/pdu.c
    lib/quic.c
    lib/smbdirect.c
    lib/sha1.c
    lib/sha224-256.c
    lib/sha384-512.c
    lib/smb2-cmd-cancel.c
    lib/smb2-cmd-close.c
    lib/smb2-cmd-create.c
    lib/smb2-cmd-echo.c
    lib/smb2-cmd-error.c
    lib/smb2-cmd-flush.c
    lib/smb2-cmd-ioctl.c
    lib/smb2-cmd-lock.c
    lib/smb2-cmd-logoff.c
    lib/smb2-cmd-negotiate.c
    lib/smb2-cmd-notify-change.c
    lib/smb2-cmd-oplock-break.c
    lib/smb2-cmd-query-directory.c
    lib/smb2-cmd-query-info.c
    lib/smb2-cmd-read.c
    lib/smb2-cmd-session-setup.c
    lib/smb2-cmd-set-info.c
    lib/smb2-cmd-tree-connect.c
    lib/smb2-cmd-tree-disconnect.c
    lib/smb2-cmd-write.c
    lib/smb2-data-file-info.c
    lib/smb2-data-filesystem-info.c
    lib/smb2-data-reparse-point.c
    lib/smb2-data-security-descriptor.c
    lib/smb2-share-enum.c
    lib/smb3-seal.c
    lib/smb2-signing.c
    lib/socket.c
    lib/spnego-wrapper.c
    lib/sync.c
    lib/timestamps.c
    lib/unicode.c
    lib/usha.c
    lib/aes_apple.c
    port/smb2_uio.c)

add_library(smb2 MODULE ${SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/smb2.def)
set_module_type(smb2 win32dll)
if(MSVC)
    target_compile_definitions(smb2 PRIVATE _U_=)
else()
    # The command line ends in -UWIN32 and socket.c picks ioctlsocket with WIN32; smb2-share-enum.c:255 passes a callback of another arity.
    target_compile_options(smb2 PRIVATE -DWIN32)
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        target_compile_options(smb2 PRIVATE -Wno-error=incompatible-function-pointer-types)
    else()
        target_compile_options(smb2 PRIVATE -Wno-error=incompatible-pointer-types)
    endif()
    target_compile_definitions(smb2 PRIVATE "_U_=__attribute__((unused))")
endif()
add_importlibs(smb2 bcrypt ws2_32 msvcrt kernel32)
add_cd_file(TARGET smb2 DESTINATION reactos/system32 FOR all)
