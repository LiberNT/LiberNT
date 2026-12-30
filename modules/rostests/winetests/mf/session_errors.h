/*
 * PROJECT:     LiberNT Media Foundation tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Media session errors during synchronous sample delivery
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

static IMFTransformVtbl input_failure_vtbl, output_failure_vtbl, retry_failure_vtbl;
static LONG output_failures;
static IMFStreamSinkVtbl marker_vtbl, sink_failure_vtbl;

static HRESULT WINAPI pass_event(IMFTransform *iface, DWORD id, IMFMediaEvent *event)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI forward_marker(IMFStreamSink *iface, MFSTREAMSINK_MARKER_TYPE type,
        const PROPVARIANT *value, const PROPVARIANT *context)
{
    struct test_stream_sink *sink = impl_from_IMFStreamSink(iface);
    HRESULT hr;

    ok(type == MFSTREAMSINK_MARKER_EVENT, "Unexpected marker %u.\n", type);
    if (type == MFSTREAMSINK_MARKER_EVENT && value && value->vt == VT_UNKNOWN)
    {
        hr = IMFMediaEventQueue_QueueEvent(sink->event_queue, (IMFMediaEvent *)value->punkVal);
        ok(hr == S_OK, "QueueEvent returned %#lx.\n", hr);
    }
    return IMFStreamSink_QueueEvent(iface, MEStreamSinkMarker, &GUID_NULL, S_OK, context);
}

static BOOL first_sample(IMFSample *sample)
{
    LONGLONG time = -1;
    HRESULT hr = IMFSample_GetSampleTime(sample, &time);

    ok(hr == S_OK, "GetSampleTime returned %#lx.\n", hr);
    return time == 0;
}

static HRESULT WINAPI fail_input(IMFTransform *iface, DWORD id, IMFSample *sample, DWORD flags)
{
    if (first_sample(sample))
        return MF_E_INVALID_STREAM_DATA;
    return test_transform_ProcessInput(iface, id, sample, flags);
}

static HRESULT WINAPI fail_output(IMFTransform *iface, DWORD flags, DWORD count, MFT_OUTPUT_DATA_BUFFER *data, DWORD *status)
{
    struct test_transform *transform = test_transform_from_IMFTransform(iface);

    if (transform->output && first_sample(transform->output))
    {
        IMFSample_Release(transform->output);
        transform->output = NULL;
        return E_FAIL;
    }
    return test_transform_ProcessOutput(iface, flags, count, data, status);
}

static HRESULT WINAPI fail_output_twice(IMFTransform *iface, DWORD flags, DWORD count, MFT_OUTPUT_DATA_BUFFER *data, DWORD *status)
{
    HRESULT hr;

    if (InterlockedCompareExchange(&output_failures, 2, 1) == 1)
        return E_UNEXPECTED;
    hr = fail_output(iface, flags, count, data, status);
    if (hr == E_FAIL)
        InterlockedIncrement(&output_failures);
    return hr;
}

static HRESULT WINAPI fail_sink(IMFStreamSink *iface, IMFSample *sample)
{
    if (first_sample(sample))
        return MF_E_INVALID_TIMESTAMP;
    return test_stream_sink_ProcessSample(iface, sample);
}

static BOOL check_session_events(IMFMediaSession *session, MediaEventType until, HRESULT failure)
{
    unsigned int errors = 0;
    MediaEventType type = MEUnknown;
    IMFMediaEvent *event;
    HRESULT hr, status = E_UNEXPECTED;

    do
    {
        hr = IMFMediaSession_GetEvent(session, 0, &event);
        ok(hr == S_OK, "GetEvent returned %#lx.\n", hr);
        if (FAILED(hr))
            return FALSE;

        hr = IMFMediaEvent_GetType(event, &type);
        ok(hr == S_OK, "GetType returned %#lx.\n", hr);
        hr = IMFMediaEvent_GetStatus(event, &status);
        ok(hr == S_OK, "GetStatus returned %#lx.\n", hr);
        if (type == MEExtendedType)
        {
            GUID extended;
            hr = IMFMediaEvent_GetExtendedType(event, &extended);
            ok(hr == S_OK && IsEqualGUID(&extended, &InvalidServiceGUID), "Wrong marker, hr %#lx.\n", hr);
        }
        if (type == MEError)
        {
            PROPVARIANT value = {0};
            GUID extended;

            ++errors;
            ok(status == failure, "MEError status %#lx, expected %#lx.\n", status, failure);
            hr = IMFMediaEvent_GetExtendedType(event, &extended);
            ok(hr == S_OK && IsEqualGUID(&extended, &GUID_NULL), "Unexpected extended type, hr %#lx.\n", hr);
            hr = IMFMediaEvent_GetValue(event, &value);
            ok(hr == S_OK && value.vt == VT_EMPTY, "Value type %u, hr %#lx.\n", value.vt, hr);
            PropVariantClear(&value);
        }
        else
            ok(status == S_OK, "Event %lu has status %#lx.\n", type, status);
        IMFMediaEvent_Release(event);
        if (FAILED(status) && (type != MEError || !failure))
            return FALSE;
    } while (type != until);

    ok(errors == !!failure, "Got %u MEError events, expected %u for %#lx.\n", errors, !!failure, failure);
    return TRUE;
}

static BOOL check_stream_events(IMFMediaSession *session, IMFMediaEventQueue *queue, HRESULT failure)
{
    HRESULT hr;

    /* The event behind the sample on the same queue bounds the error check. */
    hr = IMFMediaEventQueue_QueueEventParamVar(queue, MEExtendedType, &InvalidServiceGUID, S_OK, NULL);
    ok(hr == S_OK, "QueueEvent returned %#lx.\n", hr);
    return SUCCEEDED(hr) && check_session_events(session, MEExtendedType, failure);
}

