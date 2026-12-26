# PROJECT:     LiberNT SMB Share
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Build the optional SMB shell folder and command-line client
# COPYRIGHT:   Copyright 2026 phsbcode <phsb@nsgpremier.com>

cmake_minimum_required(VERSION 3.20)
project(libernt_smb_client LANGUAGES C CXX)

set(SMB2_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libsmb2" CACHE PATH
    "Source directory for libsmb2-7.0.0")
set(BUILD_SHARED_LIBS ON CACHE BOOL "" FORCE)
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
set(ENABLE_LIBKRB5 OFF CACHE BOOL "" FORCE)
set(ENABLE_GSSAPI OFF CACHE BOOL "" FORCE)
set(ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ENABLE_UTILS OFF CACHE BOOL "" FORCE)
add_subdirectory("${SMB2_SOURCE_DIR}" libsmb2 EXCLUDE_FROM_ALL)
target_compile_definitions(smb2 PRIVATE _WINDOWS)

add_library(smb-session STATIC smb-session.c)
target_compile_definitions(smb-session PUBLIC _WINDOWS)
target_link_libraries(smb-session PUBLIC smb2 ws2_32 bcrypt)

add_executable(smb-share smb-share.c)
target_compile_definitions(smb-share PRIVATE UNICODE _UNICODE _WINDOWS)
target_link_libraries(smb-share PRIVATE smb-session shell32 ole32 advapi32 uuid)

add_library(smb-explorer MODULE smb-explorer.cpp smb-explorer.def)
target_compile_features(smb-explorer PRIVATE cxx_std_17)
target_compile_definitions(smb-explorer PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601)
target_link_libraries(smb-explorer PRIVATE smb-session shell32 ole32 shlwapi credui advapi32 uuid)
set_target_properties(smb-explorer PROPERTIES PREFIX "" WINDOWS_EXPORT_ALL_SYMBOLS OFF)
if(MINGW)
  target_compile_definitions(smb2 PRIVATE asprintf=asprintf vasprintf=vasprintf)
  target_link_options(smb-share PRIVATE -municode)
  target_link_options(smb-explorer PRIVATE -static-libstdc++ -static-libgcc)
endif()
set_target_properties(smb-share smb2 smb-explorer PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
