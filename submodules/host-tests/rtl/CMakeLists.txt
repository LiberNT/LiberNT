# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Kernel RTL host-test build configuration
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

set(address OPTIONS -O1 -fsanitize=address,undefined -fno-omit-frame-pointer LIBS -fsanitize=address,undefined)
host_c_test(NAME rtl_rbtree SOURCE t_rbtree.c COMPONENT rtl OPTIONS -O2 TIMEOUT 20)
host_c_test(NAME rtl_rbtree_asan SOURCE t_rbtree.c COMPONENT rtl ${address} TIMEOUT 20)
host_c_test(NAME rtl_assert SOURCE t_assert.c COMPONENT rtl TIMEOUT 20)
host_c_test(NAME rtl_sidhash SOURCE t_sidhash.c COMPONENT rtl OPTIONS -O1 -fno-builtin -fsanitize=address
    -fno-omit-frame-pointer LIBS -fsanitize=address SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/sid.c TIMEOUT 20)

set(thread LIBS -fsanitize=thread pthread OPTIONS -O1 -fsanitize=thread -fno-omit-frame-pointer)
foreach(lock srw critsec)
    host_c_test(NAME rtl_${lock} SOURCE t_${lock}.c COMPONENT rtl OPTIONS -O2 LIBS pthread)
    host_c_test(NAME rtl_${lock}_tsan SOURCE t_${lock}.c COMPONENT rtl ${thread})
endforeach()
host_c_test(NAME rtl_pushlock SOURCE t_pushlock.c COMPONENT ntoskrnl OPTIONS -O2 LIBS pthread)
# The debug assertions of the owner read the lock with plain accesses: only a release build has none for the sanitizer
host_c_test(NAME rtl_pushlock_tsan SOURCE t_pushlock.c COMPONENT ntoskrnl ${thread} -UDBG -DDBG=0)
host_c_test(NAME rtl_fls SOURCE t_fls.c COMPONENT rtl DEFINES DECLSPEC_HOTPATCH= LIBS pthread)
host_c_test(NAME rtl_fls_asan SOURCE t_fls.c COMPONENT rtl DEFINES DECLSPEC_HOTPATCH= OPTIONS -O1 -fsanitize=address,undefined
    -fno-omit-frame-pointer LIBS -fsanitize=address,undefined pthread)
host_c_test(NAME rtl_fls_tsan SOURCE t_fls.c COMPONENT rtl DEFINES DECLSPEC_HOTPATCH= ${thread})

host_c_test(NAME rtl_loadertext SOURCE t_loadertext.c COMPONENT blrtl
    OPTIONS -O1 -fno-builtin -fsanitize=address,undefined -fno-omit-frame-pointer LIBS -fsanitize=address,undefined TIMEOUT 20)

host_c_test(NAME rtl.unicode_string_printfex SOURCE t_unicode_string_printfex.c TIMEOUT 20)

host_c_test(NAME rtl_integer SOURCE t_integer.c COMPONENT rtl OPTIONS -O2 TIMEOUT 20)
