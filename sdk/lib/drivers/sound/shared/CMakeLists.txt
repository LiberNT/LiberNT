
include_directories(
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/sound)

add_library(audio time.c)
add_dependencies(audio bugcodes xdk)
