
list(APPEND SOURCE
    CounterData.c
    CounterSamples.c
    DataSource.c
    Defaults.c
    DiskData.c
    EnumObjectItems.c
    ExpandPath.c
    FormatFromRawValue.c
    MakePath.c
    NameLookup.c
    NetworkData.c
    ParsePath.c
    ProcessData.c
    ProcessorFrequency.c
    ProcessorTotal.c
    Statistics.c
    testlist.c)

add_executable(pdh_apitest ${SOURCE})
set_module_type(pdh_apitest win32cui)
add_importlibs(pdh_apitest pdh powrprof msvcrt kernel32 ntdll)
add_rostests_file(TARGET pdh_apitest)
