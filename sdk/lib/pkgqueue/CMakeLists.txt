
add_library(pkgqueue
    pkgqcore.c
    pkgqrun.c
    pkgqview.c)

add_dependencies(pkgqueue psdk)
