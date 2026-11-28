
#
# KbdAccess: keyboard port fixture for the accessibility (StickyKeys,
# MouseKeys, FilterKeys, ToggleKeys) tests
#
add_library(kbdaccess_drv MODULE KbdAccess_drv.c)
set_module_type(kbdaccess_drv kernelmodedriver)
add_importlibs(kbdaccess_drv ntoskrnl hal)
add_rostests_file(TARGET kbdaccess_drv)
