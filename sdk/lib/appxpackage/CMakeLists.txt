
include_directories(${LIBERNT_SOURCE_DIR}/sdk/include/libernt/libs/zlib)

list(APPEND SOURCE
    blockmap.c
    bundle.c
    inflate.c
    manifest.c
    memory.c
    name.c
    package.c
    stream.c
    xml.c
    zip.c
    appxpackage_p.h)

# Whoever links this also needs zlib, uuid and the import libraries of bcrypt and xmllite
add_library(appxpackage ${SOURCE})
add_dependencies(appxpackage psdk)
