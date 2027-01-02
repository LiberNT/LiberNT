
list(APPEND SOURCE
    attrib.c
    chkdsk.c
    choice.c
    clip.c
    comp.c
    dbgprint.c
    doskey.c
    eventmanifest.c
    fc.c
    find.c
    forfiles.c
    help.c
    hostname.c
    more.c
    reg.c
    format.c
    replace.c
    retired.c
    robocopy.c
    run.c
    setx.c
    sort.c
    subst.c
    takeown.c
    where_environment.c
    where_detail_format.c
    timeout.c
    tree.c
    testlist.c
    where_option_errors.c
    tzutil.c
    wevtutil.c
    wmic.c
    where.c
    where_absolute.c
    where_relative.c
    where_qualified.c
    xcopy.c)

add_library(cmdutils_tzlang MODULE tzlang.rc)
set_module_type(cmdutils_tzlang module UNICODE ENTRYPOINT 0)
add_rostests_file(TARGET cmdutils_tzlang)

add_executable(cmdutils_apitest ${SOURCE})
target_sources(cmdutils_apitest PRIVATE where_match_order.c)
set_module_type(cmdutils_apitest win32cui)
add_importlibs(cmdutils_apitest setupapi user32 advapi32 msvcrt kernel32)
add_dependencies(cmdutils_apitest cmdutils_tzlang)
add_rostests_file(TARGET cmdutils_apitest)
