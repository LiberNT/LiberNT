
remove_definitions(-D_WIN32_WINNT=${LIBERNT_TARGET_NT} -DWINVER=${LIBERNT_TARGET_NT})

add_subdirectory(loader)

add_definitions(
    -D__WINESRC__
    -D_WINE
    -D_KERNELBASE_)

include_directories(BEFORE ${LIBERNT_SOURCE_DIR}/sdk/include/wine)

add_subdirectory(wine)

include(${LIBERNT_SOURCE_DIR}/sdk/cmake/wow64guest.cmake)
wow64_guest_spec(KERNELBASE_SPEC kernelbase.spec)
spec2def(kernelbase.dll ${KERNELBASE_SPEC} ADD_IMPORTLIB)

add_library(kernelbase MODULE
    ApiSetQuery.c
    AppCompat.c
    AppContainer.c
    AppInitDlls.c
    CancelSynchronousIo.c
    ConsoleLegacy.c
    CpuSets.c
    DllMain.c
    Enclave.c
    AppModelToken.c
    FileApis.c
    FileInformation.c
    IntegratedDisplay.c
    MemoryApi.c
    NlsScripts.c
    OfferMemory.c
    PackageFamily.c
    PackageIndex.c
    PackageInfo.c
    PackageNames.c
    PssSnapshot.c
    PersistedState.c
    Security.c
    ServiceSession.c
    StringReference.c
    SyncObjects.c
    UnknownLocale.c
    VirtualAlloc2.c
    VolumeInformation.c
    WerRegistration.c
    WerRuntime.c
    Wow64Directory.c
    XState.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/string/wcsnlen.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/drivers/rsna_supplicant/rsna_sha256.c
    ${LIBERNT_SOURCE_DIR}/dll/win32/dwrite/scripts.c
    kernelbase.rc
    ${CMAKE_CURRENT_BINARY_DIR}/kernelbase_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/kernelbase.def)

target_include_directories(kernelbase PRIVATE ${LIBERNT_SOURCE_DIR}/sdk/lib/drivers/rsna_supplicant)
set_module_type(kernelbase win32dll ENTRYPOINT DllMain 12)
wow64_guest_transition(kernelbase)
target_link_libraries(kernelbase appxindex_kernelbase psapi_static kernelbase_static kernelbase_loader kernel32_shared win32_registry_hkcr wine chkstk uuid)
add_importlibs(kernelbase kernel32 ntdll)
add_dependencies(kernelbase psdk errcodes
    errcodes_bg_message_resources
    errcodes_de_message_resources
    errcodes_ja_message_resources
    errcodes_pl_message_resources
    errcodes_ro_message_resources
    errcodes_ru_message_resources
    errcodes_zh_cn_message_resources
    errcodes_zh_tw_message_resources)
add_cd_file(TARGET kernelbase DESTINATION libernt/system32 FOR all)

spec2def(kernelbase_ros.dll kernelbase_ros.spec ADD_IMPORTLIB)
add_library(kernelbase_ros MODULE
    ${CMAKE_CURRENT_BINARY_DIR}/kernelbase_ros_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/kernelbase_ros.def)
set_module_type(kernelbase_ros win32dll ENTRYPOINT 0)
add_dependencies(kernelbase_ros kernelbase)
add_cd_file(TARGET kernelbase_ros DESTINATION libernt/system32 FOR all)
