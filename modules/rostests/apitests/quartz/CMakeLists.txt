# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build file of the filter graph API tests
# COPYRIGHT:   Copyright 2026 LiberNT

list(APPEND SOURCE
    AviFrameTime.c
    AudioStreamFormats.c
    AudioStreamStatus.c
    AudioStreamTimes.c
    DecoderFrameSize.c
    FilterGraphPosition.c
    MpegAudioChannels.c
    StreamMediaType.c
    StreamSampleFormat.c
    VideoWindowPosition.c
    testlist.c)

add_executable(quartz_apitest ${SOURCE})
target_link_libraries(quartz_apitest strmiids uuid)
set_module_type(quartz_apitest win32cui)
add_importlibs(quartz_apitest msvfw32 ole32 user32 msvcrt kernel32)
add_rostests_file(TARGET quartz_apitest)
