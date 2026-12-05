#include <apitest.h>
#include <stdlib.h>

START_TEST(splitpath_s)
{
    static const struct
    {
        const char *Path;
        const char *Drive;
        const char *Directory;
        const char *Name;
        const char *Extension;
    } Cases[] =
    {
        { "C:\\Logs/archive.tar.gz", "C:", "\\Logs/", "archive.tar", ".gz" },
        { "D:readme", "D:", "", "readme", "" },
        { "notes\\draft.", "", "notes\\", "draft", "." },
        { "\\\\server\\share\\", "", "\\\\server\\share\\", "", "" },
    };
    char Drive[_MAX_DRIVE];
    char Directory[_MAX_DIR];
    char Name[_MAX_FNAME];
    char Extension[_MAX_EXT];
    char ExactName[sizeof("archive.tar")];
    unsigned int Index;
    errno_t Result;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Result = _splitpath_s(Cases[Index].Path, Drive, ARRAYSIZE(Drive),
                              Directory, ARRAYSIZE(Directory), Name, ARRAYSIZE(Name),
                              Extension, ARRAYSIZE(Extension));

        ok_int(Result, 0);
        if (Result)
            continue;
        ok_str(Drive, Cases[Index].Drive);
        ok_str(Directory, Cases[Index].Directory);
        ok_str(Name, Cases[Index].Name);
        ok_str(Extension, Cases[Index].Extension);
    }

    Result = _splitpath_s(Cases[0].Path, NULL, 0, NULL, 0,
                          ExactName, ARRAYSIZE(ExactName), NULL, 0);
    ok_int(Result, 0);
    if (!Result)
        ok_str(ExactName, Cases[0].Name);
}
