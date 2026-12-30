host_c_test(NAME mscoree.runtime_choice SOURCE t_runtime_choice.c COMPONENT mscoree)

host_c_test(NAME mscoree.class_registration SOURCE t_class_registration.c
    DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_ _WIN32_WINNT=0xA00 WINVER=0xA00
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/monohost
             ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine ${LIBERNT_BINARY_DIR}/sdk/include/wine
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
