# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Exercise the file command tests with controlled child lifetimes
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME cmd.fixture SOURCE fixture.c INCLUDES "${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/apitests/include")
host_c_test(NAME cmd.move SOURCE move.c COMPONENT cmd)
host_c_test(NAME cmd.prompt SOURCE prompt.c COMPONENT cmd)

set(local "${LIBERNT_HOST_SOURCE_ROOT}/base/shell/cmd/lang/fr-FR.rc")
set(fallback "${LIBERNT_HOST_SOURCE_ROOT}/base/shell/cmd/lang/en-US.rc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${local}" "${fallback}")
file(STRINGS "${local}" answers REGEX "^ +WCMD_(YES|NO|ALL),")
file(STRINGS "${fallback}" messages REGEX "^ +WCMD_LNT_(OVERWRITE_KEYS|OVERWRITE),")
foreach(entry IN LISTS answers messages)
    string(REGEX REPLACE "^ +WCMD_([A-Z_]+), +" "TEST_\\1=L" definition "${entry}")
    target_compile_definitions(cmd_prompt PRIVATE "${definition}")
endforeach()
