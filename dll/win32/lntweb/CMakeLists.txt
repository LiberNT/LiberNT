
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/zlib)
spec2def(lntweb.dll lntweb.spec)

find_program(LNTWEB_PYTHON_EXECUTABLE NAMES python3 python REQUIRED NO_CMAKE_FIND_ROOT_PATH)
set(LNTWEB_PSDK ${REACTOS_SOURCE_DIR}/sdk/include/psdk)
set(LNTWEB_DELEGATE_IDLS
    ${LNTWEB_PSDK}/mshtml.idl ${LNTWEB_PSDK}/oleidl.idl ${LNTWEB_PSDK}/ocidl.idl ${LNTWEB_PSDK}/docobj.idl
    ${LNTWEB_PSDK}/objidl.idl ${LNTWEB_PSDK}/oaidl.idl ${LNTWEB_PSDK}/mshtmhst.idl ${LNTWEB_PSDK}/urlmon.idl
    ${LNTWEB_PSDK}/hlink.idl ${LNTWEB_PSDK}/servprov.idl ${LNTWEB_PSDK}/dispex.idl ${LNTWEB_PSDK}/objsafe.idl
    ${LNTWEB_PSDK}/perhist.idl)
set(LNTWEB_DELEGATES
    IHTMLDocument2 IHTMLDocument3 IHTMLDocument4 IHTMLDocument5 IHTMLDocument6 IHTMLDocument7 IHTMLDocument8
    IDocumentEvent IDocumentSelector IDocumentRange IEventTarget IDispatchEx IOleObject IOleDocument
    IOleInPlaceActiveObject IOleInPlaceObjectWindowless IOleControl IObjectWithSite IOleContainer IObjectSafety
    IConnectionPointContainer IPersistStreamInit IPersistMoniker IPersistFile IPersistHistory IMonikerProp
    IHlinkTarget IOleCommandTarget ISupportErrorInfo IProvideMultipleClassInfo IHTMLDOMNode IHTMLDOMNode2 IHTMLDOMNode3)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/bridges.inc
    COMMAND ${LNTWEB_PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/genbridges.py ${LNTWEB_PSDK}/mshtml.idl ${CMAKE_CURRENT_BINARY_DIR}/bridges.inc
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/genbridges.py ${LNTWEB_PSDK}/mshtml.idl)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/delegates.inc
    COMMAND ${LNTWEB_PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/genbridges.py --delegates ${CMAKE_CURRENT_BINARY_DIR}/delegates.inc ${LNTWEB_DELEGATE_IDLS} -- ${LNTWEB_DELEGATES}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/genbridges.py ${LNTWEB_DELEGATE_IDLS})
file(GLOB LNTWEB_LAYOUT_SOURCES CONFIGURE_DEPENDS ${REACTOS_SOURCE_DIR}/dll/win32/mshtml/*.c)
file(GLOB LNTWEB_LAYOUT_IDLS CONFIGURE_DEPENDS ${REACTOS_SOURCE_DIR}/dll/win32/mshtml/*.idl)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/ielayout.json
    COMMAND ${LNTWEB_PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/genbridges.py --layout ${CMAKE_CURRENT_BINARY_DIR}/ielayout.json ${LNTWEB_LAYOUT_SOURCES} -- ${LNTWEB_PSDK}/mshtml.idl ${LNTWEB_LAYOUT_IDLS}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/genbridges.py ${CMAKE_CURRENT_SOURCE_DIR}/ielayout_extra.txt ${LNTWEB_LAYOUT_SOURCES} ${LNTWEB_PSDK}/mshtml.idl ${LNTWEB_LAYOUT_IDLS})
include_directories(${CMAKE_CURRENT_BINARY_DIR})

list(APPEND SOURCE
    bridge.cpp
    container.cpp
    control.cpp
    document.cpp
    effects.cpp
    window.cpp
    location.cpp
    oleobj.cpp
    events.cpp
    navigation.cpp
    markup.cpp
    plugin.cpp
    scripthost.cpp
    secmgr.cpp
    ${ARCH}/thunks.cpp
    frames.cpp
    script.cpp
    view.cpp
    bridges.h
    effects.h
    lntwebp.h
    markup.h
    ${CMAKE_CURRENT_BINARY_DIR}/bridges.inc
    ${CMAKE_CURRENT_BINARY_DIR}/delegates.inc)

add_library(lntweb MODULE
    ${SOURCE}
    lntweb.rc
    ${CMAKE_CURRENT_BINARY_DIR}/lntweb.def)

set_property(TARGET lntweb PROPERTY CXX_STANDARD 17)
set_property(TARGET lntweb PROPERTY CXX_STANDARD_REQUIRED ON)
set_target_cpp_properties(lntweb WITH_EXCEPTIONS WITH_RTTI)
set_module_type(lntweb win32dll UNICODE)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(lntweb PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/libstdcxx_libernt.h>")
endif()
target_link_libraries(lntweb litehtml lunasvg plutovg quickjs woff2dec brotlidec zlib gumbo cppstl cpprt uuid)
add_importlibs(lntweb comctl32 uxtheme urlmon inetcomm wininet hlink oleaut32 ole32 shlwapi user32 gdi32 advapi32 ucrtbase msvcrt kernel32 ntdll)
set_source_files_properties(lntweb.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/bootstrap.js;${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/linkedom/linkedom.js;${CMAKE_CURRENT_BINARY_DIR}/ielayout.json")
add_cd_file(TARGET lntweb DESTINATION reactos/system32 FOR all)
