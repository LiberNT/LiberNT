add_definitions(-DUNICODE -D_UNICODE -DRDBSS_TRACKER)

include_directories(${LIBERNT_SOURCE_DIR}/drivers/filesystems/mup)

list(APPEND SOURCE
    rxce.c)

add_library(rxce ${SOURCE})
target_link_libraries(rxce PRIVATE pseh)
add_dependencies(rxce bugcodes xdk)
