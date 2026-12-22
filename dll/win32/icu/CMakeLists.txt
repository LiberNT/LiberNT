
spec2def(icu.dll icu.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    ucnv.c
    ${CMAKE_CURRENT_BINARY_DIR}/icu.def)

add_library(icu MODULE ${SOURCE})
set_module_type(icu win32dll)
add_importlibs(icu msvcrt kernel32 ntdll)
add_cd_file(TARGET icu DESTINATION reactos/system32 FOR all)

include(${REACTOS_SOURCE_DIR}/submodules/icu-payload.cmake)
string(REGEX REPLACE "-[0-9]+$" "" icu_version "${ICU_PAYLOAD_RELEASE}")
string(REPLACE "." "," icu_version "${icu_version}")
target_compile_definitions(icu PRIVATE ICU_VERSION_BYTES=${icu_version})
