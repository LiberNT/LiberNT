#[=[
PROJECT:     LiberNT host-native tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Direct3D 12 runtime host regression tests
COPYRIGHT:   Copyright 2026 LiberNT
]=]

enable_language(CXX)

host_c_test(NAME d3d12.format_snapshot SOURCE t_format_snapshot.c COMPONENT d3d12
            DEFINES _WINSOCKAPI_ _WINSOCK2API_)
host_c_test(NAME d3d12.depth_unordered_access SOURCE t_depth_unordered_access.c COMPONENT d3d12
            DEFINES _WINSOCKAPI_ _WINSOCK2API_)
host_c_test(NAME d3d12.sampler_heap SOURCE t_sampler_heap.c COMPONENT d3d12
            DEFINES _WINSOCKAPI_ _WINSOCK2API_)
host_c_test(NAME d3d12.video_barriers SOURCE t_video_barriers.cpp COMPONENT d3d12
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/d3d12/native12_objects.cpp
            DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread stricmp=strcasecmp __WINE_D3DUKMDT_H
                    WIDL_EXPLICIT_AGGREGATE_RETURNS)
host_c_test(NAME d3d12.present_removed SOURCE t_present_removed.cpp COMPONENT d3d12
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/d3d12/native12.cpp
            DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread stricmp=strcasecmp __WINE_D3DUKMDT_H
                    WIDL_EXPLICIT_AGGREGATE_RETURNS)
host_c_test(NAME d3d12.queue_clock SOURCE t_queue_clock.cpp COMPONENT d3d12
            DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread stricmp=strcasecmp __WINE_D3DUKMDT_H
                    WIDL_EXPLICIT_AGGREGATE_RETURNS)
host_c_test(NAME d3d12.release_wait SOURCE t_release_wait.cpp COMPONENT d3d12
            DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread stricmp=strcasecmp __WINE_D3DUKMDT_H
                    WIDL_EXPLICIT_AGGREGATE_RETURNS)
host_c_test(NAME d3d12.newest_frame SOURCE t_newest_frame.cpp COMPONENT d3d12
            DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread stricmp=strcasecmp __WINE_D3DUKMDT_H
                    WIDL_EXPLICIT_AGGREGATE_RETURNS)
