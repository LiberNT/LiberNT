# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the wevtutil command
# COPYRIGHT:   Copyright 2026 LiberNT

list(APPEND SOURCE
    channels.c
    events.c
    main.c
    manifest.c
    manifest.h
    manifestreg.c
    options.c
    output.c
    publishers.c
    wevtutil.h
    xml.c
    xml.h)

add_executable(wevtutil ${SOURCE} wevtutil.rc)
set_module_type(wevtutil win32cui UNICODE)
target_link_libraries(wevtutil uuid)
add_importlibs(wevtutil wevtapi ole32 oleaut32 advapi32 user32 msvcrt kernel32)
add_cd_file(TARGET wevtutil DESTINATION reactos/system32 FOR all)
