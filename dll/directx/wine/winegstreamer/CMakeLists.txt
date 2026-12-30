add_definitions(-D__WINESRC__)
include_directories(BEFORE ${CMAKE_CURRENT_SOURCE_DIR}/reactos)

spec2def(winegstreamer.dll winegstreamer.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    quartz_parser.c
    wm_reader.c
    reactos/asf.c
    reactos/asf_parser.c
    reactos/main.c)

if(FFMPEG_ROOT)
    list(APPEND SOURCE reactos/asf_decoder.c)
else()
    list(APPEND SOURCE reactos/asf_decoder_stubs.c)
endif()

add_library(winegstreamer MODULE
    ${SOURCE}
    reactos/rsrc.rc
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/winegstreamer.def)

set_source_files_properties(reactos/rsrc.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/winegstreamer.rgs")
set_module_type(winegstreamer win32dll)
target_link_libraries(winegstreamer strmbase strmiids dxguid uuid wine wine_dll_register ${PSEH_LIB})
add_importlibs(winegstreamer advapi32 msvfw32 ole32 oleaut32 user32 winmm msvcrt kernel32 ntdll)
add_dependencies(winegstreamer dxsdk wineheaders)
if(FFMPEG_ROOT)
    target_include_directories(winegstreamer PRIVATE "${FFMPEG_ROOT}/include")
    add_dependencies(winegstreamer ffmpeg)
endif()
add_cd_file(TARGET winegstreamer DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(winegstreamer)
