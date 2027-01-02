/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where cabman -E puts the files of a cabinet
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define _XOPEN_SOURCE 700
#include <dirent.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *Cabman;
static char Folder[256];
static unsigned Checks, Failures;

#define CHECK(Condition, ...) \
    do \
    { \
        Checks++; \
        if (!(Condition)) \
        { \
            Failures++; \
            printf("line %d: ", __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

/* cabman only reads a name when at least PATH_MAX more bytes follow it */
#define FILE_SIZE PATH_MAX

static unsigned char Cabinet[4 * PATH_MAX];
static size_t Size;

static void Put(const void *Data, size_t Length)
{
    memcpy(Cabinet + Size, Data, Length);
    Size += Length;
}

static void PutNumber(uint32_t Value, unsigned Length)
{
    unsigned i;

    for (i = 0; i < Length; i++)
        Cabinet[Size++] = (unsigned char)(Value >> (8 * i));
}

static void Patch(size_t At, uint32_t Value)
{
    size_t End = Size;

    Size = At;
    PutNumber(Value, 4);
    Size = End;
}

static void MakeCabinet(const char *Path, const char *Name)
{
    size_t Files, Folders;
    FILE *File;
    unsigned i;

    Size = 0;
    Put("MSCF\0\0\0\0", 8);
    for (i = 0; i < 4; i++)
        PutNumber(0, 4);
    PutNumber(0x0103, 2);
    PutNumber(1, 2);
    PutNumber(2, 2);
    PutNumber(0, 2);
    PutNumber(1, 2);
    PutNumber(0, 2);
    Folders = Size;
    PutNumber(0, 4);
    PutNumber(1, 2);
    PutNumber(0, 2);
    Files = Size;
    for (i = 0; i < 2; i++)
    {
        const char *Entry = i ? "after" : Name;

        PutNumber(FILE_SIZE, 4);
        PutNumber(FILE_SIZE * i, 4);
        PutNumber(0, 2);
        PutNumber(0x5c21, 2);
        PutNumber(0, 2);
        PutNumber(0x20, 2);
        Put(Entry, strlen(Entry) + 1);
    }
    Patch(16, (uint32_t)Files);
    Patch(Folders, (uint32_t)Size);
    PutNumber(0, 4);
    PutNumber(2 * FILE_SIZE, 2);
    PutNumber(2 * FILE_SIZE, 2);
    memset(Cabinet + Size, 'd', 2 * FILE_SIZE);
    Size += 2 * FILE_SIZE;
    Patch(8, (uint32_t)Size);

    File = fopen(Path, "wb");
    CHECK(File && fwrite(Cabinet, 1, Size, File) == Size, "%s was not written", Path);
    if (File)
        fclose(File);
}

static void ListFiles(const char *Path, const char *Name, char *List, size_t Length)
{
    char Child[PATH_MAX], Shown[PATH_MAX];
    struct dirent **Entries;
    struct stat Status;
    int Count, i;

    Count = scandir(Path, &Entries, NULL, alphasort);
    for (i = 0; i < Count; i++)
    {
        const char *Entry = Entries[i]->d_name;

        if (strcmp(Entry, ".") && strcmp(Entry, ".."))
        {
            snprintf(Child, sizeof(Child), "%s/%s", Path, Entry);
            snprintf(Shown, sizeof(Shown), "%s%s", Name, Entry);
            if (!lstat(Child, &Status) && S_ISDIR(Status.st_mode))
            {
                strncat(Shown, "/", sizeof(Shown) - strlen(Shown) - 1);
                ListFiles(Child, Shown, List, Length);
                rmdir(Child);
            }
            else
            {
                CHECK(Status.st_size == FILE_SIZE, "%.40s has %ld bytes", Shown, (long)Status.st_size);
                strncat(List, Shown, Length - strlen(List) - 1);
                strncat(List, " ", Length - strlen(List) - 1);
                unlink(Child);
            }
        }
        free(Entries[i]);
    }
    if (Count >= 0)
        free(Entries);
}

static int Run(const char *Destination)
{
    const char *Arguments[6];
    int Status, i = 0;
    pid_t Child;

    Arguments[i++] = Cabman;
    Arguments[i++] = "-E";
    if (Destination)
    {
        Arguments[i++] = "-L";
        Arguments[i++] = Destination;
    }
    Arguments[i++] = Destination ? "names.cab" : "../../../names.cab";
    Arguments[i] = NULL;

    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        setenv("ASAN_OPTIONS", "detect_leaks=0:exitcode=66", 1);
        /* Without -L the current folder is the destination */
        if (!chdir(Folder) && (Destination || !chdir("r/a/out")))
        {
            alarm(30);
            execv(Cabman, (char *const *)Arguments);
        }
        _exit(127);
    }
    if (Child < 0 || waitpid(Child, &Status, 0) != Child || !WIFEXITED(Status))
        return -1;
    return WEXITSTATUS(Status);
}

static void Unpack(const char *Name, const char *Destination, int Status, const char *Expected)
{
    const char *Made[] = { "r", "r/a", "r/a/out", "r/a/out/sub", NULL };
    char Path[PATH_MAX], Own[512], List[4 * PATH_MAX] = "";
    int Result;
    unsigned i;

    snprintf(Own, sizeof(Own), "r/a/out/%s", strrchr(Folder, '/') + 1);
    Made[4] = Own;
    for (i = 0; i < sizeof(Made) / sizeof(Made[0]); i++)
    {
        snprintf(Path, sizeof(Path), "%s/%s", Folder, Made[i]);
        mkdir(Path, 0700);
    }
    snprintf(Path, sizeof(Path), "%s/names.cab", Folder);
    MakeCabinet(Path, Name);

    Result = Run(Destination);
    unlink(Path);

    snprintf(Path, sizeof(Path), "%s/r", Folder);
    ListFiles(Path, "", List, sizeof(List));
    rmdir(Path);

    CHECK(Result == Status, "%.40s: exit code %d, expected %d", Name, Result, Status);
    CHECK(!strcmp(List, Expected), "%.40s: the files are \"%.200s\"", Name, List);
}

int main(int argc, char **argv)
{
    static const struct { const char *Name, *Extracted; } Ordinary[] =
    {
        { "plain", "a/out/after a/out/plain " },
        { "..up", "a/out/..up a/out/after " },
        { "sub/inside", "a/out/after a/out/sub/inside " },
        /* Not a separator here */
        { "sub\\literal", "a/out/after a/out/sub\\literal " },
        /* No drive letters here either */
        { "C:drive", "a/out/C:drive a/out/after " },
        { "C:\\drive", "a/out/C:\\drive a/out/after " },
    };
    static const char *const Refused[] =
    {
        "../up",
        "..\\up",
        "sub/../../deep",
        "sub\\..\\..\\deep",
        "sub/../inside",
        "sub\\..\\inside",
        "..",
        "C:../up",
    };
    static char Destination[PATH_MAX], Name[201], List[PATH_MAX];
    char Rooted[2][512], Extracted[2][512];
    const char *Own;
    const char *Temp = getenv("TMPDIR");
    size_t Length;
    unsigned i;

    if (argc != 2)
        return 2;
    Cabman = argv[1];
    snprintf(Folder, sizeof(Folder), "%s/cabman.XXXXXX", Temp && *Temp ? Temp : "/tmp");
    if (strlen(Folder) + 1 == sizeof(Folder) || !mkdtemp(Folder))
    {
        perror("mkdtemp");
        return 2;
    }

    for (i = 0; i < sizeof(Ordinary) / sizeof(Ordinary[0]); i++)
    {
        Unpack(Ordinary[i].Name, "r/a/out", 0, Ordinary[i].Extracted);
        Unpack(Ordinary[i].Name, NULL, 0, Ordinary[i].Extracted);
    }
    for (i = 0; i < sizeof(Refused) / sizeof(Refused[0]); i++)
    {
        Unpack(Refused[i], "r/a/out", 1, "");
        Unpack(Refused[i], NULL, 1, "");
    }

    /* Names that start with a separator, of a folder that does not exist at the root of the file system */
    Own = strrchr(Folder, '/') + 1;
    snprintf(Rooted[0], sizeof(Rooted[0]), "/%s/rooted", Own);
    snprintf(Extracted[0], sizeof(Extracted[0]), "a/out/after a/out/%s/rooted ", Own);
    snprintf(Rooted[1], sizeof(Rooted[1]), "\\%s\\rooted", Own);
    snprintf(Extracted[1], sizeof(Extracted[1]), "a/out/\\%s\\rooted a/out/after ", Own);
    for (i = 0; i < 2; i++)
    {
        Unpack(Rooted[i], "r/a/out", 0, Extracted[i]);
        Unpack(Rooted[i], NULL, 0, Extracted[i]);
    }

    /* A folder that, with the separator cabman adds, leaves room for a name of 200 characters and no more */
    memset(Name, 'n', sizeof(Name) - 1);
    Length = PATH_MAX - sizeof(Name) - 1;
    strcpy(Destination, (Length - strlen("r/a/out")) % 2 ? "r//a/out" : "r/a/out");
    while (strlen(Destination) < Length)
        strcat(Destination, "/.");
    snprintf(List, sizeof(List), "a/out/after a/out/%s ", Name);
    Unpack(Name, Destination, 0, List);

    /* One character more does not fit */
    memmove(Destination + 2, Destination + 1, strlen(Destination + 1) + 1);
    Destination[1] = '/';
    Unpack(Name, Destination, 1, "");

    snprintf(List, sizeof(List), "%s/names.cab", Folder);
    unlink(List);
    CHECK(!rmdir(Folder), "%s is not empty", Folder);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