static void check_sample_failure(IMFMediaSession *session, struct test_media_stream *stream,
        struct test_stream_sink *sink, HRESULT failure, BOOL fail_retry)
{
    MFCLOCK_STATE state = MFCLOCK_STATE_INVALID;
    IMFClock *clock;
    IMFSample *sample;
    DWORD count = 0, i, expected;
    HRESULT hr;

    for (i = 0; i < 2; ++i)
    {
        hr = IMFStreamSink_QueueEvent(&sink->IMFStreamSink_iface, MEStreamSinkRequestSample, &GUID_NULL, S_OK, NULL);
        ok(hr == S_OK, "QueueEvent returned %#lx.\n", hr);
        if (FAILED(hr) || !check_stream_events(session, sink->event_queue, S_OK))
            return;

        hr = IMFCollection_GetElementCount(stream->delayed_samples, &count);
        expected = !i || failure != MF_E_INVALID_STREAM_DATA;
        ok(hr == S_OK && count == expected, "Request %lu, pending samples %lu, expected %lu, hr %#lx.\n", i, count, expected, hr);
        if (FAILED(hr) || count != expected || !count)
            return;
        hr = IMFCollection_RemoveElement(stream->delayed_samples, 0, (IUnknown **)&sample);
        ok(hr == S_OK, "RemoveElement returned %#lx.\n", hr);
        if (FAILED(hr))
            return;
        hr = IMFMediaEventQueue_QueueEventParamUnk(stream->event_queue, MEMediaSample, &GUID_NULL, S_OK, (IUnknown *)sample);
        IMFSample_Release(sample);
        ok(hr == S_OK, "QueueEvent returned %#lx.\n", hr);
        if (FAILED(hr) || !check_stream_events(session, stream->event_queue, i ? S_OK : failure))
            return;

        hr = IMFCollection_GetElementCount(stream->delayed_samples, &count);
        if (fail_retry)
        {
            LONG failures = InterlockedCompareExchange(&output_failures, 0, 0);
            ok(failures == 2, "Got %ld failed output calls.\n", failures);
        }
        expected = failure == E_FAIL && !fail_retry;
        ok(hr == S_OK && count == expected, "Sample %lu, pending %lu, expected %lu, hr %#lx.\n", i, count, expected, hr);
        hr = IMFCollection_GetElementCount(sink->samples, &count);
        ok(hr == S_OK && count == i, "Sample %lu, delivered %lu, hr %#lx.\n", i, count, hr);
        hr = IMFMediaSession_GetClock(session, &clock);
        ok(hr == S_OK, "GetClock returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IMFClock_GetState(clock, 0, &state);
            ok(hr == S_OK && state == MFCLOCK_STATE_RUNNING, "Clock state %u, hr %#lx.\n", state, hr);
            IMFClock_Release(clock);
        }
    }
}

