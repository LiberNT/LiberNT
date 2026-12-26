/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare external ASLTS methods on ACPICA and the NTOS AML interpreter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "suite.h"

static char Runtime[PATH_MAX], Base[PATH_MAX], Runner[PATH_MAX];
static const struct { const char *Sources, *Methods; } Groups[] = {
    {"manipulation/match1", "MAT0"},
    {"control/ctl0 control/ctl1 control/ctl2", "CTL0 CTL1 CTL2"},
    {"control/while", "WHL0"},
    {"control/switch1 control/switch2 control/switch3", "SW01 SW02 SW03 SW04 SW05 SW06 SW07"},
    {"local/local", "CMO0"},
    {"arithmetic/arithmetic", "ADD0 SUB0 MTP0 DVD0 ICR0 DCR0 AND0 NAN0 NOR0 NOT0 OR00 XOR0 MOD0 SHL0 SHR0 FSL0 FSR0"},
    {"logic/logical", "LAN0 LN00 LOR0 LEQ0 LGR0 LGE0 LL00 LLE0 LNE0"},
    {"manipulation/mid", "MID0"},
    {"manipulation/store manipulation/tointeger manipulation/todecimalstring manipulation/tohexstring "
     "manipulation/touuid manipulation/eisaid manipulation/unicode manipulation/tofrombcd", "TOI0 TOD0 TOH0 TOU0 EIS0 UNI0 BCD1 BCD2"},
    {"manipulation/store manipulation/tostring manipulation/tobuffer manipulation/sizeof manipulation/concatenate",
     "TOB0 TOS0 SZO0 CCT0 TOB0/integer TOB0/dynamic TOB0/buffer"},
    {"manipulation/store manipulation/tostring manipulation/tobuffer manipulation/sizeof manipulation/todecimalstring "
     "manipulation/tohexstring manipulation/tointeger constant/constants control/switch5 control/switch6 descriptor/rtemplate "
     "descriptor/interrupt descriptor/concatenaterestemplate bfield/crbuffield",
     "TOH0 TOB0 TOS0 SZO0 TOI0 TOI0/P308 TOI0/P310 CST1 SW09 SW10 DCM0 RT18 RT1B CBF0"}
};
#define WINDOWS_GROUP (sizeof(Groups) / sizeof(*Groups) - 1)

static char *
Read(const char *Directory, const char *Name)
{
    char Path[PATH_MAX];
    Format(Path, sizeof(Path), "%s/%s", Directory, Name);
    return Contents(Open(Path, "r"));
}

static void
Constants(FILE *File, const char *Text, const char *Names)
{
    for (const char *Line = Text; *Line; )
    {
        size_t Length = strcspn(Line, "\n");
        const char *Name = strstr(Line, "Name (");
        if (Name && Name < Line + Length && strlen(Name) > 10 && Name[10] == ',')
        {
            char Key[7];
            Format(Key, sizeof(Key), " %.4s ", Name + 6);
            if (strstr(Names, Key))
                fprintf(File, "%.*s\n", (int)Length, Line);
        }
        Line += Length;
        if (*Line)
            ++Line;
    }
}

static void
Helpers(FILE *File, const char *Text, const char *Names)
{
    for (const char *Name = Names; *Name; Name += 4)
    {
        int Table = !strncmp(Name, "PF00", 4);
        char Prefix[32];
        Format(Prefix, sizeof(Prefix), "\n    %s (%.4s,", Table ? "Name" : "Method", Name);
        const char *Start = strstr(Text, Prefix);
        const char *End = Start ? strstr(Start + 1, Table ? "\n    })" : "\n    }") : NULL;
        if (!End)
            errx(1, "Missing ASLTS helper %.4s", Name);
        fprintf(File, "%.*s\n", (int)(End - Start + 5 + Table), Start + 1);
    }
}

