
add_library(appxindex appxindex.c path.c)
add_dependencies(appxindex psdk)

# The copy inside kernelbase calls the module's own exports directly
add_library(appxindex_kernelbase appxindex.c)
target_compile_definitions(appxindex_kernelbase PRIVATE _KERNELBASE_)
add_dependencies(appxindex_kernelbase psdk)
