
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl)
add_rpc_files(client ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl/appxsvc.idl)

list(APPEND SOURCE
    AnalyticsInfo.c
    AppInstallManager.c
    Calendar.c
    CodecQuery.c
    CoreApplication.c
    DateTimeFormatting.c
    DesignMode.c
    DispatcherQueue.c
    DisplayInformationInterop.c
    GraphicsCapture.c
    guid.c
    HString.c
    HttpClient.c
    HttpContentSignature.c
    Language.c
    MediaSessionManager.c
    NotificationData.c
    NumberFormatting.c
    PackageManager.c
    ParameterizedIid.c
    PdfRenderer.c
    PenDevice.c
    PowerManager.c
    RoRegistration.c
    shortcut.c
    SignedPackage.c
    StringList.c
    ToastHistory.c
    ToastNotification.c
    TypeRefProperties.c
    ValueSet.c
    XmlDocument.c
    testlist.c)

add_executable(winrt_apitest ${SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/appxsvc_c.c)
target_link_libraries(winrt_apitest ${PSEH_LIB} uuid mfuuid)
set_module_type(winrt_apitest win32cui)
add_importlibs(winrt_apitest wintypes combase netapi32 ole32 shell32 crypt32 rpcrt4 advapi32 user32 gdi32 ws2_32 msvcrt kernel32 ntdll)
add_delay_importlibs(winrt_apitest mfplat)
add_dependencies(winrt_apitest psdk)
add_rostests_file(TARGET winrt_apitest)
