
add_executable(mf_apitest DecoderClasses.c DecoderEnum.c DecoderSurfaces.c PMPSession.c WmaDecoder.c testlist.c)
set_module_type(mf_apitest win32cui)
target_link_libraries(mf_apitest uuid mfuuid)
add_importlibs(mf_apitest d3d11 mfplat ole32 advapi32 msvcrt kernel32)
if(TARGET ffmpeg)
    target_compile_definitions(mf_apitest PRIVATE HAVE_DECODERS)
endif()
add_rostests_file(TARGET mf_apitest)
