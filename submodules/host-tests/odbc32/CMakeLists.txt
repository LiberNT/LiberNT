# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     ODBC driver manager tests
# COPYRIGHT:   Copyright 2026 LiberNT

# The library exports both names for one function
set(AnsiNames "")
foreach(Name SQLBrowseConnect SQLColAttribute SQLColAttributes SQLColumns SQLConnect
             SQLDescribeCol SQLDriverConnect SQLError SQLExecDirect SQLGetConnectAttr
             SQLGetCursorName SQLGetDescField SQLGetDescRec SQLGetDiagField SQLGetDiagRec
             SQLGetInfo SQLGetStmtAttr SQLNativeSql SQLPrepare SQLSetConnectAttr
             SQLSetCursorName SQLSetDescField SQLSetStmtAttr SQLTables)
    list(APPEND AnsiNames -Wl,--defsym=${Name}A=${Name})
endforeach()
set(ApiTests ${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/apitests/odbc32)
host_c_test(NAME odbc32.wide_driver SOURCE t_wide_driver.c
            SOURCES testansidriver.c testdriver.c ${ApiTests}/AnsiDriver.c ${ApiTests}/ConnectString.c
                    ${ApiTests}/PassedText.c ${ApiTests}/WideDriver.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/odbc32
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/include/names.h" -fsanitize=address -fsanitize-recover=address
                    -fno-omit-frame-pointer -ffunction-sections -fdata-sections
            LIBS -fsanitize=address -Wl,--gc-sections ${AnsiNames})
