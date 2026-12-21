
add_library(perfprov perfprov.c)
target_include_directories(perfprov PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
add_dependencies(perfprov psdk xdk)
