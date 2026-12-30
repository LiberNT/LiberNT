# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the bounded command runner with controlled child outcomes
# COPYRIGHT:   Copyright 2026 LiberNT

set(runner "${CMAKE_CURRENT_BINARY_DIR}/runner.h")
host_extract("${runner}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/apitests/cmdutils/run.c"
    BLOCKS "#define TOOL_BOUND_MS" "#define TOOL_BOUND_MS"
    FUNCTIONS ReadStream RunToolBoundedOn RunToolBounded CaptureStream RunToolClosedOutput CheckClosedOutput)
add_executable(cmdutils_capture capture.c "${runner}")
target_include_directories(cmdutils_capture PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME cmdutils.capture COMMAND cmdutils_capture)

set(tool "${LIBERNT_HOST_SOURCE_ROOT}/base/applications/cmdutils/reg")
set(prompt "${CMAKE_CURRENT_BINARY_DIR}/prompt.h")
host_extract("${prompt}" SOURCE "${tool}/reg.c" FUNCTIONS ask_confirm)
add_executable(cmdutils_prompt prompt.c "${prompt}")
target_include_directories(cmdutils_prompt PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

set(local "${tool}/lang/tr-TR.rc")
set(fallback "${tool}/lang/libernt-en-US.rc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${local}" "${fallback}")
file(STRINGS "${local}" answers REGEX "^ +STRING_(YES|NO),")
file(STRINGS "${fallback}" messages REGEX "^ +STRING_LNT_(CONFIRM_KEYS|OVERWRITE_VALUE),")
foreach(entry IN LISTS answers messages)
    string(REGEX REPLACE "^ +([A-Z_]+), +" "\\1=L" definition "${entry}")
    target_compile_definitions(cmdutils_prompt PRIVATE "${definition}")
endforeach()
add_test(NAME cmdutils.prompt COMMAND cmdutils_prompt)

set(cmdtests "${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/apitests/cmdutils")
set(folder "${CMAKE_CURRENT_BINARY_DIR}/folder.h")
set(groups "${CMAKE_CURRENT_BINARY_DIR}/groups.h")
host_extract("${folder}" SOURCE "${cmdtests}/run.c" FUNCTIONS CreateTestFolder)
host_extract("${groups}" SOURCE "${cmdtests}/comp.c"
    BLOCKS "typedef struct _COMP_TEST" "static WCHAR Folder"
    FUNCTIONS TestCompare TestSetsAndAnswers TestCountsAndLineEnds TestRepeatedSwitches
              TestLineTotalsAndNames TestPromptOptions TestCodePages
    FROM "START_TEST(comp)")
add_executable(cmdutils_comp_fixture comp_fixture.c "${folder}" "${groups}")
target_include_directories(cmdutils_comp_fixture PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME cmdutils.comp_fixture COMMAND cmdutils_comp_fixture)

set(fc_output "${CMAKE_CURRENT_BINARY_DIR}/fc_output.h")
host_extract("${fc_output}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/base/applications/cmdutils/fc/fc.c"
    BLOCKS "#define FC_PATH_LENGTH" "#define FC_MESSAGE_LENGTH" "static CHAR Bytes" "static CHAR Bytes"
    FUNCTIONS WriteText)
add_executable(cmdutils_fc_output fc_output.c "${fc_output}")
target_include_directories(cmdutils_fc_output PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME cmdutils.fc_output COMMAND cmdutils_fc_output)

set(fc_sets "${CMAKE_CURRENT_BINARY_DIR}/fc_sets.h")
host_extract("${fc_sets}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/base/applications/cmdutils/fc/fc.c"
    BLOCKS "#define FC_READ_SIZE" "#define FC_READ_SIZE" "#define FC_SAME" "#define FC_ERROR"
           "typedef struct _FC_OPTIONS" "} FC_FILE" "static FC_FILE Files" "static FC_FILE Files"
    FUNCTIONS FreeLine DropLines CloseFiles CompareSets)
add_executable(cmdutils_fc_sets fc_sets.c "${fc_sets}")
target_include_directories(cmdutils_fc_sets PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME cmdutils.fc_sets COMMAND cmdutils_fc_sets)

set(choice_pipe "${CMAKE_CURRENT_BINARY_DIR}/choice_pipe.h")
host_extract("${choice_pipe}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/base/applications/cmdutils/choice/choice.c"
    BLOCKS "typedef struct _KEY_READER" "} KEY_READER"
    FUNCTIONS RemainingTime ReadFileKey ReadKey)
add_executable(cmdutils_choice_pipe choice_pipe.c "${choice_pipe}")
target_include_directories(cmdutils_choice_pipe PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME cmdutils.choice_pipe COMMAND cmdutils_choice_pipe)

set(replace_time "${CMAKE_CURRENT_BINARY_DIR}/replace_time.h")
host_extract("${replace_time}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/base/applications/cmdutils/replace/replace.c"
    BLOCKS "enum" "};" FUNCTIONS replace)
add_executable(cmdutils_replace_time replace_time.c "${replace_time}")
target_include_directories(cmdutils_replace_time PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME cmdutils.replace_time COMMAND cmdutils_replace_time)

set(sort_output "${CMAKE_CURRENT_BINARY_DIR}/sort_output.h")
host_extract("${sort_output}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/base/applications/cmdutils/sort/sort.c"
    BLOCKS "#define SORT_FAILED" "#define SORT_CHUNK" "typedef struct _SORT_RECORD" "} SORT_WRITER"
    FUNCTIONS FlushOutput ReserveOutput WriteRecord WriteRecords)
add_executable(cmdutils_sort_output sort_output.c "${sort_output}")
target_include_directories(cmdutils_sort_output PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME cmdutils.sort_output COMMAND cmdutils_sort_output)

host_extract("${CMAKE_CURRENT_BINARY_DIR}/xcopy_restartable.h"
    SOURCE "${REACTOS_HOST_SOURCE_ROOT}/base/applications/cmdutils/xcopy/xcopy.c"
    BLOCKS "static int XCOPY_DoCopy(" "}"
    FUNCTIONS is_whitespace skip_whitespace is_digit get_arg strip_quotes XCOPY_ParseValueSwitch XCOPY_ParseCommandLine)
host_c_test(NAME cmdutils.xcopy_restartable SOURCE xcopy_restartable.c INCLUDES "${CMAKE_CURRENT_BINARY_DIR}"
    SOURCES "${CMAKE_CURRENT_BINARY_DIR}/xcopy_restartable.h")
