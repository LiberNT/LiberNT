#define STANDALONE
#include <apitest.h>

extern void func_AacEncoder(void);
extern void func_ByteStreamClose(void);
extern void func_D3D12Surface(void);
extern void func_DeviceHandles(void);
extern void func_DxgiSurfaceLength(void);
extern void func_EngineEvents(void);
extern void func_FileByteStream(void);
extern void func_H264Encoder(void);
extern void func_MediaBufferWrapper(void);
extern void func_PluginControl(void);
extern void func_ResolverFailure(void);
extern void func_SinkWriter(void);
extern void func_StreamOwnership(void);

const struct test winetest_testlist[] =
{
    { "AacEncoder", func_AacEncoder },
    { "ByteStreamClose", func_ByteStreamClose },
    { "D3D12Surface", func_D3D12Surface },
    { "DeviceHandles", func_DeviceHandles },
    { "DxgiSurfaceLength", func_DxgiSurfaceLength },
    { "EngineEvents", func_EngineEvents },
    { "FileByteStream", func_FileByteStream },
    { "H264Encoder", func_H264Encoder },
    { "MediaBufferWrapper", func_MediaBufferWrapper },
    { "PluginControl", func_PluginControl },
    { "ResolverFailure", func_ResolverFailure },
    { "SinkWriter", func_SinkWriter },
    { "StreamOwnership", func_StreamOwnership },
    { 0, 0 }
};
