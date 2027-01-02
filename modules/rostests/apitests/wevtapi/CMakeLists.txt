# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the Windows Event Log API tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(wevtapi_apitest Bookmark.c ChannelEnum.c ChannelConfig.c LogFile.c LogInfo.c LogSettings.c ChannelQuery.c EventQuery.c EventRender.c PublisherEnum.c PublisherFile.c PublisherMessage.c QueryLimits.c QueryStatus.c Subscribe.c testlist.c)
set_module_type(wevtapi_apitest win32cui)
target_link_libraries(wevtapi_apitest ${PSEH_LIB})
add_importlibs(wevtapi_apitest wevtapi advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET wevtapi_apitest)
