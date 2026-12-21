/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An AddReg line with FLG_ADDREG_DELVAL for a value the key does not hold leaves the key as it was,
 *              and the hive maker reads no uninitialized memory on the way
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <wdm.h>
#include <hostrt.h>
#include <ctype.h>
#include <limits.h>
#include <string.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#define HBIN 0x1000
#define HIVE_REG_SZ 1

static const char Inf[] =
    "[Version]\n"
    "Signature = \"$Windows NT$\"\n"
    "[AddReg]\n"
    "HKLM,\"SOFTWARE\\HostTest\",\"Present\",0x00000000,\"kept\"\n"
    "HKLM,\"SOFTWARE\\HostTest\",\"Absent\",0x00000004\n"
    "HKLM,\"SOFTWARE\\HostTest\",\"Removed\",0x00000000,\"gone\"\n"
    "HKLM,\"SOFTWARE\\HostTest\",\"Removed\",0x00000004\n";

static unsigned char *Hive;
static size_t HiveSize;

static unsigned U16(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned U32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }

static const unsigned char *Cell(unsigned Offset)
{
    if ((size_t)HBIN + Offset + 4 >= HiveSize)
        HostFail("cell %#x is outside the %zu-byte hive", Offset, HiveSize);
    return Hive + HBIN + Offset + 4;
}

/* A name stored as Latin-1 or as UTF-16LE, compared with an ASCII one without regard to case */
static BOOLEAN SameName(const unsigned char *Name, unsigned Length, BOOLEAN Compressed, const char *Ascii)
{
    unsigned Count = Compressed ? Length : Length / 2, i;

    if (Count != strlen(Ascii))
        return FALSE;
    for (i = 0; i < Count; i++)
    {
        unsigned c = Compressed ? Name[i] : U16(Name + 2 * i);

        if (c > 0x7F || tolower((int)c) != tolower((unsigned char)Ascii[i]))
            return FALSE;
    }
    return TRUE;
}

/* The subkeys an index cell leads to, through lf, lh, li and ri cells */
static const unsigned char *FindSubkey(unsigned IndexOffset, const char *Name)
{
    const unsigned char *Index = Cell(IndexOffset);
    unsigned Count = U16(Index + 2), i;

    for (i = 0; i < Count; i++)
    {
        const unsigned char *Found;

        if (Index[0] == 'l' && (Index[1] == 'f' || Index[1] == 'h' || Index[1] == 'i'))
        {
            const unsigned char *Nk = Cell(U32(Index + 4 + (Index[1] == 'i' ? 4 : 8) * i));

            if (SameName(Nk + 0x4C, U16(Nk + 0x48), (U16(Nk + 2) & 0x20) != 0, Name))
                return Nk;
            continue;
        }
        Found = FindSubkey(U32(Index + 4 + 4 * i), Name);
        if (Found)
            return Found;
    }
    return NULL;
}

/* A value of the key, with its type and data */
static const unsigned char *FindValue(const unsigned char *Nk, const char *Name, unsigned *Type, unsigned *Size)
{
    unsigned Count = U32(Nk + 0x24), i;
    const unsigned char *List;

    if (!Count)
        return NULL;
    List = Cell(U32(Nk + 0x28));
    for (i = 0; i < Count; i++)
    {
        const unsigned char *Vk = Cell(U32(List + 4 * i));

        if (!SameName(Vk + 0x14, U16(Vk + 2), (U16(Vk + 0x10) & 1) != 0, Name))
            continue;
        *Type = U32(Vk + 0x0C);
        *Size = U32(Vk + 4) & 0x7FFFFFFF;
        return *Size <= 4 ? Vk + 8 : Cell(U32(Vk + 8));
    }
    return NULL;
}

static int Run(char *const Argv[])
{
    pid_t Child;
    int Status;

    if (posix_spawn(&Child, Argv[0], NULL, NULL, Argv, environ) != 0)
        HostFail("cannot start %s", Argv[0]);
    if (waitpid(Child, &Status, 0) != Child)
        HostFail("lost %s", Argv[0]);
    return WIFEXITED(Status) ? WEXITSTATUS(Status) : 128 + WTERMSIG(Status);
}

int main(void)
{
    char Work[] = "/tmp/mkhive-delval-XXXXXX", InfPath[PATH_MAX], HivePath[PATH_MAX], Directory[PATH_MAX + 4];
    const unsigned char *Root, *Key, *Data;
    unsigned Type, Size;
    FILE *File;
    int Code;

    HOST_CHECK(mkdtemp(Work) != NULL);
    snprintf(InfPath, sizeof(InfPath), "%s/delval.inf", Work);
    snprintf(HivePath, sizeof(HivePath), "%s/software", Work);
    snprintf(Directory, sizeof(Directory), "-d:%s", Work);
    File = fopen(InfPath, "w");
    HOST_CHECK(File && fputs(Inf, File) >= 0 && fclose(File) == 0);
    {
        char *Argv[] = { VALGRIND_PATH, "-q", "--error-exitcode=99", "--track-origins=yes", MKHIVE_PATH, "-h:SOFTWARE", Directory, InfPath, NULL };

        Code = Run(Argv);
    }
    HOST_CHECK_MSG(Code == 0, "mkhive exited %d", Code);

    File = fopen(HivePath, "rb");
    HOST_CHECK_MSG(File != NULL, "no SOFTWARE hive written");
    if (File)
    {
        fseek(File, 0, SEEK_END);
        HiveSize = (size_t)ftell(File);
        rewind(File);
        Hive = malloc(HiveSize);
        HOST_CHECK(fread(Hive, 1, HiveSize, File) == HiveSize);
        fclose(File);
        Root = Cell(U32(Hive + 0x24));
        Key = U32(Root + 0x14) ? FindSubkey(U32(Root + 0x1C), "HostTest") : NULL;
        HOST_CHECK_MSG(Key != NULL, "key HostTest missing from the hive");
        if (Key)
        {
            Data = FindValue(Key, "Present", &Type, &Size);
            HOST_CHECK_MSG(Data && Type == HIVE_REG_SZ && Size >= 8 && !memcmp(Data, "k\0e\0p\0t\0", 8), "Present is not 'kept'");
            HOST_CHECK_MSG(!FindValue(Key, "Absent", &Type, &Size), "Absent appeared although the INF only deletes it");
            HOST_CHECK_MSG(!FindValue(Key, "Removed", &Type, &Size), "Removed is still there after its FLG_ADDREG_DELVAL line");
        }
        free(Hive);
    }
    unlink(HivePath);
    unlink(InfPath);
    rmdir(Work);
    return HOST_CHECK_DONE();
}