static unsigned
Group(size_t Index, char **Methods, size_t Capacity, char *Names)
{
    char *Common = Read(Runtime, "cntl/common.asl"), *Exceptions = Read(Runtime, "cntl/ehandle.asl");
    FILE *File = Local("test.asl", "w");
    int Windows = Index == WINDOWS_GROUP;
    char *Sources = strdup(Groups[Index].Sources), *Output;
    unsigned Count = 0;

    if (!Sources)
        err(1, "strdup");
    fprintf(File, "DefinitionBlock (\"\", \"%s\", 2, \"LBRNT\", \"ASLTEST\", 1)\n{\n", Windows ? "SSDT" : "DSDT");
    if (Windows)
        fputs("External (\\_SB.PCI0, DeviceObj)\nScope (\\_SB.PCI0)\n{\nName (LBTS, \"LiberNT ASL test\")\n", File);
    fputs("Name (F64, One)\nName (ISZC, 16)\nName (Y602, Zero)\nName (ERRS, Zero)\n"
          "Method (ERR, 7) { Increment (ERRS) }\nMethod (SRMT, 1) {}\n", File);
    Constants(File, Common, " BIG0 ALL0 C000 C001 C002 C003 C004 C005 C006 C007 C016 Z062 FNAM ");
    Constants(File, Exceptions, " Z063 EXC0 EX00 EX01 EX04 EX05 ");
    Helpers(File, Common, "RNG0M4C0MBS0SFT1SETFTHDR");
    Helpers(File, Exceptions, "CH03CH04ST16PF00");
    free(Common);
    free(Exceptions);
    for (char *Source = strtok(Sources, " "); Source; Source = strtok(NULL, " "))
        fprintf(File, "Include (\"%s/%s.asl\")\n", Base, Source);
    free(Sources);
    for (char *Method = strtok(Names, " "); Method; Method = strtok(NULL, " "))
    {
        if (Count >= Capacity)
            errx(1, "Too many methods");
        fprintf(File, "Method (T%03u, 0) { ", Count);
        Methods[Count++] = Method;
        if (!strncmp(Method, "TOI0/", 5))
            fprintf(File, "Return (ToInteger (DerefOf (%s [11]))) }\n", Method + 5);
        else
        {
            fputs("ERRS = Zero ", File);
            if (!strcmp(Method, "TOB0/integer"))
                fputs("M302 (\"TOB0\", 9, \"p322\", P322, P323, One)", File);
            else if (!strcmp(Method, "TOB0/dynamic"))
                fputs("M322 (\"TOB0\")", File);
            else if (!strcmp(Method, "TOB0/buffer"))
                fputs("M302 (\"TOB0\", 6, \"p325\", P325, P325, One)", File);
            else
                fprintf(File, "%s ()", Method);
            fputs(" Return (ERRS) }\n", File);
        }
    }
    fputs(Windows ? "}\n}\n" : "}\n", File);
    Finish(File);
    if (Run((char *[]){Compiler, "-oa", "-cr", "test.asl", NULL}, 0, 1, &Output, NULL))
        errx(1, "%s", Output);
    free(Output);
    return Count;
}

static long
Result(const char *Output, const char *Entry, int Reference)
{
    char Prefix[100], *End;
    long Value;

    if (Reference)
    {
        Format(Prefix, sizeof(Prefix), "Evaluation of \\%s returned object", Entry);
        Output = strstr(Output, Prefix);
        if (!Output || strstr(Output + 1, Prefix))
            return -1;
        Output = strchr(Output, '\n');
        if (!Output)
            return -1;
        Output += strspn(Output, " \r\n\t");
        strcpy(Prefix, "[Integer] = ");
    }
    else
        Format(Prefix, sizeof(Prefix), "%s = ", Entry);
    if (strncmp(Output, Prefix, strlen(Prefix)) != 0)
        return -1;
    Output += strlen(Prefix);
    errno = 0;
    Value = strtol(Output, &End, Reference ? 16 : 10);
    if (End == Output || errno || (!Reference && End[strspn(End, " \r\n\t")]))
        return -1;
    return Value;
}

