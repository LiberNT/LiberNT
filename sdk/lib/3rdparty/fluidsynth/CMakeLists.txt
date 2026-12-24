
list(APPEND SOURCE
    glib.c
    src/midi/fluid_midi.c
    src/rvoice/fluid_adsr_env.c
    src/rvoice/fluid_chorus.c
    src/rvoice/fluid_iir_filter.c
    src/rvoice/fluid_lfo.c
    src/rvoice/fluid_rev.c
    src/rvoice/fluid_rvoice.c
    src/rvoice/fluid_rvoice_dsp.cpp
    src/rvoice/fluid_rvoice_event.c
    src/rvoice/fluid_rvoice_mixer.c
    src/sfloader/fluid_defsfont.c
    src/sfloader/fluid_samplecache.c
    src/sfloader/fluid_sffile.c
    src/sfloader/fluid_sfont.c
    src/synth/fluid_chan.c
    src/synth/fluid_gen.c
    src/synth/fluid_mod.c
    src/synth/fluid_synth.c
    src/synth/fluid_synth_monopoly.c
    src/synth/fluid_tuning.c
    src/synth/fluid_voice.c
    src/utils/fluid_conv.c
    src/utils/fluid_hash.c
    src/utils/fluid_list.c
    src/utils/fluid_ringbuffer.c
    src/utils/fluid_settings.c
    src/utils/fluid_sys.c)

# DirectMusic sets every voice parameter itself, SoundFont files rely on the defaults of the format
foreach(_library fluidsynth fluidsynth_standard)
    add_library(${_library} STATIC ${SOURCE})
    target_include_directories(${_library} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/src/bindings
        ${CMAKE_CURRENT_SOURCE_DIR}/src/midi
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rvoice
        ${CMAKE_CURRENT_SOURCE_DIR}/src/sfloader
        ${CMAKE_CURRENT_SOURCE_DIR}/src/synth
        ${CMAKE_CURRENT_SOURCE_DIR}/src/utils)
    target_compile_definitions(${_library} PRIVATE NDEBUG WITH_PROFILING _DLL __USE_CRTIMP read=_read write=_write)
    target_compile_options(${_library} PRIVATE -w "-D__WINE_CRT_PRINTF_ATTR(fmt,args)=")
    add_dependencies(${_library} psdk)
endforeach()
target_compile_definitions(fluidsynth_standard PRIVATE FLUID_STANDARD_SOUNDFONT)
