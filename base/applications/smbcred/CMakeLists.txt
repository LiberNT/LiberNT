include_directories(${REACTOS_SOURCE_DIR}/base/services/smbc)

set(creds_codecs ${REACTOS_SOURCE_DIR}/base/services/smbc/creds.c)
set_source_files_properties(${creds_codecs} PROPERTIES COMPILE_DEFINITIONS SMBC_CREDS_CODECS_ONLY COMPILE_FLAGS "-U_UNICODE -UUNICODE")
set_source_files_properties(smbcred.c PROPERTIES COMPILE_FLAGS "-U_UNICODE -UUNICODE")
add_executable(smbcred smbcred.c ${creds_codecs})
set_module_type(smbcred win32cui)
add_importlibs(smbcred credui shell32 msvcrt kernel32)
add_cd_file(TARGET smbcred DESTINATION reactos/system32 FOR all)
