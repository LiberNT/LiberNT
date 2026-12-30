
add_library(d3d12_runtime STATIC runtime.c kmt.c queue.c format.c view.c root.c resource.c heap.c query.c list.c support.c pipeline.c)
target_include_directories(d3d12_runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
add_dependencies(d3d12_runtime psdk)
