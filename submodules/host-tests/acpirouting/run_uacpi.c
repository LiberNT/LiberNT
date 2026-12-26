/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare external uACPI MAIN and API fixtures on identical AML
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "suite.h"

static const char *
Windows(const char *Name)
{
    static const struct { const char *Cases, *Result; } Facts[] = {
        {" bad-opcodes concat-res copy-object-opregion duplicate-fields-existing-name duplicate-fields duplicate-named "
         "event event-reset index-references indices-1 indices-2 read-from-deleted-field scope store-via-argx-to-namespace-objects ",
         "gives another status or value than the case expects"},
        {" package-reference-cycle reference-cycle-via-reg table-loading-0 table-loading-2 table-overrides ", "rejects Load from a Buffer"},
        {" table-loading-3 table-loading-4 table-loading-5 ", "LoadTable does not find the DSDT"},
        {" copy-object-self copy-object-to-predefined indices-0 ", "stops with a bug check"},
        {" hanging-while infinite-recursion ", "does not finish booting"},
        {" copy-a-method ", "copies an empty object, then returns no value"},
        {" global-lock-is-shared-with-firmware ", "rejects DataTableRegion"},
        {" index-bank-fields ", "reads another value from a split field"},
        {" reg-devices ", "does not call _REG for the method-local region"},
        {" table-loading-1 ", "the first Load leaves no usable handle"}
    };
    char Key[PATH_MAX];

    Format(Key, sizeof(Key), " %.*s ", (int)strlen(Name) - 4, Name);
    for (size_t I = 0; I < sizeof(Facts) / sizeof(*Facts); ++I)
        if (strstr(Facts[I].Cases, Key))
            return Facts[I].Result;
    return NULL;
}

static int
Compile(char *Source, char *Aml)
{
    char *Args[] = {Compiler, "-vw", "3144", "-vw", "2098", "-vw", "6058", "-vw", "6161", "-vw", "6005",
                    "-vw", "6080", "-vw", "6084", "-vw", "6086", "-vw", "2089", "-vw", "2173", "-vw", "6117",
                    "-vw", "3124", "-vw", "3175", "-vw", "3141", "-vw", "6141", "-vw", "6031", "-vw", "6074",
                    "-vw", "6085", "-vw", "3168", "-vw", "2067", "-oa", "-p", Aml, Source, NULL};
    char *Out, *Err;
    int Result = Run(Args, 10, 0, &Out, &Err);

    if (Result)
        printf("COMPILE FAILED %s\nCompiler error:\nstdout:\n%s\nstderr:\n%s\n", strrchr(Source, '/') + 1, Out, Err);
    free(Out);
    free(Err);
    return !Result;
}

static void
Buffer(FILE *Source, const unsigned *Values, unsigned Count)
{
    fprintf(Source, "Buffer(%u) { ", Count);
    for (unsigned I = 0; I < Count; ++I)
        fprintf(Source, "%s%u", I ? ", " : "", Values[I]);
    fputs(" }", Source);
}

static void
Fields(FILE *Source, int Write, char *Answers)
{
    static const unsigned Data[] = {0xac, 0x12, 0x42, 0xca, 0xde, 0xff, 0xcb, 0xdd};

    fputs("// Name: (generated) Buffer fields\n// Expect: int => 0\n"
          "DefinitionBlock (\"\", \"DSDT\", 2, \"uTEST\", \"TESTTABL\", 0xF0F0F0F0)\n{\nName(BUFF, ", Source);
    Buffer(Source, Data, 8);
    fputs(")\nName(BUFX, Buffer(8) {})\n", Source);
    if (Answers)
        fputs("Name(FAIL, 0)\nName(PASS, 0)\nMethod (FDBG, 3) { Debug = Arg0 Debug = Arg1 Debug = Arg2 FAIL++ }\n", Source);
    for (unsigned Bit = 0; Bit < 64; ++Bit)
    {
        fprintf(Source, "Method (FT%u) {\n", Bit);
        for (unsigned Width = 1; Width <= 64 - Bit; ++Width)
        {
            unsigned Bytes = (Width + 7) / 8;
            fprintf(Source, "CreateField(%s, %u, %u, FI%02X)\n", Write ? "BUFX" : "BUFF", Bit, Width, Width);
            if (Write)
            {
                unsigned Start = 7 / Bytes * Bytes;
                fprintf(Source, "FI%02X = ", Width);
                if (Answers)
                    fputs("BUFF", Source);
                else
                    Buffer(Source, Data + Start, 8 - Start);
                fputc('\n', Source);
            }
            if (!Answers)
                fprintf(Source, "Debug = FI%02X\n", Width);
            else
            {
                unsigned Values[8] = {0};
                Answers = strstr(Answers, "\n    0000: ");
                if (!Answers)
                    errx(1, "Missing acpiexec result for field %u:%u", Bit, Width);
                Answers += strlen("\n    0000: ");
                for (unsigned I = 0; I < Bytes; ++I)
                {
                    if (sscanf(Answers, "%2x", &Values[I]) != 1 || strlen(Answers) < 3)
                        errx(1, "Invalid acpiexec buffer");
                    Answers += 3;
                }
                fprintf(Source, "If (FI%02X == ", Width);
                Buffer(Source, Values, Bytes);
                fprintf(Source, ") { PASS++ } Else { FDBG(FI%02X, __LINE__, \"FI%02X\") }\n", Width, Width);
                if (Write)
                    fputs("BUFX = 0\n", Source);
            }
        }
        fputs("}\n", Source);
    }
    fputs("Method (MAIN) {\n", Source);
    for (unsigned I = 0; I < 64; ++I)
        fprintf(Source, "FT%u()\n", I);
    if (Answers)
        fputs("Return (FAIL)\n", Source);
    fputs("}\n}\n", Source);
    Finish(Source);
}

