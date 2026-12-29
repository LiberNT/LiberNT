
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/base/applications/dxdiag
    ${REACTOS_SOURCE_DIR}/sdk/lib/udmihelp)

list(APPEND SOURCE
    D3DClick.c
    DDLost.c
    D3DMark.c
    D3DStats.c
    DriverFiles.c
    DriverModel.c
    Report.c
    ${REACTOS_SOURCE_DIR}/base/applications/dxdiag/d3dclick.c
    ${REACTOS_SOURCE_DIR}/base/applications/dxdiag/ddlost.c
    ${REACTOS_SOURCE_DIR}/base/applications/dxdiag/d3dhud.c
    ${REACTOS_SOURCE_DIR}/base/applications/dxdiag/d3dmark.c
    ${REACTOS_SOURCE_DIR}/base/applications/dxdiag/d3dstats.c
    ${REACTOS_SOURCE_DIR}/base/applications/dxdiag/drvfiles.c
    ${REACTOS_SOURCE_DIR}/base/applications/dxdiag/drvmodel.c
    testlist.c)

add_executable(dxdiag_unittest ${SOURCE})
target_link_libraries(dxdiag_unittest dxguid)
set_module_type(dxdiag_unittest win32cui)
add_importlibs(dxdiag_unittest d3d11 dxgi gdi32 user32 setupapi version msvcrt kernel32 ntdll)
add_rostests_file(TARGET dxdiag_unittest)
