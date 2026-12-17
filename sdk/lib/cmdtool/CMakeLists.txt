
add_library(cmdtool STATIC cmdtool.c)
add_dependencies(cmdtool xdk)
target_include_directories(cmdtool INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
