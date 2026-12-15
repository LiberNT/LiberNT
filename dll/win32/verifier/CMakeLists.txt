
spec2def(verifier.dll verifier.spec)

list(APPEND SOURCE
    checks.c
    dph.c
    engine.c
    verifier.c
    ${CMAKE_CURRENT_BINARY_DIR}/verifier.def
    ${CMAKE_CURRENT_BINARY_DIR}/verifier_stubs.c)

add_library(verifier MODULE ${SOURCE})
set_module_type(verifier win32dll UNICODE ENTRYPOINT DllMain 12)
target_link_libraries(verifier ${PSEH_LIB})
add_dependencies(verifier xdk)
add_importlibs(verifier ntdll)  # Only ntdll!
add_cd_file(TARGET verifier DESTINATION reactos/system32 FOR all)
