/* Check the CDFS hard-error decision without a real drive or an interactive popup. */
#include <ntddk.h>
#include <stdio.h>
#include "drivers/filesystems/cdfs/harderr.h"

static int Failures;

static void Check(const char *Name, BOOLEAN Actual, BOOLEAN Expected)
{
    if (Actual != Expected)
    {
        fprintf(stderr, "%s: expected prompt %u, got %u\n", Name, (unsigned)Expected, (unsigned)Actual);
        ++Failures;
    }
}

int main(void)
{
    FILE_OBJECT File = {0}, Parent = {0};
    IO_STACK_LOCATION Stack = {0};
    Stack.MajorFunction = IRP_MJ_CREATE;
    Stack.FileObject = &File;
    Check("empty drive", CdShouldPromptForMedia(&Stack, STATUS_NO_MEDIA_IN_DEVICE), FALSE);
    Check("drive not ready", CdShouldPromptForMedia(&Stack, STATUS_DEVICE_NOT_READY), FALSE);
    Check("wrong volume", CdShouldPromptForMedia(&Stack, STATUS_WRONG_VOLUME), TRUE);
    File.RelatedFileObject = &Parent;
    Check("relative open", CdShouldPromptForMedia(&Stack, STATUS_NO_MEDIA_IN_DEVICE), TRUE);
    File.RelatedFileObject = NULL;
    Stack.MajorFunction = IRP_MJ_READ;
    Check("open file", CdShouldPromptForMedia(&Stack, STATUS_DEVICE_NOT_READY), TRUE);
    Stack.MajorFunction = IRP_MJ_CREATE;
    Stack.FileObject = NULL;
    Check("no file object", CdShouldPromptForMedia(&Stack, STATUS_NO_MEDIA_IN_DEVICE), TRUE);
    return Failures != 0;
}
