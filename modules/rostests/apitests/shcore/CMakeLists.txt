list(APPEND SOURCE
    CopyScaleEvents.c
    FeatureStaging.c
    ForwardedOrdinals.c
    IsOSDomainMember.c
    RandomAccessStreams.c
    RegistryHelpers.c
    SiteServices.c
    StreamWinRtContract.c
    StringStreamsThreads.c
    Win81ExportSurface.c
    testlist.c)

add_executable(shcore_apitest ${SOURCE})
set_module_type(shcore_apitest win32cui)
target_link_libraries(shcore_apitest ${PSEH_LIB} uuid)
add_importlibs(shcore_apitest combase shlwapi ole32 user32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET shcore_apitest)
