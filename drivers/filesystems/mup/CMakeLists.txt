
list(APPEND SOURCE
     forward.c
     mup.c
     provider.c
     redirect.c
     dfs.h
     mup.h)

add_library(mup MODULE ${SOURCE} mup.rc)
set_module_type(mup kernelmodedriver)
add_importlibs(mup ntoskrnl hal)
add_pch(mup mup.h SOURCE)
add_cd_file(TARGET mup DESTINATION libernt/system32/drivers FOR all)
