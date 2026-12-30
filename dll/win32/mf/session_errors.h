/*
 * PROJECT:     LiberNT Media Foundation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Report transform failures to the media session client
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

static HRESULT transform_node_read_samples(const struct media_session *session, struct topo_node *node, BOOL *output_error);
static void transform_node_deliver_output(struct media_session *session, struct topo_node *node, BOOL retry);

static BOOL session_report_transform_error(const struct media_session *session, HRESULT status)
{
    HRESULT hr;

    if (SUCCEEDED(status))
        return FALSE;

    assert(session->event_queue);
    hr = IMFMediaEventQueue_QueueEventParamVar(session->event_queue, MEError, &GUID_NULL, status, NULL);
    if (FAILED(hr))
        WARN("Failed to queue transform error %#lx, hr %#lx.\n", status, hr);
    return TRUE;
}

static BOOL session_discard_failed_output(struct topo_node *node, MFT_OUTPUT_DATA_BUFFER *buffers,
        HRESULT status, BOOL *failed)
{
    if (SUCCEEDED(status) || status == MF_E_TRANSFORM_NEED_MORE_INPUT || status == MF_E_TRANSFORM_STREAM_CHANGE)
        return FALSE;

    *failed = TRUE;
    release_output_samples(node, buffers);
    free(buffers);
    return TRUE;
}

static HRESULT session_pull_output(const struct media_session *session, struct topo_node *node, BOOL *failed)
{
    HRESULT hr;

    *failed = FALSE;
    hr = transform_node_read_samples(session, node, failed);
    if (*failed)
    {
        assert(FAILED(hr));
        session_report_transform_error(session, hr);
    }
    return hr;
}

static HRESULT transform_node_pull_samples(const struct media_session *session, struct topo_node *node)
{
    BOOL failed;

    return session_pull_output(session, node, &failed);
}

static void transform_node_deliver_samples(struct media_session *session, struct topo_node *node)
{
    transform_node_deliver_output(session, node, FALSE);
}

static void session_pull_and_deliver_samples(struct media_session *session, struct topo_node *node)
{
    BOOL failed;

    session_pull_output(session, node, &failed);
    transform_node_deliver_output(session, node, failed);
}

static HRESULT session_pull_requested_output(struct media_session *session, struct topo_node *node,
        struct transform_stream *stream, struct topo_node *downstream, BOOL *retry)
{
    BOOL failed = FALSE;
    HRESULT hr;

    assert(stream->requests);
    assert(!node->u.transform.async);

    if (!*retry)
        return transform_node_pull_samples(session, node);

    /* A second failure ends this request without replacing the original MEError. */
    *retry = FALSE;
    hr = transform_node_read_samples(session, node, &failed);
    if (failed)
    {
        assert(FAILED(hr));
        assert(stream->requests);
        if (stream->requests)
        {
            stream->requests--;
            if (downstream->type == MF_TOPOLOGY_OUTPUT_NODE && downstream->u.sink.requests)
                downstream->u.sink.requests--;
        }
    }
    return hr;
}
