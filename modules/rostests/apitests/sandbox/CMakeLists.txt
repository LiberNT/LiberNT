
list(APPEND SOURCE
    AppContainer.c
    AppContainerToken.c
    Broker.c
    Desktop.c
    Integrity.c
    JobLifecycle.c
    JobMemory.c
    JobUi.c
    KernelBase.c
    Mitigations.c
    PrivateNamespace.c
    RestrictedToken.c
    SecurityApi.c
    StartupImageLoad.c
    Uipi.c)

list(APPEND PCH_SKIP_SOURCE
    NetworkSummary.c
    testlist.c)

add_executable(sandbox_apitest
    ${SOURCE}
    ${PCH_SKIP_SOURCE})

add_executable(sandbox_helper
    helper.c)

add_library(sandbox_unsigned MODULE
    unsigned.c)

spec2def(sandbox_imagedll.dll sandbox_imagedll.spec ADD_IMPORTLIB)
add_library(sandbox_imagedll MODULE
    imagedll.c
    ${CMAKE_CURRENT_BINARY_DIR}/sandbox_imagedll.def)

add_executable(sandbox_imagechild
    imagechild.c)

target_link_libraries(sandbox_apitest wine ${PSEH_LIB})
set_module_type(sandbox_apitest win32cui)
add_importlibs(sandbox_apitest advapi32 user32 gdi32 userenv ole32 iphlpapi msvcrt kernel32 ntdll)
add_pch(sandbox_apitest precomp.h "${PCH_SKIP_SOURCE}")
add_dependencies(sandbox_apitest sandbox_helper sandbox_unsigned sandbox_imagechild sandbox_imagedll)

set_module_type(sandbox_helper win32gui ENTRYPOINT mainCRTStartup)
add_importlibs(sandbox_helper msvcrt kernel32 ntdll)

set_module_type(sandbox_unsigned win32dll ENTRYPOINT DllMain 12)
add_importlibs(sandbox_unsigned kernel32)

set_module_type(sandbox_imagedll win32dll ENTRYPOINT DllMain 12)
add_importlibs(sandbox_imagedll kernel32)

set_module_type(sandbox_imagechild win32cui)
add_importlibs(sandbox_imagechild sandbox_imagedll msvcrt kernel32 ntdll)
add_dependencies(sandbox_imagechild sandbox_imagedll)

add_rostests_file(TARGET sandbox_apitest)
add_rostests_file(TARGET sandbox_helper)
add_rostests_file(TARGET sandbox_unsigned)
add_rostests_file(TARGET sandbox_imagedll)
add_rostests_file(TARGET sandbox_imagechild)
