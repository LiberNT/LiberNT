
add_library(pkgqueue
    pkgqcache.c
    pkgqcore.c
    pkgqrun.c
    pkgqview.c)

add_dependencies(pkgqueue psdk)
