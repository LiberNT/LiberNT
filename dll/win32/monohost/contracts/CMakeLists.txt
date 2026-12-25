find_program(MONO_CONTRACTS_CSC
    NAMES mcs csc.exe
    HINTS "$ENV{SystemRoot}/Microsoft.NET/Framework64/v4.0.30319"
          "/mnt/c/Windows/Microsoft.NET/Framework64/v4.0.30319"
    NO_CMAKE_FIND_ROOT_PATH)
if(NOT MONO_CONTRACTS_CSC)
    message(FATAL_ERROR "A C# compiler is needed: install mono-mcs, or build where the .NET Framework's csc.exe is")
endif()
find_program(MONO_CONTRACTS_PYTHON NAMES python3 python REQUIRED NO_CMAKE_FIND_ROOT_PATH)

set(SOURCE_DIR ${REACTOS_SOURCE_DIR}/sdk/tools/winemono_payload/winrt)
set(SCRIPT ${REACTOS_SOURCE_DIR}/sdk/tools/monocontracts.py)
set(CONTRACTS
    System.Runtime.WindowsRuntime
    Windows.Foundation.FoundationContract
    Windows.Foundation.UniversalApiContract)

set(OUTPUTS)
foreach(CONTRACT ${CONTRACTS})
    list(APPEND OUTPUTS ${CMAKE_CURRENT_BINARY_DIR}/${CONTRACT}.dll)
endforeach()

add_custom_command(
    OUTPUT ${OUTPUTS}
    COMMAND ${MONO_CONTRACTS_PYTHON} ${SCRIPT} ${MONO_CONTRACTS_CSC} ${SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS ${SCRIPT}
            ${SOURCE_DIR}/FoundationContract.cs
            ${SOURCE_DIR}/UniversalApiContract.cs
            ${SOURCE_DIR}/WinRT.cs
            ${SOURCE_DIR}/WindowsRuntime.cs
    VERBATIM)
add_custom_target(monocontracts DEPENDS ${OUTPUTS})

foreach(OUTPUT_FILE ${OUTPUTS})
    add_cd_file(TARGET monocontracts FILE ${OUTPUT_FILE} DESTINATION reactos/Microsoft.NET/LiberNT FOR all)
endforeach()
