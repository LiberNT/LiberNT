host_c_test(NAME mscoree.runtime_choice SOURCE t_runtime_choice.c COMPONENT mscoree)

set(monohost_dir ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/monohost)
set(monohost_options DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_ _WIN32_WINNT=0xA00 WINVER=0xA00 INSTALL_DATADIR="/usr/share"
    INCLUDES ${monohost_dir} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine ${LIBERNT_BINARY_DIR}/sdk/include/wine
    OPTIONS "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/monohostcrt.h" -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME mscoree.class_registration SOURCE t_class_registration.c ${monohost_options})
host_c_test(NAME mscoree.runtime_config SOURCE t_runtime_config.c ${monohost_options} SOURCES ${monohost_dir}/corruntimehost.c)
