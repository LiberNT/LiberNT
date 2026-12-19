
add_library(defraglib STATIC engine.c volume.c)
target_compile_definitions(defraglib PRIVATE UNICODE _UNICODE)
add_dependencies(defraglib xdk psdk)
target_include_directories(defraglib INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
