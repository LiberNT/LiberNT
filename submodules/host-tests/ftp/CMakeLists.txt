# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     FTP client reply host test
# COPYRIGHT:   Copyright 2026 LiberNT

set(FTP_SOURCE_DIR ${REACTOS_HOST_SOURCE_ROOT}/base/applications/network/ftp)
host_extract("${CMAKE_CURRENT_BINARY_DIR}/getreply.h" SOURCE ${FTP_SOURCE_DIR}/ftp.c FUNCTIONS getreply)
host_extract("${CMAKE_CURRENT_BINARY_DIR}/fgetcsocket.h" SOURCE ${FTP_SOURCE_DIR}/fake.c BLOCKS "   static int index" "}")
add_executable(ftp_reply t_reply.c "${CMAKE_CURRENT_BINARY_DIR}/getreply.h" "${CMAKE_CURRENT_BINARY_DIR}/fgetcsocket.h")
target_include_directories(ftp_reply PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(ftp_reply PRIVATE -std=gnu11 -g -O1 -fsanitize=address -Wno-unused-parameter)
target_link_options(ftp_reply PRIVATE -fsanitize=address)
add_test(NAME ftp.reply COMMAND ftp_reply)
set_tests_properties(ftp.reply PROPERTIES TIMEOUT 60)

function(ftp_test NAME)
    add_executable(ftp_${NAME} t_${NAME}.c ${ARGN})
    target_include_directories(ftp_${NAME} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_compile_options(ftp_${NAME} PRIVATE -std=gnu11 -g -O1 -fsanitize=address -Wno-unused-parameter)
    target_link_options(ftp_${NAME} PRIVATE -fsanitize=address)
    add_test(NAME ftp.${NAME} COMMAND ftp_${NAME})
    set_tests_properties(ftp.${NAME} PROPERTIES TIMEOUT 60)
endfunction()

host_extract("${CMAKE_CURRENT_BINARY_DIR}/socket.h" SOURCE ${FTP_SOURCE_DIR}/fake.c FUNCTIONS fprintfSocket fputsSocket)
host_extract("${CMAKE_CURRENT_BINARY_DIR}/command.h" SOURCE ${FTP_SOURCE_DIR}/ftp.c FUNCTIONS command)
ftp_test(command "${CMAKE_CURRENT_BINARY_DIR}/socket.h" "${CMAKE_CURRENT_BINARY_DIR}/command.h")

host_extract("${CMAKE_CURRENT_BINARY_DIR}/names.h" SOURCE ${FTP_SOURCE_DIR}/cmds.c FUNCTIONS localname addchar domap)
ftp_test(names "${CMAKE_CURRENT_BINARY_DIR}/names.h")

host_extract("${CMAKE_CURRENT_BINARY_DIR}/arguments.h" SOURCE ${FTP_SOURCE_DIR}/main.c FUNCTIONS slurpstring makeargv)
host_extract("${CMAKE_CURRENT_BINARY_DIR}/macros.h" SOURCE ${FTP_SOURCE_DIR}/domacro.c FUNCTIONS domacro)
host_extract("${CMAKE_CURRENT_BINARY_DIR}/netrc.h" SOURCE ${FTP_SOURCE_DIR}/ruserpass.c FROM "static\tFILE")
ftp_test(netrc "${CMAKE_CURRENT_BINARY_DIR}/arguments.h" "${CMAKE_CURRENT_BINARY_DIR}/macros.h"
         "${CMAKE_CURRENT_BINARY_DIR}/netrc.h")

host_extract("${CMAKE_CURRENT_BINARY_DIR}/readline.h" SOURCE ${FTP_SOURCE_DIR}/main.c FUNCTIONS readline ftp_gets)
host_extract("${CMAKE_CURRENT_BINARY_DIR}/copies.h" SOURCE ${FTP_SOURCE_DIR}/cmds.c FUNCTIONS dotrans getit quote site)
ftp_test(lines "${CMAKE_CURRENT_BINARY_DIR}/arguments.h" "${CMAKE_CURRENT_BINARY_DIR}/readline.h"
         "${CMAKE_CURRENT_BINARY_DIR}/copies.h")