static void
Generate(int Write, char *Path)
{
    char Source[PATH_MAX], Aml[PATH_MAX], *Out, *Err;
    char *Args[] = {"acpiexec", "-b", "execute MAIN", Aml, NULL};
    const char *Kind = Write ? "writes" : "reads";

    Format(Source, sizeof(Source), "%s/buffer-%s-answers.asl", Work, Kind);
    Format(Aml, sizeof(Aml), "%s/buffer-%s-answers.aml", Work, Kind);
    Fields(Open(Source, "w"), Write, NULL);
    if (!Compile(Source, Aml) || Run(Args, 0, 0, &Out, &Err))
        errx(1, "Failed to get buffer %s from acpiexec", Kind);
    fputs(Err, stderr);
    Format(Path, PATH_MAX, "%s/2080-buffer-%s.asl", Work, Kind);
    Fields(Open(Path, "w"), Write, Out);
    free(Out);
    free(Err);
}

static int
Execute(char *Runner, char *Aml, char *Type, char *Value)
{
    char *Args[] = {Runner, Aml, "--expect", Type, Value, NULL};
    char *Out, *Err;
    int Result = Run(Args, 0, 0, &Out, &Err);

    if (Result)
        puts(Rtrim(*Err ? Err : Out));
    free(Out);
    free(Err);
    return !Result;
}

int
main(int argc, char **argv)
{
    static const struct option Options[] = {
        {"compiler", required_argument, NULL, 'c'}, {"api-runner", required_argument, NULL, 'a'},
        {"reference", required_argument, NULL, 'r'}, {"help", no_argument, NULL, 'h'}, {0}
    };
    char *Api = NULL, *Reference = NULL, Pattern[PATH_MAX], Generated[2][PATH_MAX];
    size_t Passed = 0, Failed = 0, ApiCount = 0, ApiPass = 0, Different = 0, Errors = 0, RefPass = 0;
    int Option;
    glob_t Files = {0};

    while ((Option = getopt_long(argc, argv, "h", Options, NULL)) != -1)
    {
        switch (Option)
        {
            case 'c': Compiler = optarg; break;
            case 'a': Api = optarg; break;
            case 'r': Reference = optarg; break;
            default:
                puts("usage: run_uacpi tests runner [--compiler iasl] [--api-runner acpi_uacpi] [--reference test-runner]");
                return Option == 'h' ? 0 : 2;
        }
    }
    if (argc - optind != 2)
        errx(2, "expected tests and runner");
    Format(Pattern, sizeof(Pattern), "%s/test-cases/*.asl", argv[optind]);
    if (glob(Pattern, 0, NULL, &Files) || !Files.gl_pathc)
        errx(1, "No uACPI test sources");
    Begin();
    Generate(0, Generated[0]);
    Generate(1, Generated[1]);
    size_t Total = Files.gl_pathc + 2;
    for (size_t I = 0; I < Total; ++I)
    {
        char *Source = I < Files.gl_pathc ? Files.gl_pathv[I] : Generated[I - Files.gl_pathc];
        const char *Name = strrchr(Source, '/') + 1;
        char Aml[PATH_MAX], *Line = NULL, *Type, *Value;
        size_t Size = 0;
        FILE *File;

        Format(Aml, sizeof(Aml), "%s/%.*s.aml", Work, (int)strlen(Name) - 4, Name);
        if (!Compile(Source, Aml))
        {
            ++Errors;
            continue;
        }
        File = Open(Source, "r");
        for (int Row = 0; Row < 2; ++Row)
            if (getline(&Line, &Size, File) < 0)
                errx(1, "Missing expectation in %s", Name);
        Finish(File);
        Type = strchr(Line, ':');
        Value = Type ? strstr(Type, "=>") : NULL;
        if (!Value)
            errx(1, "Bad expectation in %s", Name);
        *Value = 0;
        Value += 2;
        ++Type;
        Value = Rtrim(Value + strspn(Value, " \t"));
        Type = Rtrim(Type + strspn(Type, " \t"));
        if (Reference)
        {
            if (Execute(Reference, Aml, Type, Value))
                ++RefPass;
            else
                printf("REFERENCE FAILED %s\n", Name);
        }
        if (!strcmp(Type, "str") && !strncmp(Value, "check-", 6))
        {
            ++ApiCount;
            if (!Api)
                printf("API %s requires acpi_uacpi (%s)\n", Name, Value);
            else if (Execute(Api, Aml, Type, Value))
            {
                printf("PASS %s\n", Name);
                ++ApiPass;
            }
            else
                printf("FAIL %s expected %s\n", Name, Value);
        }
        else if (Execute(argv[optind + 1], Aml, Type, Value))
        {
            const char *Fact = Windows(Name);
            printf("PASS %s", Name);
            if (Fact)
            {
                printf(" (Windows 11 %s)", Fact);
                ++Different;
            }
            puts("");
            ++Passed;
        }
        else
        {
            printf("FAIL %s expected %s %s\n", Name, Type, Value);
            ++Failed;
        }
        free(Line);
    }
    globfree(&Files);
    printf("LiberNT MAIN %zu/%zu passed, %zu failed, %zu uACPI API cases, %zu compile failures\n",
           Passed, Passed + Failed, Failed, ApiCount, Errors);
    if (Api)
        printf("LiberNT API %zu/%zu passed\n", ApiPass, ApiCount);
    printf("%zu passed cases differ from Windows 11\n", Different);
    if (Reference)
        printf("uACPI %zu/%zu passed\n", RefPass, Total);
    return !Passed || Failed || Errors || (Api && ApiPass != ApiCount) || (Reference && RefPass != Total);
}
