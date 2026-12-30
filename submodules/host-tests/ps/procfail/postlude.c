
static int Checks, Failures;

static void
Fail(const char *Name, NTSTATUS Cfg, NTSTATUS Initialize, PVOID Section)
{
    EPROCESS Parent = { 0 }, Process = { 0 };
    NTSTATUS Status;

    Registered = 0;
    CfgStatus = Cfg;
    InitializeStatus = Initialize;
    Status = CreateProcess(&Process, &Parent, Section);
    ++Checks;
    if (Status != (NT_SUCCESS(Cfg) ? Initialize : Cfg))
    {
        printf("%s: status %d\n", Name, Status);
        ++Failures;
    }
    if (NT_SUCCESS(Status))
        DeleteProcess(&Process);
    ++Checks;
    if (Registered != 0)
    {
        printf("%s: %d address space(s) left behind by a deleted process\n", Name, Registered);
        ++Failures;
    }
}

int
main(void)
{
    static int Section;

    Fail("success", STATUS_SUCCESS, STATUS_SUCCESS, &Section);
    Fail("CFG bitmap fails", STATUS_INSUFFICIENT_RESOURCES, STATUS_SUCCESS, &Section);
    Fail("image mapping fails", STATUS_SUCCESS, STATUS_INSUFFICIENT_RESOURCES, &Section);
    Fail("fork fails", STATUS_SUCCESS, STATUS_PROCESS_IS_TERMINATING, NULL);
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
