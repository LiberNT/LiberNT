# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Mirror the SDK headers that use the C type long, with long made 32-bit as Windows has it
# COPYRIGHT:   Copyright 2026 LiberNT
#
# cmake -DDIRS="<dir>;<dir>..." -DOUT=<mirror root> -P lp64mirror.cmake
# DIRS is the include order of the target build. Each header that the target build would find first in a directory,
# and that uses long, is written to <OUT>/<path> with long, long int and unsigned long made int; long long and
# long double stay. The host include path puts <OUT> before the target directories.

file(REMOVE_RECURSE "${OUT}")
set(Claimed "")
foreach(Dir IN LISTS DIRS)
    file(GLOB_RECURSE Headers RELATIVE "${Dir}" "${Dir}/*.h" "${Dir}/*.inl")
    foreach(Header IN LISTS Headers)
        list(FIND Claimed "${Header}" Found)
        if(NOT Found EQUAL -1)
            continue()
        endif()
        file(STRINGS "${Dir}/${Header}" Uses REGEX "(^|[^A-Za-z0-9_.])long([^A-Za-z0-9_]|$)" LIMIT_COUNT 1)
        if(NOT Uses)
            continue()
        endif()
        file(READ "${Dir}/${Header}" Text)
        string(REGEX REPLACE "long[ \t]+long" "@HOSTLL@" Text "${Text}")
        string(REGEX REPLACE "long[ \t]+double" "@HOSTLD@" Text "${Text}")
        string(REGEX REPLACE "long[ \t]+int([^A-Za-z0-9_])" "int\\1" Text "${Text}")
        # Twice, as one match consumes the character the next one needs
        set(Text "\n${Text}")
        foreach(Pass 1 2)
            string(REGEX REPLACE "([^A-Za-z0-9_.])long([^A-Za-z0-9_])" "\\1int\\2" Text "${Text}")
        endforeach()
        string(REPLACE "@HOSTLL@" "long long" Text "${Text}")
        string(REPLACE "@HOSTLD@" "long double" Text "${Text}")
        string(SUBSTRING "${Text}" 1 -1 Text)
        # The kernel's view of the shared user data cannot be mapped on the host: it shares the user page, which hostrt maps
        string(REGEX REPLACE "(#define[ \t]+KI_USER_SHARED_DATA[ \t]+)0xFFFFF78000000000ULL" "\\10x7FFE0000ULL" Text "${Text}")
        file(WRITE "${OUT}/${Header}" "${Text}")
    endforeach()
    list(APPEND Claimed ${Headers})
endforeach()