static int
Windows(const char *Save)
{
    char *Methods[32], Names[256], Path[PATH_MAX], *Out;
    Format(Names, sizeof(Names), "%s", Groups[WINDOWS_GROUP].Methods);
    Group(WINDOWS_GROUP, Methods, 32, Names);
    Format(Path, sizeof(Path), "%s/test.aml", Work);
    if (Save)
    {
        FILE *Table = Open(Path, "rb"), *Copy = Open(Save, "wbx");
        int Byte;
        while ((Byte = getc(Table)) != EOF)
            putc(Byte, Copy);
        Finish(Table);
        Finish(Copy);
    }
    int Status = Run((char *[]){Runner, "aslts", Path, NULL}, 0, 0, &Out, NULL);
    fputs(Out, stdout);
    free(Out);
    return Status;
}

static int
Selected(void)
{
    unsigned Passed = 0, Shared = 0, Different = 0, Isolated = 0;

    for (size_t I = 0; I < WINDOWS_GROUP; ++I)
    {
        char *Methods[32], Names[256], Commands[512] = "", *Log;
        Format(Names, sizeof(Names), "%s", Groups[I].Methods);
        unsigned Count = Group(I, Methods, 32, Names);
        for (unsigned J = 0; J < Count; ++J)
        {
            size_t Used = strlen(Commands);
            Format(Commands + Used, sizeof(Commands) - Used, "%sexecute T%03u", J ? ";" : "", J);
        }
        char *Args[] = {"acpiexec", "-b", Commands, "test.aml", NULL};
        char *Loop[] = {"acpiexec", "-to", "120", "-b", Commands, "test.aml", NULL};
        if (Run(!strcmp(Methods[0], "WHL0") ? Loop : Args, 0, 1, &Log, NULL))
            errx(1, "%s", Log);
        for (unsigned J = 0; J < Count; ++J)
        {
            char Entry[16], *Out, *Err;
            Format(Entry, sizeof(Entry), "T%03u", J);
            long Reference = Result(Log, Entry, 1);
            if (Reference < 0)
                errx(1, "Missing ACPICA result for %s\n%s", Methods[J], Log);
            int Status = Run((char *[]){Runner, "test.aml", Entry, NULL}, 0, 1, &Out, &Err);
            long Actual = Status ? -1 : Result(Out, Entry, 0);
            printf("%s   ACPICA errors %ld   LiberNT errors ", Methods[J], Reference);
            if (Actual < 0)
                puts("unavailable");
            else
                printf("%ld\n", Actual);
            if (*Err)
                puts(Rtrim(Err));
            if (strchr(Methods[J], '/'))
                Isolated += !Actual && !Reference;
            else if (Reference != Actual)
                ++Different;
            else if (Reference)
                ++Shared;
            else
                ++Passed;
            free(Out);
            free(Err);
        }
        for (char *Line = strtok(Log, "\n"); Line; Line = strtok(NULL, "\n"))
            if (strstr(Line, "ACPI Error:"))
                puts(Line);
        free(Log);
    }
    printf("%u passed, %u failed on both, %u differed or could not run\n", Passed, Shared, Different);
    printf("%u/3 isolated ToBuffer checks passed on both\n", Isolated);
    return !!(Shared || Different || Isolated != 3);
}

static void
StripComments(char *Text)
{
    while (*Text)
    {
        if (!strncmp(Text, "/*", 2) || !strncmp(Text, "//", 2))
        {
            int Block = Text[1] == '*';
            char *End = Block ? strstr(Text + 2, "*/") : strchr(Text, '\n');
            if (End)
                End += Block ? 2 : 0;
            else
                End = Text + strlen(Text);
            memset(Text, ' ', End - Text);
            Text = End;
        }
        else
            ++Text;
    }
}

static void
Firmware(const char *Source, const char *Name)
{
    char *Text = Read(Base, Source), Pattern[64];
    StripComments(Text);
    Format(Pattern, sizeof(Pattern), "Name (%.4s, Buffer (0x", Name);
    char *NameAt = strstr(Text, Pattern);
    char *Start = NameAt ? strchr(NameAt, '{') : NULL;
    if (!Start || !strstr(Start, "})"))
        errx(1, "No %.4s table in %s", Name, Source);
    *strstr(Start, "})") = 0;
    FILE *File = Local(Name, "wb");
    while ((Start = strstr(Start, "0x")))
    {
        char *End;
        unsigned long Byte = strtoul(Start, &End, 16);
        if (Byte > 255 || End <= Start + 2)
            errx(1, "Bad byte in %s", Source);
        putc((int)Byte, File);
        Start = End;
    }
    Finish(File);
    free(Text);
}

