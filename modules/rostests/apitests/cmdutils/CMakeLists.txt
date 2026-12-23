
list(APPEND SOURCE
    attrib.c
    choice.c
    comp.c
    fc.c
    find.c
    forfiles.c
    hostname.c
    more.c
    reg.c
    robocopy.c
    run.c
    setx.c
    sort.c
    subst.c
    takeown.c
    timeout.c
    testlist.c
    tzutil.c
    wmic.c
    xcopy.c)

add_executable(cmdutils_apitest ${SOURCE})
target_sources(cmdutils_apitest PRIVATE where_match_order.c)
set_module_type(cmdutils_apitest win32cui)
add_importlibs(cmdutils_apitest user32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET cmdutils_apitest)
