
add_definitions(-D__USE_W32_SOCKETS)

list(APPEND SOURCE
    main.c
    cmdAccounts.c
    cmdComputer.c
    cmdConfig.c
    cmdContinue.c
    cmdGroup.c
    cmdHelp.c
    cmdHelpMsg.c
    cmdLocalGroup.c
    cmdPause.c
    cmdSession.c
    cmdShare.c
    cmdStart.c
    cmdStatistics.c
    cmdStop.c
    cmdUse.c
    cmdView.c
    cmdUser.c
    net.h
    startwait.h)

add_executable(net ${SOURCE} net.rc)
add_pch(net net.h SOURCE)
# INTEGRATION (lanes B + C): `net use /user:` stores the account in the engine's credential store;
# creds.c's store part only (SMBC_CREDS_STORE_ONLY), outside net's precompiled header
set_source_files_properties(${REACTOS_SOURCE_DIR}/base/services/smbc/creds.c PROPERTIES COMPILE_DEFINITIONS SMBC_CREDS_STORE_ONLY)
target_sources(net PRIVATE ${REACTOS_SOURCE_DIR}/base/services/smbc/creds.c)
target_include_directories(net PRIVATE ${REACTOS_SOURCE_DIR}/base/services/smbc)
target_compile_definitions(net PRIVATE SMB_INTEGRATE_LANE_C)
set_module_type(net win32cui UNICODE)
target_link_libraries(net conutils)
add_dependencies(net net_msg)
add_importlibs(net advapi32 crypt32 netapi32 mpr msvcrt kernel32 ntdll)
add_cd_file(TARGET net DESTINATION reactos/system32 FOR all)