typedef struct
{
    char Path[PATH_MAX], Methods[100][5], Tables[32][24];
    char *Name;
    unsigned Count, TableCount;
} COLLECTION;

static void
Calls(COLLECTION *Collection)
{
    char *Text = Read(Collection->Path, "RUN.asl");
    StripComments(Text);
    for (char *Line = strtok(Text, "\n"); Line; Line = strtok(NULL, "\n"))
    {
        char Name[5];
        int End = 0;
        sscanf(Line, " %4[A-Z0-9_] ( )%n", Name, &End);
        if (!End || strlen(Name) < 3 || !strcmp(Name, "FTTT") || !strcmp(Name, "SKIP") || !strcmp(Name, "BLCK"))
            continue;
        unsigned I = 0;
        while (I < Collection->Count && strcmp(Name, Collection->Methods[I]) != 0)
            ++I;
        if (I == Collection->Count)
        {
            if (I >= 100)
                errx(1, "Too many methods for LBxx");
            strcpy(Collection->Methods[Collection->Count++], Name);
        }
    }
    free(Text);
}

static int
Compile(COLLECTION *Collection, const char *Block)
{
    unsigned I = Collection->TableCount, Count = 4;
    char *Args[96] = {Compiler, "-oa", "-cr", "-ve"};
    char Path[PATH_MAX], Prefix[24], Source[24], Key[PATH_MAX], *Make = NULL, *Out;
    const char *Name = Collection->Name;
    if (I >= 32)
        errx(1, "Too many DefinitionBlocks");
    Format(Prefix, sizeof(Prefix), "table%u", I);
    Format(Source, sizeof(Source), "%s.asl", Prefix);
    Format(Collection->Tables[I], sizeof(Collection->Tables[I]), "%s.aml", Prefix);
    FILE *File = Local(Source, "w");
    if (!I)
    {
        const char *End = strrchr(Block, '}');
        if (!End)
            errx(1, "Unterminated DefinitionBlock in %s", Name);
        fwrite(Block, 1, End - Block, File);
        for (unsigned J = 0; J < Collection->Count; ++J)
            fprintf(File, "Method (LB%02u, 0) { STRT (Zero) %s () Return (Add (ERRS, ERR7)) }\n", J, Collection->Methods[J]);
        Block = End;
        Format(Path, sizeof(Path), "%s/Makefile", Collection->Path);
        if (!access(Path, R_OK))
        {
            Make = Read(Collection->Path, "Makefile");
            char *Next = Make;
            while ((Next = strstr(Next, "-vx")))
            {
                Next += 3;
                Next += strspn(Next, " \t");
                size_t Digits = strspn(Next, "0123456789");
                if (!Digits)
                    continue;
                if (Count > 82)
                    errx(1, "Too many compiler diagnostics");
                Args[Count++] = "-vx";
                Args[Count++] = Next;
                Next += Digits;
                if (*Next)
                    *Next++ = 0;
            }
        }
        Format(Key, sizeof(Key), " %s ", Name);
        if (strstr(" control descriptor external manipulation module name reference region table ", Key))
        {
            Args[Count++] = "-vx";
            Args[Count++] = "6141";
        }
        if (!strcmp(Name, "module"))
        {
            Args[Count++] = "-vx";
            Args[Count++] = "6142";
        }
    }
    else if (I == 1 && !strcmp(Name, "external"))
    {
        Args[Count++] = "-vx";
        Args[Count++] = "6141";
    }
    fputs(Block, File);
    Finish(File);
    Args[Count++] = "-I";
    Args[Count++] = Collection->Path;
    Args[Count++] = "-p";
    Args[Count++] = Prefix;
    Args[Count++] = Source;
    int Status = Run(Args, 0, 1, &Out, NULL);
    free(Make);
    if (Status)
        printf("%s compile failed\n%s\n", Name, Out);
    else
        Collection->TableCount++;
    free(Out);
    return !Status;
}

