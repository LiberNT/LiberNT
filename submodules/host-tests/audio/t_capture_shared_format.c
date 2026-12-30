/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The capture engine keeps the frame size it was opened with, whatever the shared section says later
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/reactos_capture_engine.c"
#include <hostcheck.h>

#define FRAME_SIZE 8
#define FRAMES 480

static struct shared_capture_region Region;
static WAVEFORMATEXTENSIBLE Created;

const WCHAR *reactos_audio_namespace(void) { return L""; }
BOOL WINAPI InitOnceExecuteOnce(INIT_ONCE *Once, PINIT_ONCE_FN Function, void *Parameter, void **Context)
{
    return Once->Ptr ? TRUE : (Once->Ptr = Once, Function(Once, Parameter, Context));
}
BOOL WINAPI ConvertStringSecurityDescriptorToSecurityDescriptorW(LPCWSTR Text, DWORD Revision, PSECURITY_DESCRIPTOR *Descriptor, PULONG Size)
{
    *Descriptor = &Region;
    return TRUE;
}
void WINAPI InitializeCriticalSection(CRITICAL_SECTION *Section) {}
void WINAPI DeleteCriticalSection(CRITICAL_SECTION *Section) {}
void WINAPI EnterCriticalSection(CRITICAL_SECTION *Section) {}
void WINAPI LeaveCriticalSection(CRITICAL_SECTION *Section) {}
HANDLE WINAPI GetCurrentProcess(void) { return (HANDLE)-1; }
DWORD WINAPI GetCurrentProcessId(void) { return 42; }
BOOL WINAPI GetProcessTimes(HANDLE Process, FILETIME *Creation, FILETIME *Exit, FILETIME *Kernel, FILETIME *User)
{
    Creation->dwLowDateTime = Creation->dwHighDateTime = 1;
    return TRUE;
}
LONG WINAPI CompareFileTime(const FILETIME *Left, const FILETIME *Right) { return memcmp(Left, Right, sizeof(*Left)); }
HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Security, BOOL Manual, BOOL State, LPCWSTR Name) { return (HANDLE)1; }
HANDLE WINAPI OpenEventW(DWORD Access, BOOL Inherit, LPCWSTR Name) { return (HANDLE)1; }
HANDLE WINAPI CreateMutexW(LPSECURITY_ATTRIBUTES Security, BOOL Owner, LPCWSTR Name) { return (HANDLE)2; }
HANDLE WINAPI CreateFileMappingW(HANDLE File, LPSECURITY_ATTRIBUTES Security, DWORD Protect, DWORD High, DWORD Low, LPCWSTR Name) { return (HANDLE)3; }
LPVOID WINAPI MapViewOfFile(HANDLE Mapping, DWORD Access, DWORD High, DWORD Low, SIZE_T Size) { return &Region; }
BOOL WINAPI UnmapViewOfFile(LPCVOID Address) { return TRUE; }
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds) { return WAIT_OBJECT_0; }
BOOL WINAPI ReleaseMutex(HANDLE Mutex) { return TRUE; }
BOOL WINAPI SetEvent(HANDLE Event) { return TRUE; }
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
ULONGLONG WINAPI GetTickCount64(void) { return 0; }

static HRESULT Create(DWORD Index, const WAVEFORMATEXTENSIBLE *Format, struct reactos_shared_capture_sink *Sink, void **Transport)
{
    Created = *Format;
    *Transport = &Created;
    return S_OK;
}
static HRESULT Start(void *Transport) { return S_OK; }
static void Destroy(void *Transport) {}

int main(void)
{
    struct reactos_capture_transport_ops Ops = { .create = Create, .start = Start, .destroy = Destroy };
    WAVEFORMATEXTENSIBLE Format = { .Format = { WAVE_FORMAT_EXTENSIBLE, 2, 48000, 48000 * FRAME_SIZE, FRAME_SIZE, 32, 22 } };
    struct reactos_shared_capture_read_result Result;
    struct reactos_shared_capture_client *Client = NULL;
    struct reactos_shared_capture_sink *Sink = NULL;
    BYTE *Source = malloc(FRAMES * FRAME_SIZE), *Target = malloc(FRAMES * FRAME_SIZE);
    UINT32 Index;

    for (Index = 0; Index < FRAMES * FRAME_SIZE; Index++)
        Source[Index] = (BYTE)(Index * 7);
    HOST_CHECK(reactos_shared_capture_create(0, FALSE, &Format, &Ops, &Client) == S_OK);
    HOST_CHECK(reactos_shared_capture_start(Client) == S_OK);
    reactos_shared_capture_write(Client->endpoint, Source, FRAMES);
    HOST_CHECK(Region.write_position == FRAMES);
    HOST_CHECK(reactos_shared_capture_read(Client, Target, FRAMES, &Result) == FRAMES);
    HOST_CHECK(!memcmp(Source, Target, FRAMES * FRAME_SIZE));

    Region.format.Format.nBlockAlign = CAPTURE_MAX_FRAME_SIZE;
    Region.format.Format.nChannels = 1;
    memset(Target, 0, FRAMES * FRAME_SIZE);
    reactos_shared_capture_write(Client->endpoint, Source, FRAMES);
    HOST_CHECK(reactos_shared_capture_read(Client, Target, FRAMES, &Result) == FRAMES);
    HOST_CHECK(!memcmp(Source, Target, FRAMES * FRAME_SIZE));

    Region.write_position = ~(UINT64)0 - 100;
    HOST_CHECK(reactos_shared_capture_read(Client, Target, FRAMES, &Result) == FRAMES && Result.lost_frames);
    reactos_shared_capture_write(Client->endpoint, Source, FRAMES);
    HOST_CHECK(Region.write_position == (UINT64)FRAMES - 101);
    Region.write_position = 2 * FRAMES;

    reactos_shared_capture_stop(Client);
    HOST_CHECK(reactos_shared_capture_start(Client) == S_OK);
    HOST_CHECK(Created.Format.nBlockAlign == FRAME_SIZE && Created.Format.nChannels == 2);
    HOST_CHECK(reactos_shared_capture_open_loopback_sink(0, &Format, &Sink) == AUDCLNT_E_ENDPOINT_CREATE_FAILED);
    Region.format = Format;
    HOST_CHECK(reactos_shared_capture_open_loopback_sink(0, &Format, &Sink) == S_OK);
    Region.format.Format.nBlockAlign = CAPTURE_MAX_FRAME_SIZE;
    reactos_shared_capture_write(Sink, Source, FRAMES);
    HOST_CHECK(Region.write_position == 3 * FRAMES);
    reactos_shared_capture_close_sink(Sink);
    reactos_shared_capture_release(Client);
    free(Source);
    free(Target);
    return HOST_CHECK_DONE();
}
