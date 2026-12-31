
list(APPEND SOURCE
    activation.c
    block.c
    cmd.c
    codepage.c
    confirm.c
    ctrlc.c
    date.c
    dir.c
    fc.c
    fileops.c
    longcommand.c
    mode.c
    more.c
    redirect.c
    script.c
    time.c
    title.c
    tree.c
    type.c
    where.c
    testlist.c)

add_executable(cmd_apitest ${SOURCE})
target_link_libraries(cmd_apitest wine ${PSEH_LIB})
set_module_type(cmd_apitest win32cui)
add_importlibs(cmd_apitest advapi32 shell32 shlwapi user32 msvcrt kernel32)
add_rostests_file(TARGET cmd_apitest)
