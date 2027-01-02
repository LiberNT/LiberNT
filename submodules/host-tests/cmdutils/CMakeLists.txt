# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the bounded command runner with controlled child outcomes
# COPYRIGHT:   Copyright 2026 LiberNT

set(apitests "${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/apitests")
host_c_test(NAME cmdutils.capture SOURCE capture.c INCLUDES "${apitests}/include")
host_c_test(NAME cmdutils.comp_fixture SOURCE comp_fixture.c INCLUDES "${apitests}/include" SOURCES "${apitests}/cmdutils/run.c")

set(tools "${LIBERNT_HOST_SOURCE_ROOT}/base/applications/cmdutils")
host_c_test(NAME cmdutils.fc_output SOURCE fc_output.c)
host_c_test(NAME cmdutils.fc_sets SOURCE fc_sets.c)
host_c_test(NAME cmdutils.choice_pipe SOURCE choice_pipe.c)
host_c_test(NAME cmdutils.replace_time SOURCE replace_time.c DEFINES UNICODE _UNICODE
            INCLUDES "${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/conutils")
host_c_test(NAME cmdutils.sort_output SOURCE sort_output.c DEFINES _WIN32_WINNT=0xA00)
host_c_test(NAME cmdutils.xcopy_restartable SOURCE xcopy_restartable.c DEFINES __WINESRC__)
if(HOSTWDK_WINDRES AND HOSTWDK_RC_CLANG)
    # reg.c passes the address of a va_list parameter, which has another type where va_list is an array
    host_c_test(NAME cmdutils.prompt SOURCE prompt.c DEFINES __WINESRC__ OPTIONS -Wno-incompatible-pointer-types)
    host_resources(cmdutils.prompt ${tools}/reg/reg.rc LANGUAGE_TR_TR LANGUAGE_EN_US)
endif()
set(format_source "${LIBERNT_HOST_SOURCE_ROOT}/base/system/format/format.c")
set(format_includes "${LIBERNT_HOST_SOURCE_ROOT}/base/system/format" "${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/conutils")
host_c_test(NAME cmdutils.format_callback SOURCE format_callback.c SOURCES "${format_source}"
    DEFINES UNICODE _UNICODE INCLUDES "${format_includes}")
host_c_test(NAME cmdutils.format_noprompt SOURCE format_noprompt.c SOURCES "${format_source}"
    DEFINES UNICODE _UNICODE INCLUDES "${format_includes}")
