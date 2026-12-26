
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/zlib)
spec2def(lnttheme.dll lnttheme.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    accent.cpp
    active.cpp
    adaptive.cpp
    api.cpp
    aurorae.cpp
    breeze.cpp
    colors.cpp
    config.cpp
    frame.cpp
    kvantum.cpp
    msstyles.cpp
    options.cpp
    painter.c
    platform.cpp
    style.cpp
    svg.cpp
    themes.cpp
    widgetstyle.cpp
    lntthemep.h)

add_library(lnttheme MODULE
    ${SOURCE}
    lnttheme.rc
    ${CMAKE_CURRENT_BINARY_DIR}/lnttheme.def)

set_property(TARGET lnttheme PROPERTY CXX_STANDARD 17)
set_property(TARGET lnttheme PROPERTY CXX_STANDARD_REQUIRED ON)
set_target_cpp_properties(lnttheme WITH_EXCEPTIONS WITH_RTTI WITH_UCRT)
set_module_type(lnttheme win32dll UNICODE)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(lnttheme PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/libstdcxx_libernt.h>")
endif()
target_link_libraries(lnttheme lunasvg plutovg zlib cppstl cpprt)
add_importlibs(lnttheme advapi32 user32 gdi32 ucrtbase msvcrt kernel32 ntdll)
add_cd_file(TARGET lnttheme DESTINATION reactos/system32 FOR all)
