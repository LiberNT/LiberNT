1017 stdcall -noname Ordinal1017(ptr ptr ptr) DCompositionCreateDevice2
1019 stub -noname Ordinal1019
1028 stub -noname Ordinal1028
1031 stub -noname Ordinal1031
1033 stub -noname Ordinal1033
1038 stdcall -noname DCompositionCreateTargetForHandle(ptr ptr)
1039 stub -noname Ordinal1039
1040 stdcall -noname DCompositionCreateSharedVisualHandle(ptr)
1041 stub -noname Ordinal1041
1042 stub -noname Ordinal1042

@ stub CompileEffectDescription
@ stub CreateEffectDescription
@ stub DCompositionAttachMouseDragToHwnd
@ stub DCompositionAttachMouseWheelToHwnd
@ stdcall DCompositionBoostCompositorClock(long)
@ stdcall DCompositionCreateDevice2(ptr ptr ptr)
@ stdcall DCompositionCreateDevice3(ptr ptr ptr)
@ stdcall DCompositionCreateDevice(ptr ptr ptr)
@ stdcall DCompositionCreateSurfaceHandle(long ptr ptr)
@ stdcall DCompositionGetFrameId(long ptr)
@ stdcall DCompositionGetStatistics(int64 ptr long ptr ptr)
@ stdcall DCompositionGetTargetStatistics(int64 ptr ptr)
@ stdcall DCompositionWaitForCompositorClock(long ptr long)
@ stub DeserializeEffectDescription
@ stdcall -private DllCanUnloadNow()
@ stdcall -private DllGetActivationFactory(ptr ptr)
@ stub -private DllGetClassObject
@ stdcall DwmEnableMMCSS(long)
@ stdcall DwmFlush()
@ stdcall DwmpEnableDDASupport()
@ stub SerializeEffectDescription