static HRESULT set_failure_topology(IMFMediaSession *session, IMFMediaSource *source,
        struct test_stream_sink *sink, IMFMediaType *type, IMFTransform *mft)
{
    IMFTopologyNode *output, *input, *transform;
    IMFTopology *topology;
    HRESULT hr;

    topology = create_test_topology_unk(source, (IUnknown *)sink, NULL, NULL);
    hr = IMFTopology_GetNode(topology, 0, &output);
    ok(hr == S_OK, "GetNode returned %#lx.\n", hr);
    hr = IMFTopologyNode_SetInputPrefType(output, 0, type);
    ok(hr == S_OK, "SetInputPrefType returned %#lx.\n", hr);
    if (mft)
    {
        hr = IMFTopology_GetNode(topology, 1, &input);
        ok(hr == S_OK, "GetNode returned %#lx.\n", hr);
        hr = MFCreateTopologyNode(MF_TOPOLOGY_TRANSFORM_NODE, &transform);
        ok(hr == S_OK, "MFCreateTopologyNode returned %#lx.\n", hr);
        hr = IMFTopologyNode_SetObject(transform, (IUnknown *)mft);
        ok(hr == S_OK, "SetObject returned %#lx.\n", hr);
        hr = IMFTopology_AddNode(topology, transform);
        ok(hr == S_OK, "AddNode returned %#lx.\n", hr);
        hr = IMFTopologyNode_ConnectOutput(input, 0, transform, 0);
        ok(hr == S_OK, "ConnectOutput returned %#lx.\n", hr);
        hr = IMFTopologyNode_ConnectOutput(transform, 0, output, 0);
        ok(hr == S_OK, "ConnectOutput returned %#lx.\n", hr);
        IMFTopologyNode_Release(transform);
        IMFTopologyNode_Release(input);
    }
    IMFTopologyNode_Release(output);
    hr = IMFMediaSession_SetTopology(session, 0, topology);
    ok(hr == S_OK, "SetTopology returned %#lx.\n", hr);
    IMFTopology_Release(topology);
    return hr;
}

