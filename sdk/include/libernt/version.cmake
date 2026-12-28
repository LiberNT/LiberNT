option(NO_REACTOS_BUILDNO "If true, disables the generation of buildno.h and version.h for each configure" OFF)

if (NOT NO_REACTOS_BUILDNO)
    string(TIMESTAMP KERNEL_VERSION_BUILD %Y%m%d UTC)
else()
    set(KERNEL_VERSION_BUILD "custom")
endif()

set(COPYRIGHT_YEAR "2026")

# KERNEL_VERSION_BUILD_TYPE is "dev" for Git builds
# or "RC1", "RC2", "" for releases.
set(KERNEL_VERSION_BUILD_TYPE "dev")

if(NOT LIBERNT_BUILD_NUMBER)
    set(LIBERNT_BUILD_NUMBER "$ENV{GITHUB_RUN_NUMBER}")
endif()
if(NOT LIBERNT_BUILD_NUMBER MATCHES "^[0-9]+$")
    set(LIBERNT_BUILD_NUMBER 0)
endif()

# Get Git revision through "git describe"
set(COMMIT_HASH "unknown-hash")
set(REVISION "unknown-revision")
set(RELEASE_NUMBER 0)

if((EXISTS "${REACTOS_SOURCE_DIR}/.git") AND (NOT NO_REACTOS_BUILDNO))
    find_package(Git)
    if(GIT_FOUND)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
            WORKING_DIRECTORY ${REACTOS_SOURCE_DIR}
            OUTPUT_VARIABLE GIT_COMMIT_HASH
            RESULT_VARIABLE GIT_CALL_RESULT
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        if(GIT_CALL_RESULT EQUAL 0)
            set(COMMIT_HASH "${GIT_COMMIT_HASH}")
        endif()

        execute_process(
            COMMAND "${GIT_EXECUTABLE}" describe --abbrev=7 --long --always
            WORKING_DIRECTORY ${REACTOS_SOURCE_DIR}
            OUTPUT_VARIABLE GIT_DESCRIBE_REVISION
            RESULT_VARIABLE GIT_CALL_RESULT
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        if(GIT_CALL_RESULT EQUAL 0)
            set(REVISION "${GIT_DESCRIBE_REVISION}")
        endif()

        execute_process(
            COMMAND "${GIT_EXECUTABLE}" tag --list "release-*" --sort=-v:refname
            WORKING_DIRECTORY ${REACTOS_SOURCE_DIR}
            OUTPUT_VARIABLE GIT_RELEASE_TAGS
            ERROR_QUIET
        )
        # A shallow clone, such as the one CI builds, has no tags of its own
        if(NOT GIT_RELEASE_TAGS MATCHES "release-[0-9]+\n")
            execute_process(
                COMMAND "${CMAKE_COMMAND}" -E env GIT_TERMINAL_PROMPT=0
                        "${GIT_EXECUTABLE}" ls-remote --tags --refs --sort=-v:refname origin "refs/tags/release-*"
                WORKING_DIRECTORY ${REACTOS_SOURCE_DIR}
                OUTPUT_VARIABLE GIT_RELEASE_TAGS
                ERROR_QUIET
                TIMEOUT 30
            )
        endif()
        if(GIT_RELEASE_TAGS MATCHES "release-([0-9]+)\n")
            set(RELEASE_NUMBER "${CMAKE_MATCH_1}")
        endif()
    endif()
endif()

set(KERNEL_VERSION "${RELEASE_NUMBER}-${WINARCH}")
if(NOT KERNEL_VERSION_BUILD_TYPE STREQUAL "")
    set(KERNEL_VERSION "${KERNEL_VERSION}-${KERNEL_VERSION_BUILD_TYPE}")
endif()

configure_file(sdk/include/libernt/version.h.cmake ${REACTOS_BINARY_DIR}/sdk/include/libernt/version.h)
configure_file(sdk/include/libernt/buildno.h.cmake ${REACTOS_BINARY_DIR}/sdk/include/libernt/buildno.h)
