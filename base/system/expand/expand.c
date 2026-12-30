/*
 * Copyright 1997 Victor Schneider
 * Copyright 2002 Alexandre Julliard
 * Copyright 2007 Hans Leidekker
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#define WIN32_LEAN_AND_MEAN

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <lzexpand.h>
#include <setupapi.h>

static int WINAPIV myprintf(const char* format, ...)
{
    va_list va;
    char        tmp[8192];
    DWORD       w = 0;
    int         len;

    va_start(va, format);
    len = vsnprintf(tmp, sizeof(tmp), format, va);
    if (len > 0)
        WriteFile(GetStdHandle(STD_ERROR_HANDLE), tmp, len, &w, NULL);
    va_end(va);
    return w;
}

static UINT CALLBACK set_outfile( PVOID context, UINT notification, UINT_PTR param1, UINT_PTR param2 )
{
    FILE_IN_CABINET_INFO_A *info = (FILE_IN_CABINET_INFO_A *)param1;
    char buffer[MAX_PATH];
    char* basename;

    switch (notification)
    {
    case SPFILENOTIFY_FILEINCABINET:
    {
        LPSTR outfile = context;
        if (outfile[0] != 0)
        {
            SetLastError( ERROR_NOT_SUPPORTED );
            return FILEOP_ABORT;
        }
        GetFullPathNameA( info->NameInCabinet, sizeof(buffer), buffer, &basename );
        strcpy( outfile, basename );
        return FILEOP_SKIP;
    }
    default: return NO_ERROR;
    }
}

static UINT CALLBACK extract_callback( PVOID context, UINT notification, UINT_PTR param1, UINT_PTR param2 )
{
    FILE_IN_CABINET_INFO_A *info = (FILE_IN_CABINET_INFO_A *)param1;

    switch (notification)
    {
    case SPFILENOTIFY_FILEINCABINET:
    {
        LPCSTR targetname = context;

        strcpy( info->FullTargetName, targetname );
        return FILEOP_DOIT;
    }
    default: return NO_ERROR;
    }
}

static BOOL option_equal(LPCSTR str1, LPCSTR str2)
{
    if (str1[0] != '/' && str1[0] != '-')
        return FALSE;
    return !lstrcmpiA( str1 + 1, str2 );
}

/* Case-insensitive match of a cabinet member name against a -F: pattern with '*' and '?' */
static BOOL match_pattern( LPCSTR name, LPCSTR pattern )
{
    if (!*pattern)
        return !*name;
    if (*pattern == '*')
    {
        do
        {
            if (match_pattern( name, pattern + 1 ))
                return TRUE;
        } while (*name++);
        return FALSE;
    }
    if (!*name)
        return FALSE;
    if (*pattern != '?' && toupper( (unsigned char)*pattern ) != toupper( (unsigned char)*name ))
        return FALSE;
    return match_pattern( name + 1, pattern + 1 );
}

struct extract_files
{
    LPCSTR pattern;     /* -F: files */
    LPCSTR destination; /* folder; NULL only lists them (-D) */
    BOOL flat;          /* -I: ignore the cabinet's folders */
    UINT count;
};

static void create_parents( LPSTR path )
{
    char *slash;

    for (slash = strchr( path + 3, '\\' ); slash; slash = strchr( slash + 1, '\\' ))
    {
        *slash = 0;
        CreateDirectoryA( path, NULL );
        *slash = '\\';
    }
}

static UINT CALLBACK extract_files_callback( PVOID context, UINT notification, UINT_PTR param1, UINT_PTR param2 )
{
    FILE_IN_CABINET_INFO_A *info = (FILE_IN_CABINET_INFO_A *)param1;
    struct extract_files *files = context;
    LPCSTR name, base;

    if (notification != SPFILENOTIFY_FILEINCABINET)
        return NO_ERROR;
    name = info->NameInCabinet;
    base = strrchr( name, '\\' ) ? strrchr( name, '\\' ) + 1 : name;
    if (!match_pattern( base, files->pattern ) && !match_pattern( name, files->pattern ))
        return FILEOP_SKIP;
    files->count++;
    if (!files->destination)
    {
        printf( "%s\n", name );
        return FILEOP_SKIP;
    }
    if (_snprintf( info->FullTargetName, MAX_PATH, "%s\\%s", files->destination, files->flat ? base : name ) < 0)
        return FILEOP_SKIP;
    create_parents( info->FullTargetName );
    return FILEOP_DOIT;
}

