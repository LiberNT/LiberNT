# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Kernel RTL host-test build configuration
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT MSVC)
    add_executable(rtl_loongarch64_unwind loongarch64/t_unwind.c)
    target_include_directories(rtl_loongarch64_unwind PRIVATE loongarch64
        ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/rtl ${REACTOS_HOST_SOURCE_ROOT}/sdk/include
        ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/loongarch64/boot
        ${REACTOS_HOST_SOURCE_ROOT}/bootloader/arch/loongarch64/tests
        ${REACTOS_HOST_SOURCE_ROOT}/bootloader/include)
    target_compile_features(rtl_loongarch64_unwind PRIVATE c_std_11)
    target_compile_options(rtl_loongarch64_unwind PRIVATE -O1 -g -Wall -Wextra -Werror
        -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    target_link_options(rtl_loongarch64_unwind PRIVATE -fsanitize=address,undefined)
    add_test(NAME rtl_loongarch64_unwind COMMAND rtl_loongarch64_unwind)
endif()

function(rtl_rbtree_variant NAME)
    add_executable(${NAME} t_rbtree.c ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/rtl/rbtree.c)
    target_include_directories(${NAME} PRIVATE include)
    target_compile_features(${NAME} PRIVATE c_std_11)
    target_compile_options(${NAME} PRIVATE -Wall -Wextra -Werror -g)
    add_test(NAME ${NAME} COMMAND ${NAME})
    set_tests_properties(${NAME} PROPERTIES TIMEOUT 20)
endfunction()

rtl_rbtree_variant(rtl_rbtree)
target_compile_options(rtl_rbtree PRIVATE -O2)

rtl_rbtree_variant(rtl_rbtree_asan)
target_compile_options(rtl_rbtree_asan PRIVATE -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(rtl_rbtree_asan PRIVATE -fsanitize=address,undefined)

function(rtl_srw_variant NAME)
    add_executable(${NAME} t_srw.c)
    target_include_directories(${NAME} PRIVATE srw)
    target_compile_features(${NAME} PRIVATE c_std_11)
    target_compile_options(${NAME} PRIVATE -Wall -Wextra -Werror -Wno-unused-parameter -g)
    target_link_libraries(${NAME} PRIVATE pthread)
    add_test(NAME ${NAME} COMMAND ${NAME})
    set_tests_properties(${NAME} PROPERTIES TIMEOUT 60)
endfunction()

rtl_srw_variant(rtl_srw)
target_compile_options(rtl_srw PRIVATE -O2)

rtl_srw_variant(rtl_srw_tsan)
target_compile_options(rtl_srw_tsan PRIVATE -O1 -fsanitize=thread -fno-omit-frame-pointer)
target_link_options(rtl_srw_tsan PRIVATE -fsanitize=thread)

function(rtl_critsec_variant NAME)
    add_executable(${NAME} t_critsec.c ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/rtl/critical.c)
    target_include_directories(${NAME} PRIVATE critsec)
    target_compile_features(${NAME} PRIVATE c_std_11)
    target_compile_options(${NAME} PRIVATE -Wall -Wextra -Werror -Wno-unused-parameter -g)
    target_link_libraries(${NAME} PRIVATE pthread)
    add_test(NAME ${NAME} COMMAND ${NAME})
    set_tests_properties(${NAME} PROPERTIES TIMEOUT 60)
endfunction()

rtl_critsec_variant(rtl_critsec)
target_compile_options(rtl_critsec PRIVATE -O2)

rtl_critsec_variant(rtl_critsec_tsan)
target_compile_options(rtl_critsec_tsan PRIVATE -O1 -fsanitize=thread -fno-omit-frame-pointer)
target_link_options(rtl_critsec_tsan PRIVATE -fsanitize=thread)

function(rtl_pushlock_variant NAME)
    add_executable(${NAME} t_pushlock.c ${REACTOS_HOST_SOURCE_ROOT}/ntos/ex/expushlock.c)
    target_include_directories(${NAME} PRIVATE pushlock)
    target_compile_features(${NAME} PRIVATE c_std_11)
    target_compile_options(${NAME} PRIVATE -Wall -Wextra -Werror -Wno-unused-parameter -g)
    target_link_libraries(${NAME} PRIVATE pthread)
    add_test(NAME ${NAME} COMMAND ${NAME})
    set_tests_properties(${NAME} PROPERTIES TIMEOUT 60)
endfunction()

rtl_pushlock_variant(rtl_pushlock)
target_compile_options(rtl_pushlock PRIVATE -O2)

rtl_pushlock_variant(rtl_pushlock_tsan)
target_compile_options(rtl_pushlock_tsan PRIVATE -O1 -fno-inline -fsanitize=thread -fno-omit-frame-pointer)
target_link_options(rtl_pushlock_tsan PRIVATE -fsanitize=thread)

function(rtl_fls_variant NAME)
    add_executable(${NAME} t_fls.c)
    target_include_directories(${NAME} PRIVATE fls)
    target_compile_features(${NAME} PRIVATE c_std_11)
    target_compile_options(${NAME} PRIVATE -Wall -Wextra -Werror -Wno-missing-field-initializers
                           $<$<C_COMPILER_ID:GNU>:-Wno-clobbered> -g)
    target_link_libraries(${NAME} PRIVATE pthread)
    add_test(NAME ${NAME} COMMAND ${NAME})
    set_tests_properties(${NAME} PROPERTIES TIMEOUT 60)
endfunction()

rtl_fls_variant(rtl_fls)
target_compile_options(rtl_fls PRIVATE -O2)

rtl_fls_variant(rtl_fls_asan)
target_compile_options(rtl_fls_asan PRIVATE -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(rtl_fls_asan PRIVATE -fsanitize=address,undefined)

rtl_fls_variant(rtl_fls_tsan)
target_compile_options(rtl_fls_tsan PRIVATE -O1 -fsanitize=thread -fno-omit-frame-pointer)
target_link_options(rtl_fls_tsan PRIVATE -fsanitize=thread)

set(nt ${REACTOS_HOST_SOURCE_ROOT}/ntos)
set(out ${CMAKE_CURRENT_BINARY_DIR})
host_extract(${out}/floors.h SOURCE ${nt}/include/internal/ke_x.h
    BLOCKS "#define KI_UNUSUAL_BOOST_SHIFT" "C_ASSERT(LOW_REALTIME_PRIORITY"
    FUNCTIONS KiResourceBoost KiPriorityDecrement KiSetResourceBoost
              KiGetUnflooredPriority KiUpdatePriorityFloor KiApplyPriorityFloor KiComputeNewPriority)
host_extract(${out}/quantum.h SOURCE ${nt}/ke/schedule.c FUNCTIONS KiAdjustQuantumThread)
host_extract(${out}/guarded.h SOURCE ${nt}/include/internal/ke_x.h
    FUNCTIONS KiPublishMutexOwner KiGuardedMutexUnsafeContext KiGuardedMutexOwner KiTakeGuardedMutex KiGiveGuardedMutex
              _KeAcquireGuardedMutexUnsafe _KeReleaseGuardedMutexUnsafe _KeAcquireGuardedMutex
              _KeReleaseGuardedMutex _KeTryToAcquireGuardedMutex)
host_extract(${out}/fast.h SOURCE ${nt}/ke/lockprim.c FROM "#define KI_FAST_MUTEX_SPIN_COUNT")
host_extract(${out}/inline.h SOURCE ${nt}/include/internal/ex.h
    FUNCTIONS ExpTakeFastMutex ExpReleaseFastMutexState _ExAcquireFastMutexUnsafe _ExReleaseFastMutexUnsafe
              _ExAcquireFastMutex _ExReleaseFastMutex _ExTryToAcquireFastMutex)
host_extract(${out}/resources.h SOURCE ${nt}/ex/exresource.c
    BLOCKS "#define EXP_RESOURCE_TAG" "/* PUBLIC FUNCTIONS"
    FUNCTIONS ExAcquireResourceExclusiveLite ExReleaseResourceForThreadLite ExConvertExclusiveToSharedLite
              ExSetResourceOwnerPointerEx ExDisableResourceBoostLite)
add_executable(lock_owner t_pushlock.c ${out}/guarded.h ${out}/quantum.h ${out}/floors.h ${out}/fast.h ${out}/inline.h ${out}/resources.h)
target_compile_definitions(lock_owner PRIVATE LOCK_OWNER_TEST)
target_include_directories(lock_owner PRIVATE ${out} ${HOSTWDK_DIR}/include)
target_compile_features(lock_owner PRIVATE c_std_11)
add_test(NAME ke.lock_owner COMMAND lock_owner)

add_executable(rtl_assert t_assert.c ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/rtl/assert.c)
target_include_directories(rtl_assert PRIVATE assert)
target_compile_features(rtl_assert PRIVATE c_std_11)
target_compile_options(rtl_assert PRIVATE -Wall -Wextra -Werror -g -O2)
add_test(NAME rtl_assert COMMAND rtl_assert)
set_tests_properties(rtl_assert PROPERTIES TIMEOUT 20)

add_executable(rtl_sidhash t_sidhash.c)
target_include_directories(rtl_sidhash PRIVATE sidhash ${REACTOS_HOST_SOURCE_ROOT})
target_compile_features(rtl_sidhash PRIVATE c_std_11)
target_compile_options(rtl_sidhash PRIVATE -Wall -Wextra -Werror -g -O1 -fno-builtin -fsanitize=address -fno-omit-frame-pointer)
target_link_options(rtl_sidhash PRIVATE -fsanitize=address)
add_test(NAME rtl_sidhash COMMAND rtl_sidhash)
set_tests_properties(rtl_sidhash PROPERTIES TIMEOUT 20)

host_c_test(NAME rtl.unicode_string_printfex SOURCE t_unicode_string_printfex.c TIMEOUT 20)
