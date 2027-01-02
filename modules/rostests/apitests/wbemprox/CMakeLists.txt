
list(APPEND SOURCE
    AsyncQuery.c
    ClassDefinition.c
    ClassEnum.c
    BaseClass.c
    DiskPartition.c
    common.c
    decoupled.c
    EventQueryError.c
    Firmware.c
    InstanceEvent.c
    Marshal.c
    MarshalObject.c
    NetClass.c
    NetModules.c
    NewClass.c
    ObjectPath.c
    PhysicalMemory.c
    PlainString.c
    PnPEntity.c
    DeviceClasses.c
    ProcessCommandLine.c
    ProcessMethod.c
    ProcessProperty.c
    ProcessStartup.c
    Projection.c
    RegistryMethod.c
    repository.c
    SerialPort.c
    ServiceProperty.c
    StatusText.c
    testlist.c
    USBHub.c)

add_executable(wbemprox_apitest ${SOURCE})
set_module_type(wbemprox_apitest win32cui)
target_link_libraries(wbemprox_apitest uuid)
add_importlibs(wbemprox_apitest iphlpapi ws2_32 setupapi ole32 oleaut32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET wbemprox_apitest)