/* expand -D source.cab [-F:files] and expand source.cab -F:files destination [-I] */
/* TODO: wildcard source names (expand *.dl_ destination) and -R over several files */
static int expand_cabinet_files( int argc, char *argv[] )
{
    struct extract_files files = { "*", NULL, FALSE, 0 };
    char source[MAX_PATH], destination[MAX_PATH];
    LPCSTR positional[2] = { NULL, NULL };
    BOOL list = FALSE;
    int i, count = 0;

    for (i = 1; i < argc; i++)
    {
        if (option_equal( argv[i], "D" ))
            list = TRUE;
        else if (option_equal( argv[i], "I" ))
            files.flat = TRUE;
        else if (option_equal( argv[i], "R" ))
            continue;
        else if ((argv[i][0] == '/' || argv[i][0] == '-') && (argv[i][1] == 'F' || argv[i][1] == 'f') &&
                 argv[i][2] == ':')
            files.pattern = argv[i] + 3;
        else if (count < 2)
            positional[count++] = argv[i];
    }
    if (!positional[0] || (!list && !positional[1]))
    {
        myprintf( "%s: a cabinet and %s are needed\n", argv[0], list ? "-D" : "a destination folder" );
        return 1;
    }
    GetFullPathNameA( positional[0], sizeof(source), source, NULL );
    if (!list)
    {
        GetFullPathNameA( positional[1], sizeof(destination), destination, NULL );
        CreateDirectoryA( destination, NULL );
        files.destination = destination;
    }
    if (!SetupIterateCabinetA( source, 0, extract_files_callback, &files ))
    {
        myprintf( "%s: can't open cabinet %s\n", argv[0], source );
        return 1;
    }
    if (!list)
        printf( "%u file(s) expanded\n", files.count );
    return 0;
}

static BOOL has_files_option( int argc, char *argv[] )
{
    int i;

    for (i = 1; i < argc; i++)
    {
        if (option_equal( argv[i], "D" ) ||
            ((argv[i][0] == '/' || argv[i][0] == '-') && (argv[i][1] == 'F' || argv[i][1] == 'f') && argv[i][2] == ':'))
            return TRUE;
    }
    return FALSE;
}

int __cdecl main(int argc, char *argv[])
{
    int ret = 0;
    char infile[MAX_PATH], outfile[MAX_PATH], actual_name[MAX_PATH];
    char outfile_basename[MAX_PATH], *basename_index;
    UINT comp;

    if (argc < 3)
    {
        myprintf( "Usage:\n" );
        myprintf( "\t%s infile outfile\n", argv[0] );
        myprintf( "\t%s /r infile\n", argv[0] );
        myprintf( "\t%s -D source.cab [-F:files]\n", argv[0] );
        myprintf( "\t%s source.cab -F:files destination [-I]\n", argv[0] );
        return 1;
    }

    if (has_files_option( argc, argv ))
        return expand_cabinet_files( argc, argv );

    if (argc == 3 && (option_equal(argv[1], "R") || option_equal(argv[1], "r")))
        GetFullPathNameA( argv[2], sizeof(infile), infile, NULL );
    else
        GetFullPathNameA( argv[1], sizeof(infile), infile, NULL );

    if (!SetupGetFileCompressionInfoExA( infile, actual_name, sizeof(actual_name), NULL, NULL, NULL, &comp ))
    {
        myprintf( "%s: can't open input file %s\n", argv[0], infile );
        return 1;
    }

    if (argc == 3 && (option_equal(argv[1], "R") || option_equal(argv[1], "r")))
    {
        switch (comp)
        {
        case FILE_COMPRESSION_MSZIP:
            outfile_basename[0] = 0;
            if (!SetupIterateCabinetA( infile, 0, set_outfile, outfile_basename ))
            {
                myprintf( "%s: can't determine original name\n", argv[0] );
                return 1;
            }
            GetFullPathNameA( infile, sizeof(outfile), outfile, &basename_index );
            *basename_index = 0;
            strcat( outfile, outfile_basename );
            break;
        case FILE_COMPRESSION_WINLZA:
            GetExpandedNameA( infile, outfile_basename );
            break;
        default:
            myprintf( "%s: can't determine original\n", argv[0] );
            return 1;
        }
    }
    else
        GetFullPathNameA( argv[2], sizeof(outfile), outfile, NULL );

    if (!lstrcmpiA( infile, outfile ))
    {
        myprintf( "%s: can't expand file to itself\n", argv[0] );
        return 1;
    }

    switch (comp)
    {
    case FILE_COMPRESSION_MSZIP:
        if (!SetupIterateCabinetA( infile, 0, extract_callback, outfile ))
        {
            myprintf( "%s: cabinet extraction failed\n", argv[0] );
            return 1;
        }
        break;
    case FILE_COMPRESSION_WINLZA:
    {
        INT hin, hout;
        OFSTRUCT ofin, ofout;
        LONG error;

        if ((hin = LZOpenFileA( infile, &ofin, OF_READ )) < 0)
        {
            myprintf( "%s: can't open input file %s\n", argv[0], infile );
            return 1;
        }
        if ((hout = LZOpenFileA( outfile, &ofout, OF_CREATE | OF_WRITE )) < 0)
        {
            LZClose( hin );
            myprintf( "%s: can't open output file %s\n", argv[0], outfile );
            return 1;
        }
        error = LZCopy( hin, hout );

        LZClose( hin );
        LZClose( hout );

        if (error < 0)
        {
            myprintf( "%s: LZCopy failed, error is %d\n", argv[0], error );
            return 1;
        }
        break;
    }
    default:
        if (!CopyFileA( infile, outfile, FALSE ))
        {
            myprintf( "%s: CopyFileA failed\n", argv[0] );
            return 1;
        }
        break;
    }
    return ret;
}
