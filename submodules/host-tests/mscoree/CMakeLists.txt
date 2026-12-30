host_c_test(NAME mscoree.runtime_choice SOURCE t_runtime_choice.c COMPONENT mscoree)

host_extract("${CMAKE_CURRENT_BINARY_DIR}/class_registration.h"
    SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/monohost/corruntimehost.c"
    BLOCKS "struct comclassredirect_data" "};" "struct clrclass_data" "};" "#define CHARS_IN_GUID" "#define CHARS_IN_GUID"
    FUNCTIONS get_application_assembly? try_create_registration_free_com check_monodata_assembly create_monodata)
host_c_test(NAME mscoree.class_registration SOURCE t_class_registration.c
    DEFINES __WINESRC__ COM_NO_WINDOWS_H _WINSOCK2API_ _WINSOCKAPI_
    INCLUDES "${CMAKE_CURRENT_BINARY_DIR}" ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/monohost
             ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine ${LIBERNT_BINARY_DIR}/sdk/include/wine
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address
    SOURCES "${CMAKE_CURRENT_BINARY_DIR}/class_registration.h")
