# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Test the full dictionary when selected for the build
# COPYRIGHT:   Copyright 2026 LiberNT

if(LIBERPY_FULL_DICTIONARY)
    add_executable(liberpy_full_dictionary t_full_dictionary.c)
    target_compile_features(liberpy_full_dictionary PRIVATE c_std_11)
    add_test(NAME liberpy.full_dictionary COMMAND liberpy_full_dictionary "${LIBERPY_FULL_DICTIONARY}")
    if(TARGET liberpy_dictionary)
        add_test(NAME liberpy.full_lookup COMMAND liberpy_dictionary "${LIBERPY_FULL_DICTIONARY}")
    endif()
endif()
