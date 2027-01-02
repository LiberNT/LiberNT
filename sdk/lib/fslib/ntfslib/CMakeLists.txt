
add_library(ntfslib chkdsk.c ntfslib.c)
add_dependencies(ntfslib psdk)
target_link_libraries(ntfslib ntfslib_format ntfslib_new ntfslib_new_um)
