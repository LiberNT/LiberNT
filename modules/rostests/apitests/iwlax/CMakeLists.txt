
list(APPEND SOURCE
    TestSupport.c
    RxTrans.c
    ScanTest.c
    MlmeTest.c
    FwTest.c
    CtxtTest.c
    HtTest.c
    RxBaTest.c
    TxTest.c
    MvmTest.c
    OidTest.c
    testlist.c)

include_directories(${REACTOS_SOURCE_DIR}/drivers/network/dd/iwlax)
add_executable(iwlax_apitest ${SOURCE})
set_module_type(iwlax_apitest win32cui)
add_importlibs(iwlax_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET iwlax_apitest)
