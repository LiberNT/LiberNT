@ stdcall EngAllocMem(long long long) win32kbase.EngAllocMem
@ stdcall EngFreeMem(ptr) win32kbase.EngFreeMem
@ stdcall EngAllocUserMem(ptr long) win32kbase.EngAllocUserMem
@ stdcall EngFreeUserMem(ptr) win32kbase.EngFreeUserMem
@ stdcall EngCreateSemaphore() win32kbase.EngCreateSemaphore
@ stdcall EngDeleteSemaphore(ptr) win32kbase.EngDeleteSemaphore
@ stdcall EngAcquireSemaphore(ptr) win32kbase.EngAcquireSemaphore
@ stdcall EngAcquireSemaphoreNoWait(ptr) win32kbase.EngAcquireSemaphoreNoWait
@ stdcall EngAcquireSemaphoreShared(ptr) win32kbase.EngAcquireSemaphoreShared
@ stdcall EngAcquireSemaphoreSharedNoWait(ptr) win32kbase.EngAcquireSemaphoreSharedNoWait
@ stdcall EngReleaseSemaphore(ptr) win32kbase.EngReleaseSemaphore
@ stdcall EngIsSemaphoreOwned(ptr) win32kbase.EngIsSemaphoreOwned
@ stdcall EngIsSemaphoreOwnedByCurrentThread(ptr) win32kbase.EngIsSemaphoreOwnedByCurrentThread
@ stdcall EngIsSemaphoreSharedByCurrentThread(ptr) win32kbase.EngIsSemaphoreSharedByCurrentThread
@ stdcall EngDeviceIoControl(ptr long ptr long ptr long ptr) win32kbase.EngDeviceIoControl
@ stdcall EngGetCurrentProcessId() win32kbase.EngGetCurrentProcessId
@ stdcall EngGetCurrentThreadId() win32kbase.EngGetCurrentThreadId
@ stdcall EngQueryPerformanceCounter(ptr) win32kbase.EngQueryPerformanceCounter
@ stdcall EngQueryPerformanceFrequency(ptr) win32kbase.EngQueryPerformanceFrequency
@ stdcall EngGetLastError() win32kbase.EngGetLastError
@ stdcall EngSetLastError(long) win32kbase.EngSetLastError
@ stdcall EngCreateEvent(ptr) win32kbase.EngCreateEvent
@ stdcall EngDeleteEvent(ptr) win32kbase.EngDeleteEvent
@ stdcall EngMapEvent(ptr ptr ptr ptr ptr) win32kbase.EngMapEvent
@ stdcall EngUnmapEvent(ptr) win32kbase.EngUnmapEvent
@ stdcall EngWaitForSingleObject(ptr ptr) win32kbase.EngWaitForSingleObject
@ stdcall EngSetEvent(ptr) win32kbase.EngSetEvent
@ stdcall EngClearEvent(ptr) win32kbase.EngClearEvent
@ stdcall EngReadStateEvent(ptr) win32kbase.EngReadStateEvent
@ stdcall EngCreateFastMutex() win32kbase.EngCreateFastMutex
@ stdcall EngDeleteFastMutex(ptr) win32kbase.EngDeleteFastMutex
@ stdcall EngAcquireFastMutex(ptr) win32kbase.EngAcquireFastMutex
@ stdcall EngReleaseFastMutex(ptr) win32kbase.EngReleaseFastMutex
@ stdcall EngInitializeSafeSemaphore(ptr) win32kbase.EngInitializeSafeSemaphore
@ stdcall EngDeleteSafeSemaphore(ptr) win32kbase.EngDeleteSafeSemaphore
@ stdcall EngMulDiv(long long long) win32kbase.EngMulDiv
@ stdcall EngSort(ptr long long ptr) win32kbase.EngSort
@ stdcall EngDebugBreak() win32kbase.EngDebugBreak
@ stdcall EngDebugPrint(str str ptr) win32kbase.EngDebugPrint
@ stdcall EngBugCheckEx(long ptr ptr ptr ptr) win32kbase.EngBugCheckEx
@ stdcall EngQueryLocalTime(ptr) win32kbase.EngQueryLocalTime
@ stdcall EngGetCurrentCodePage(ptr ptr) win32kbase.EngGetCurrentCodePage
@ stdcall EngMultiByteToUnicodeN(ptr long ptr ptr long) win32kbase.EngMultiByteToUnicodeN
@ stdcall EngUnicodeToMultiByteN(ptr long ptr ptr long) win32kbase.EngUnicodeToMultiByteN
@ stdcall EngMultiByteToWideChar(long ptr long ptr long) win32kbase.EngMultiByteToWideChar
@ stdcall EngWideCharToMultiByte(long ptr long ptr long) win32kbase.EngWideCharToMultiByte
@ stdcall EngProbeForRead(ptr ptr long) win32kbase.EngProbeForRead
@ stdcall EngProbeForReadAndWrite(ptr ptr long) win32kbase.EngProbeForReadAndWrite
@ stdcall EngSecureMem(ptr long) win32kbase.EngSecureMem
@ stdcall EngUnsecureMem(ptr) win32kbase.EngUnsecureMem
@ stdcall EngSaveFloatingPointState(ptr long) win32kbase.EngSaveFloatingPointState
@ stdcall EngRestoreFloatingPointState(ptr) win32kbase.EngRestoreFloatingPointState
@ stdcall EngQuerySystemAttribute(long ptr) win32kbase.EngQuerySystemAttribute
@ stdcall EngCreateBitmap(int64 long long long ptr) win32kbase.EngCreateBitmap
@ stdcall EngCreateDeviceSurface(ptr int64 long) win32kbase.EngCreateDeviceSurface
@ stdcall EngCreateDeviceBitmap(ptr int64 long) win32kbase.EngCreateDeviceBitmap
@ stdcall EngCreateRedirectionDeviceBitmap(ptr int64 long) win32kbase.EngCreateRedirectionDeviceBitmap
@ stdcall EngDeleteSurface(ptr) win32kbase.EngDeleteSurface
@ stdcall EngLockSurface(ptr) win32kbase.EngLockSurface
@ stdcall EngUnlockSurface(ptr) win32kbase.EngUnlockSurface
@ stdcall EngAssociateSurface(ptr ptr long) win32kbase.EngAssociateSurface
@ stdcall EngModifySurface(ptr ptr long long ptr ptr long ptr) win32kbase.EngModifySurface
@ stdcall EngCreatePalette(long long ptr long long long) win32kbase.EngCreatePalette
@ stdcall EngDeletePalette(ptr) win32kbase.EngDeletePalette
@ stdcall PALOBJ_cGetColors(ptr long long ptr) win32kbase.PALOBJ_cGetColors
@ stdcall XLATEOBJ_iXlate(ptr long) win32kbase.XLATEOBJ_iXlate
@ stdcall XLATEOBJ_piVector(ptr) win32kbase.XLATEOBJ_piVector
@ stdcall XLATEOBJ_cGetPalette(ptr long long ptr) win32kbase.XLATEOBJ_cGetPalette
@ stdcall XLATEOBJ_hGetColorTransform(ptr) win32kbase.XLATEOBJ_hGetColorTransform
@ stdcall EngCreateClip() win32kbase.EngCreateClip
@ stdcall EngDeleteClip(ptr) win32kbase.EngDeleteClip
@ stdcall CLIPOBJ_cEnumStart(ptr long long long long) win32kbase.CLIPOBJ_cEnumStart
@ stdcall CLIPOBJ_bEnum(ptr long ptr) win32kbase.CLIPOBJ_bEnum
@ stdcall CLIPOBJ_ppoGetPath(ptr) win32kbase.CLIPOBJ_ppoGetPath
@ stdcall EngBitBlt(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr long) win32kbase.EngBitBlt
@ stdcall EngCopyBits(ptr ptr ptr ptr ptr ptr) win32kbase.EngCopyBits
@ stdcall EngEraseSurface(ptr ptr long) win32kbase.EngEraseSurface
@ stdcall BRUSHOBJ_pvAllocRbrush(ptr long) win32kbase.BRUSHOBJ_pvAllocRbrush
@ stdcall BRUSHOBJ_pvGetRbrush(ptr) win32kbase.BRUSHOBJ_pvGetRbrush
@ stdcall BRUSHOBJ_ulGetBrushColor(ptr) win32kbase.BRUSHOBJ_ulGetBrushColor
@ stdcall BRUSHOBJ_hGetColorTransform(ptr) win32kbase.BRUSHOBJ_hGetColorTransform
@ stdcall PATHOBJ_vEnumStart(ptr) win32kbase.PATHOBJ_vEnumStart
@ stdcall PATHOBJ_bEnum(ptr ptr) win32kbase.PATHOBJ_bEnum
@ stdcall PATHOBJ_vGetBounds(ptr ptr) win32kbase.PATHOBJ_vGetBounds
@ stdcall PATHOBJ_vEnumStartClipLines(ptr ptr ptr ptr) win32kbase.PATHOBJ_vEnumStartClipLines
@ stdcall PATHOBJ_bEnumClipLines(ptr long ptr) win32kbase.PATHOBJ_bEnumClipLines
@ stdcall EngCreatePath() win32kbase.EngCreatePath
@ stdcall EngDeletePath(ptr) win32kbase.EngDeletePath
@ stdcall PATHOBJ_bMoveTo(ptr int64) win32kbase.PATHOBJ_bMoveTo
@ stdcall PATHOBJ_bPolyLineTo(ptr ptr long) win32kbase.PATHOBJ_bPolyLineTo
@ stdcall PATHOBJ_bPolyBezierTo(ptr ptr long) win32kbase.PATHOBJ_bPolyBezierTo
@ stdcall PATHOBJ_bCloseFigure(ptr) win32kbase.PATHOBJ_bCloseFigure
@ stdcall W32kWddmHandOverEngineInterface() win32kbase.W32kWddmHandOverEngineInterface
@ stdcall W32kWddmHandOverDisplayProcess() win32kbase.W32kWddmHandOverDisplayProcess
@ stdcall EngLineTo(ptr ptr ptr long long long long ptr long) win32kfull.EngLineTo
@ stdcall EngPaint(ptr ptr ptr ptr long) win32kfull.EngPaint
@ stdcall EngFillPath(ptr ptr ptr ptr ptr long long) win32kfull.EngFillPath
@ stdcall EngStrokePath(ptr ptr ptr ptr ptr ptr ptr long) win32kfull.EngStrokePath
@ stdcall EngStrokeAndFillPath(ptr ptr ptr ptr ptr ptr ptr ptr long long) win32kfull.EngStrokeAndFillPath
@ stdcall EngStretchBltROP(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr long ptr long) win32kfull.EngStretchBltROP
@ stdcall EngStretchBlt(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr long) win32kfull.EngStretchBlt
@ stdcall EngTransparentBlt(ptr ptr ptr ptr ptr ptr long long) win32kfull.EngTransparentBlt
@ stdcall EngAlphaBlend(ptr ptr ptr ptr ptr ptr ptr) win32kfull.EngAlphaBlend
@ stdcall EngGradientFill(ptr ptr ptr ptr long ptr long ptr ptr long) win32kfull.EngGradientFill
@ stdcall EngPlgBlt(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr long) win32kfull.EngPlgBlt
@ stdcall STROBJ_vEnumStart(ptr) win32kfull.STROBJ_vEnumStart
@ stdcall STROBJ_bEnum(ptr ptr ptr) win32kfull.STROBJ_bEnum
@ stdcall STROBJ_bEnumPositionsOnly(ptr ptr ptr) win32kfull.STROBJ_bEnumPositionsOnly
@ stdcall STROBJ_dwGetCodePage(ptr) win32kfull.STROBJ_dwGetCodePage
@ stdcall EngTextOut(ptr ptr ptr ptr ptr ptr ptr ptr ptr long) win32kfull.EngTextOut
@ stdcall EngSetPointerShape(ptr ptr ptr ptr long long long long ptr long) win32kfull.EngSetPointerShape
@ stdcall EngMovePointer(ptr long long ptr) win32kfull.EngMovePointer
@ stdcall W32GetSessionState()
@ stdcall W32GetUserSessionState()
@ stdcall NtUserInitialize(ptr ptr) win32kbase.NtUserInitialize
@ cdecl -arch=!i386 __C_specific_handler(ptr long ptr ptr) ntoskrnl.__C_specific_handler
@ cdecl -arch=x86_64,arm64 __chkstk() ntoskrnl.__chkstk
@ cdecl _itoa() ntoskrnl._itoa
@ cdecl _itow() ntoskrnl._itow
@ cdecl -arch=win64 _local_unwind() ntoskrnl._local_unwind
@ cdecl -arch=arm,win64 _setjmp(ptr ptr) ntoskrnl._setjmp
@ cdecl -arch=arm,win64 _setjmpex(ptr ptr) ntoskrnl._setjmpex
@ cdecl -arch=arm,win64 longjmp(ptr long) ntoskrnl.longjmp
@ cdecl memcmp() ntoskrnl.memcmp
@ cdecl memcpy() ntoskrnl.memcpy
@ cdecl memmove() ntoskrnl.memmove
@ cdecl memset() ntoskrnl.memset
@ stdcall RtlAnsiCharToUnicodeChar(ptr) ntoskrnl.RtlAnsiCharToUnicodeChar
@ stdcall RtlCaptureContext(ptr) ntoskrnl.RtlCaptureContext
@ stdcall -arch=win64 RtlCopyMemory(ptr ptr int64) ntoskrnl.RtlCopyMemory
@ stdcall -arch=win64 RtlCopyMemoryNonTemporal(ptr ptr int64) ntoskrnl.RtlCopyMemoryNonTemporal
@ stdcall RtlFillMemory(ptr long long) ntoskrnl.RtlFillMemory
@ cdecl -arch=win64,ppc RtlLookupFunctionEntry(double ptr ptr) ntoskrnl.RtlLookupFunctionEntry
@ stdcall RtlMoveMemory(ptr ptr long) ntoskrnl.RtlMoveMemory
@ stdcall RtlMultiByteToUnicodeN(ptr long ptr str long) ntoskrnl.RtlMultiByteToUnicodeN
@ cdecl -arch=win64 RtlPcToFileHeader(ptr ptr) ntoskrnl.RtlPcToFileHeader
@ stdcall RtlRaiseException(ptr) ntoskrnl.RtlRaiseException
@ cdecl -arch=win64 RtlRestoreContext(ptr ptr) ntoskrnl.RtlRestoreContext
@ stdcall RtlUnicodeToMultiByteN(ptr long ptr wstr long) ntoskrnl.RtlUnicodeToMultiByteN
@ stdcall RtlUnicodeToMultiByteSize(ptr wstr long) ntoskrnl.RtlUnicodeToMultiByteSize
@ stdcall RtlUnwind(ptr ptr ptr ptr) ntoskrnl.RtlUnwind
@ stdcall -arch=arm,win64 RtlUnwindEx(ptr ptr ptr ptr ptr ptr) ntoskrnl.RtlUnwindEx
@ stdcall RtlUpcaseUnicodeChar(long) ntoskrnl.RtlUpcaseUnicodeChar
@ stdcall RtlUpcaseUnicodeToMultiByteN(ptr long ptr wstr long) ntoskrnl.RtlUpcaseUnicodeToMultiByteN
@ stdcall -arch=!i386 RtlVirtualUnwind(long int64 int64 ptr ptr ptr ptr ptr) ntoskrnl.RtlVirtualUnwind
@ stdcall RtlZeroMemory(ptr long) ntoskrnl.RtlZeroMemory
