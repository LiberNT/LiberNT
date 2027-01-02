
add_definitions(-DINITGUID)

list(APPEND SOURCE
    category.cpp
    compartment.cpp
    composition.cpp
    ctfmon.cpp
    editsession.cpp
    hotkeychange.cpp
    inputmode.cpp
    inputmodefocus.cpp
    keyroute.cpp
    langbar.cpp
    langbarmgr.cpp
    layouttip.cpp
    liberpy.cpp
    liberpy_mode.cpp
    liberpy_reg.cpp
    mtaproxy.cpp
    notify.cpp
    owner.cpp
    profilemgr.cpp
    profiles.cpp
    property.cpp
    range.cpp
    selection.cpp
    sinkthreads.cpp
    textedit.cpp
    threadfocus.cpp
    threadmgr.cpp
    tipthread.cpp
    trackprop.cpp
    teststore.cpp
    testtip.cpp)

set(LIBERPY_DIR ../../../../base/ctf/liberpy)

list(APPEND PCH_SKIP_SOURCE
    testlist.c
    ${LIBERPY_DIR}/reg.cpp)

set_source_files_properties(${LIBERPY_DIR}/reg.cpp PROPERTIES COMPILE_DEFINITIONS LIBERPY_TEST_BUILD)

add_executable(msctf_apitest
    ${SOURCE}
    ${PCH_SKIP_SOURCE})

target_link_libraries(msctf_apitest wine uuid cpprt)
set_module_type(msctf_apitest win32cui)
add_importlibs(msctf_apitest imm32 ole32 oleaut32 advapi32 shell32 user32 gdi32 msvcrt kernel32)
add_pch(msctf_apitest precomp.h "${PCH_SKIP_SOURCE}")
add_rostests_file(TARGET msctf_apitest)

spec2def(msctf_testtip.dll testtip.spec)
add_library(msctf_testtip MODULE
    testtipdll.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/msctf_testtip.def)
set_module_type(msctf_testtip win32dll)
target_link_libraries(msctf_testtip uuid cpprt)
add_importlibs(msctf_testtip imm32 user32 ole32 oleaut32 msvcrt kernel32)
add_dependencies(msctf_apitest msctf_testtip)
add_rostests_file(TARGET msctf_testtip)

spec2def(liberpy_test.dll ${LIBERPY_DIR}/liberpy.spec)
add_library(liberpy_test MODULE
    ${LIBERPY_DIR}/core.c
    ${LIBERPY_DIR}/dict.c
    ${LIBERPY_DIR}/reg.cpp
    ${LIBERPY_DIR}/tip.cpp
    ${LIBERPY_DIR}/ui.c
    ${CMAKE_CURRENT_BINARY_DIR}/liberpy_test.def)
set_module_type(liberpy_test win32dll UNICODE)
target_compile_definitions(liberpy_test PRIVATE LIBERPY_TEST_BUILD)
target_link_libraries(liberpy_test uuid cpprt)
add_importlibs(liberpy_test advapi32 user32 gdi32 ole32 oleaut32 msvcrt kernel32 ntdll)
add_dependencies(msctf_apitest liberpy_test)
add_rostests_file(TARGET liberpy_test)
