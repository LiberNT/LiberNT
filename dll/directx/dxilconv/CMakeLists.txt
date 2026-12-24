
spec2def(dxilconv.dll dxilconv.spec)
add_library(dxilconv MODULE
    main.cpp
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dxilconv.def)
set_property(TARGET dxilconv PROPERTY CXX_STANDARD 17)
set_property(TARGET dxilconv PROPERTY CXX_STANDARD_REQUIRED ON)
set_target_cpp_properties(dxilconv WITH_EXCEPTIONS WITH_RTTI)
set_module_type(dxilconv win32dll)
target_link_libraries(dxilconv dxc_dxbcconverter cppstl cpprt uuid)
add_importlibs(dxilconv ole32 oleaut32 advapi32 shell32 psapi user32 ucrtbase msvcrt kernel32 ntdll)
add_cd_file(TARGET dxilconv DESTINATION reactos/system32 FOR all)
add_cd_file(FILE "${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/dxc/LICENSE.TXT" DESTINATION reactos/3rdParty
            NAME_ON_CD DirectXShaderCompiler-LICENSE.TXT FOR all)