static int
Prepare(COLLECTION *Collection)
{
    Calls(Collection);
    if (!Collection->Count)
    {
        printf("%s compile failed\nNo test methods found in %s\n", Collection->Name, Collection->Path);
        return 0;
    }
    char *Text = Read(Collection->Path, "MAIN.asl");
    char *Block = Text;
    int Ok = 1;
    while ((Block = strstr(Block, "DefinitionBlock")))
    {
        if (Block != Text && Block[-1] != '\n')
        {
            ++Block;
            continue;
        }
        char *Next = strstr(Block, "\nDefinitionBlock");
        if (Next)
            Next[1] = 0;
        Ok = Compile(Collection, Block);
        if (!Ok || !Next)
            break;
        Next[1] = 'D';
        Block = Next + 1;
    }
    free(Text);
    if (Ok && !Collection->TableCount)
    {
        printf("%s compile failed\nNo DefinitionBlock in %s\n", Collection->Name, Collection->Path);
        return 0;
    }
    return Ok;
}

static const char *
Conflict(const char *Name, long Value)
{
    static const struct { const char *Method; long Expected; const char *Reason; } Cases[] = {
        {"CBF0", 1280, "uACPI string-and-buffer-stores-to-fields keeps the last part of a long store to a field"},
        {"BFC0", 384, "uACPI string-and-buffer-stores-to-fields keeps the last part of a long store to a field"},
        {"RFC0", -1, "uACPI table-loading-2 refuses a store through a reference to a local package, which M743 needs"},
        {"REF9", 5289, "uACPI store-via-argx-to-namespace-objects and index-references refuse these stores"},
        {"TOH0", 2, "uACPI to-x expects another ToHexString format"},
        {"DCM0", 2, "uACPI to-x expects another ToHexString format"},
        {"TOI0", 4, "uACPI to-integer expects other octal and long hexadecimal results"},
        {"M300", 1, "M0BA expects a mutex order exception that neither ACPICA nor uACPI raises when it runs alone"}
    };
    for (size_t I = 0; I < sizeof(Cases) / sizeof(*Cases); ++I)
        if (!strcmp(Name, Cases[I].Method) && Cases[I].Expected == Value)
            return Cases[I].Reason;
    return NULL;
}

static long
Compare(COLLECTION *Collection, unsigned Index, unsigned *References)
{
    char Entry[16], Command[32], *Logs[2];
    int Status[2];
    long Results[2];
    unsigned Lines = 0;
    char *Method = Collection->Methods[Index];

    Format(Entry, sizeof(Entry), "LB%02u", Index);
    Format(Command, sizeof(Command), "execute %s", Entry);
    printf("%s/%s", Collection->Name, Method);
    for (int I = 0; I < 2; ++I)
    {
        char *Args[40] = {0};
        unsigned Count = 0;
        if (!I)
        {
            Args[Count++] = "acpiexec";
            if (!strcmp(Method, "WHL0"))
            {
                Args[Count++] = "-to";
                Args[Count++] = "120";
            }
            Args[Count++] = "-b";
            Args[Count++] = Command;
        }
        else
        {
            Args[Count++] = Runner;
            Args[Count++] = "--firmware";
            Args[Count++] = "SSDT.bin";
            Args[Count++] = "--firmware";
            Args[Count++] = "OEMT.bin";
            Args[Count++] = "--method";
            Args[Count++] = Entry;
        }
        for (unsigned J = 0; J < Collection->TableCount; ++J)
            Args[Count++] = Collection->Tables[J];
        Status[I] = Run(Args, I ? 60 : 180, 1, &Logs[I], NULL);
        Results[I] = Status[I] ? -1 : Result(Logs[I], Entry, !I);
        printf("   %s errors ", I ? "LiberNT" : "ACPICA");
        if (Results[I] < 0)
            printf("None");
        else
            printf("%ld", Results[I]);
    }
    puts("");
    for (int I = 0; I < 2; ++I)
    {
        if (Status[I] == -1 && Lines < 5)
        {
            printf("%s timed out\n", I ? "LiberNT" : "ACPICA");
            ++Lines;
        }
        else if (Results[I] < 0)
        {
            for (char *Line = strtok(Logs[I], "\n"); Line && Lines < 5; Line = strtok(NULL, "\n"))
            {
                if (strstr(Line, "failed") || strstr(Line, "AML offset") || strstr(Line, "Error:"))
                {
                    puts(Line);
                    ++Lines;
                }
            }
        }
        free(Logs[I]);
    }
    *References += Results[0] == 0;
    return Results[1];
}

