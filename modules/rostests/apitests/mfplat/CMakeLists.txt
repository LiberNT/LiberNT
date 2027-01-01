
add_executable(mfplat_apitest AacEncoder.c ByteStreamClose.c D3D12Surface.c DeviceHandles.c DxgiSurfaceLength.c EngineEvents.c FileByteStream.c H264Encoder.c MediaBufferWrapper.c PluginControl.c ResolverFailure.c SinkWriter.c StreamOwnership.c testlist.c)
set_module_type(mfplat_apitest win32cui)
target_link_libraries(mfplat_apitest uuid dx10guid mfuuid wmcodecdspuuid ${PSEH_LIB})
add_importlibs(mfplat_apitest mfplat mfreadwrite d3d11 dxgi rtworkq ole32 oleaut32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET mfplat_apitest)
