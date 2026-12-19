
add_definitions(-D_KERNEL32_ -D_KERNELBASE_)

add_library(kernelbase_loader loader.c)
target_link_libraries(kernelbase_loader PRIVATE pseh)
add_dependencies(kernelbase_loader psdk)