static int
Functional(void)
{
    char Pattern[PATH_MAX], *Names = NULL;
    size_t Length = 0;
    unsigned Passed = 0, Failed = 0, Known = 0, References = 0, Errors = 0;
    glob_t Files = {0};
    FILE *Unexpected = open_memstream(&Names, &Length);

    if (!Unexpected)
        err(1, "open_memstream");
    Format(Pattern, sizeof(Pattern), "%s/*/MAIN.asl", Base);
    if (glob(Pattern, 0, NULL, &Files) || !Files.gl_pathc)
        errx(1, "No ASLTS functional collections in %s", Base);
    Firmware("region/dtregions.asl", "SSDT.bin");
    Firmware("table/loadtable.asl", "OEMT.bin");
    for (size_t I = 0; I < Files.gl_pathc; ++I)
    {
        COLLECTION Collection = {0};
        Format(Collection.Path, sizeof(Collection.Path), "%s", Files.gl_pathv[I]);
        *strrchr(Collection.Path, '/') = 0;
        Collection.Name = strrchr(Collection.Path, '/') + 1;
        if (!strcmp(Collection.Name, "FULL"))
            continue;
        if (!Prepare(&Collection))
        {
            ++Errors;
            continue;
        }
        for (unsigned J = 0; J < Collection.Count; ++J)
        {
            long Actual = Compare(&Collection, J, &References);
            if (!Actual)
                ++Passed;
            else
            {
                ++Failed;
                const char *Reason = Conflict(Collection.Methods[J], Actual);
                if (Reason)
                {
                    printf("Conflict: %s\n", Reason);
                    ++Known;
                }
                else
                    fprintf(Unexpected, " %s/%s", Collection.Name, Collection.Methods[J]);
            }
        }
    }
    Finish(Unexpected);
    globfree(&Files);
    printf("LiberNT passed %u of %u, ACPICA %u, %u collections failed to compile\n", Passed, Passed + Failed, References, Errors);
    printf("%u failures are known conflicts, %u unexplained%s\n", Known, Failed - Known, Names);
    free(Names);
    return !!(Failed || Errors || !Passed);
}

int
main(int argc, char **argv)
{
    static const struct option Options[] = {
        {"compiler", required_argument, NULL, 'c'}, {"windows", no_argument, NULL, 'w'},
        {"functional", no_argument, NULL, 'f'}, {"save-ssdt", required_argument, NULL, 's'},
        {"help", no_argument, NULL, 'h'}, {0}
    };
    int Option, Full = 0, Win = 0;
    char Root[PATH_MAX], *Save = NULL;

    while ((Option = getopt_long(argc, argv, "h", Options, NULL)) != -1)
    {
        switch (Option)
        {
            case 'c': Compiler = optarg; break;
            case 'w': Win = 1; break;
            case 'f': Full = 1; break;
            case 's': Save = optarg; break;
            default:
                puts("usage: run_aslts aslts runner [--compiler iasl] [--functional | --windows [--save-ssdt file]]");
                return Option == 'h' ? 0 : 2;
        }
    }
    if (argc - optind != 2 || (Full && Win))
        errx(2, "expected aslts and runner, with at most one mode");
    if (Save && !Win)
        errx(2, "--save-ssdt requires --windows");
    if (!realpath(argv[optind], Root) || !realpath(argv[optind + 1], Runner))
        err(1, "suite or runner");
    Format(Runtime, sizeof(Runtime), "%s/src/runtime", Root);
    Format(Base, sizeof(Base), "%s/collections/functional", Runtime);
    Begin();
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (Win)
        return Windows(Save);
    return Full ? Functional() : Selected();
}
