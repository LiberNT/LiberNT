
list(APPEND SOURCE
    DamagedFonts.c
    EmbedFont.c
    Exports.c
    LoadEmbeddedFont.c
    testfont.c
    testlist.c)

add_executable(t2embed_apitest ${SOURCE})
target_link_libraries(t2embed_apitest ${PSEH_LIB})
set_module_type(t2embed_apitest win32cui)
add_importlibs(t2embed_apitest t2embed gdi32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET t2embed_apitest)
