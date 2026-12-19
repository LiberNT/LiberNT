#pragma once

#define CdIsRawDevice(IC,S) (           \
    ((S) == STATUS_DEVICE_NOT_READY) || \
    ((S) == STATUS_NO_MEDIA_IN_DEVICE)  \
)


/* A new absolute open can report an empty drive to its caller. An operation
 * tied to an existing file may still need the original disc. */
static inline BOOLEAN
CdShouldPromptForMedia(
    PIO_STACK_LOCATION Stack,
    NTSTATUS Status)
{
    return !(Stack->MajorFunction == IRP_MJ_CREATE &&
             Stack->FileObject != NULL &&
             Stack->FileObject->RelatedFileObject == NULL &&
             CdIsRawDevice(NULL, Status));
}