static void test_sample_failure(HRESULT failure, IMFTransformVtbl *vtbl)
{
    static const MFT_OUTPUT_STREAM_INFO info = {MFT_OUTPUT_STREAM_PROVIDES_SAMPLES};
    struct test_handler *handler;
    struct test_media_sink *sink;
    struct test_media_stream *stream;
    IMFMediaTypeHandler *types;
    IMFMediaSession *session;
    IMFMediaSource *source;
    IMFMediaType *type;
    IMFTransform *mft = NULL;
    IMFAttributes *config;
    PROPVARIANT start = {0};
    HRESULT hr;

    hr = MFCreateAttributes(&config, 1);
    ok(hr == S_OK, "MFCreateAttributes returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IMFAttributes_SetGUID(config, &MF_SESSION_QUALITY_MANAGER, &GUID_NULL);
    ok(hr == S_OK, "SetGUID returned %#lx.\n", hr);
    hr = MFCreateMediaSession(config, &session);
    IMFAttributes_Release(config);
    ok(hr == S_OK, "MFCreateMediaSession returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    source = create_test_source(TRUE);
    stream = impl_test_source_from_IMFMediaSource(source)->streams[0];
    stream->delay_sample = TRUE;
    hr = IMFStreamDescriptor_GetMediaTypeHandler(stream->sd, &types);
    ok(hr == S_OK, "GetMediaTypeHandler returned %#lx.\n", hr);
    hr = IMFMediaTypeHandler_GetMediaTypeByIndex(types, 0, &type);
    ok(hr == S_OK, "GetMediaTypeByIndex returned %#lx.\n", hr);
    hr = IMFMediaTypeHandler_SetCurrentMediaType(types, type);
    ok(hr == S_OK, "Source SetCurrentMediaType returned %#lx.\n", hr);
    IMFMediaTypeHandler_Release(types);
    handler = create_test_handler();
    hr = IMFMediaTypeHandler_SetCurrentMediaType(&handler->IMFMediaTypeHandler_iface, type);
    ok(hr == S_OK, "SetCurrentMediaType returned %#lx.\n", hr);
    sink = create_test_media_sink(&handler->IMFMediaTypeHandler_iface);
    IMFMediaTypeHandler_Release(&handler->IMFMediaTypeHandler_iface);
    if (vtbl)
    {
        hr = test_transform_create(1, &type, 1, &type, FALSE, FALSE, &mft);
        ok(hr == S_OK, "test_transform_create returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            test_transform_set_output_stream_info(mft, &info);
            mft->lpVtbl = vtbl;
        }
    }
    sink->stream->IMFStreamSink_iface.lpVtbl = vtbl ? &marker_vtbl : &sink_failure_vtbl;

    SET_EXPECT(test_transform_ProcessMessage_BEGIN_STREAMING);
    SET_EXPECT(test_transform_ProcessMessage_START_OF_STREAM);
    SET_EXPECT(test_transform_ProcessMessage_FLUSH);
    SET_EXPECT(test_transform_ProcessOutput);
    SET_EXPECT(test_transform_ProcessInput);
    SET_EXPECT(test_stream_sink_ProcessSample);
    SET_EXPECT(test_media_sink_SetPresentationClock);
    SET_EXPECT(test_media_sink_GetPresentationClock);
    SET_EXPECT(test_media_sink_GetStreamSinkCount);
    if (SUCCEEDED(hr))
        hr = set_failure_topology(session, source, sink->stream, type, mft);
    if (SUCCEEDED(hr) && check_session_events(session, MESessionTopologyStatus, S_OK))
    {
        hr = IMFMediaSession_Start(session, NULL, &start);
        ok(hr == S_OK, "Start returned %#lx.\n", hr);
        if (SUCCEEDED(hr) && check_session_events(session, MESessionStarted, S_OK))
            check_sample_failure(session, stream, sink->stream, failure, vtbl == &retry_failure_vtbl);
    }
    hr = IMFMediaSession_Shutdown(session);
    ok(hr == S_OK, "Session shutdown returned %#lx.\n", hr);
    hr = IMFMediaSource_Shutdown(source);
    ok(hr == S_OK, "Source shutdown returned %#lx.\n", hr);
    IMFMediaSession_Release(session);
    IMFMediaSource_Release(source);
    IMFMediaSink_Release(&sink->IMFMediaSink_iface);
    if (mft)
        IMFTransform_Release(mft);
    IMFMediaType_Release(type);
}

START_TEST(session_errors)
{
    HRESULT (WINAPI *startup)(void), (WINAPI *shutdown)(void) = MFShutdown;
    HMODULE queues = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    input_failure_vtbl = output_failure_vtbl = test_transform_vtbl;
    input_failure_vtbl.ProcessEvent = output_failure_vtbl.ProcessEvent = pass_event;
    input_failure_vtbl.ProcessInput = fail_input;
    output_failure_vtbl.ProcessOutput = fail_output;
    retry_failure_vtbl = output_failure_vtbl;
    retry_failure_vtbl.ProcessOutput = fail_output_twice;
    marker_vtbl = test_stream_sink_vtbl;
    marker_vtbl.PlaceMarker = forward_marker;
    sink_failure_vtbl = marker_vtbl;
    sink_failure_vtbl.ProcessSample = fail_sink;
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    if (hr == E_NOTIMPL)
        queues = LoadLibraryA("rtworkq.dll");
    if (queues)
    {
        startup = (void *)GetProcAddress(queues, "RtwqStartup");
        shutdown = (void *)GetProcAddress(queues, "RtwqShutdown");
        if (startup && shutdown)
            hr = startup();
    }
    ok(hr == S_OK, "Startup returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        winetest_push_context("ProcessOutput");
        test_sample_failure(E_FAIL, &output_failure_vtbl);
        winetest_pop_context();
        winetest_push_context("ProcessOutput retry");
        test_sample_failure(E_FAIL, &retry_failure_vtbl);
        winetest_pop_context();
        winetest_push_context("ProcessInput");
        test_sample_failure(MF_E_INVALID_STREAM_DATA, &input_failure_vtbl);
        winetest_pop_context();
        winetest_push_context("ProcessSample");
        test_sample_failure(MF_E_INVALID_TIMESTAMP, NULL);
        winetest_pop_context();
        hr = shutdown();
        ok(hr == S_OK, "Shutdown returned %#lx.\n", hr);
    }
    if (queues)
        FreeLibrary(queues);
    CoUninitialize();
}
