
add_definitions(-DPROXY_DELEGATION)
include_directories(${CMAKE_CURRENT_BINARY_DIR})
add_rpcproxy_files(stubless.idl)

add_executable(ole32_apitest BitmapMarshal.c CancelObject.c CategoryDescription.c ClassLoadError.c ClassServerPath.c CoMisc.c CoWaitForMultipleObjects.c ElevationMoniker.c FreeThreadedIdentity.c FreeThreadedProxy.c GlobalInterfaceTable.c globaloptions.c HandleMarshal.c HStringMarshal.c ProxyThunks.c ReleaseMarshalData.c ${CMAKE_CURRENT_BINARY_DIR}/stubless_p.c ${CMAKE_CURRENT_BINARY_DIR}/proxy.dlldata.c initializespy.cpp localserver.c MtaCallTeardown.c ObjectCollectionMta.c RevokeDuringRegister.c revokeforeign.c ServerEndpoint.c ServerLaunch.c ServiceActivation.c storagestat.c SuspendedClass.c testlist.c uninitquit.c)
target_link_libraries(ole32_apitest wine uuid cpprt ${PSEH_LIB})
set_module_type(ole32_apitest win32cui)
add_importlibs(ole32_apitest user32 gdi32 shell32 ole32 oleaut32 rpcrt4 shlwapi advapi32 msvcrt kernel32)
add_rostests_file(TARGET ole32_apitest)
