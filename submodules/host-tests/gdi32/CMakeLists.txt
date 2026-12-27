#[=[
PROJECT:     LiberNT host-native tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     The logic of gdi32
COPYRIGHT:   Copyright 2026 LiberNT
]=]

host_c_test(NAME gdi32.fallback_cache SOURCE t_fallback_cache.c COMPONENT user32)

set(UNISCRIBE_DIR ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/gdi32/wine/uniscribe)
host_c_test(NAME gdi32.long_text SOURCE t_long_text.c COMPONENT user32
    SOURCES ${UNISCRIBE_DIR}/usp10.c ${UNISCRIBE_DIR}/bidi.c ${UNISCRIBE_DIR}/bracket.c ${UNISCRIBE_DIR}/direction.c
    DEFINES _WINSOCK2API_ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS malloc=TestMalloc calloc=TestCalloc realloc=TestRealloc
    OPTIONS -fsanitize-coverage=trace-pc -ftrivial-auto-var-init=pattern)
