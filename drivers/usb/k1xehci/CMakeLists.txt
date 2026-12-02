#
# PROJECT:     LiberNT SpacemiT K1 EHCI Filter Driver
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Build rules
# COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
#

add_library(k1xehci MODULE k1xehci.c k1xehci.rc)
set_module_type(k1xehci kernelmodedriver)
add_importlibs(k1xehci ntoskrnl hal)
add_cd_file(TARGET k1xehci DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(k1xehci k1xehci.inf)
