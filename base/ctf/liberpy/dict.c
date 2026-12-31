/*
 * PROJECT:     LiberNT Simplified Chinese Pinyin TIP
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Shared memory-mapped binary Pinyin dictionary and syllable/phrase engine
 * COPYRIGHT:   Copyright 2026 Chenghao Liu <linkmecry@gmail.com>
 *              Copyright 2026 LiberNT
 */

#include "liberpy.h"
#include <string.h>

typedef struct _LIBERPY_DICT_HEADER
{
    UINT32 Magic;
    UINT32 Version;
    UINT32 EntryCount;
    UINT32 EntriesOffset;
    UINT32 KeyPoolOffset;
    UINT32 KeyPoolSize;
    UINT32 ValPoolOffset;
    UINT32 ValPoolSize;
} LIBERPY_DICT_HEADER;

typedef struct _LIBERPY_DICT_ENTRY
{
    UINT32 KeyOffset;
    UINT32 ValOffset;
    UINT16 KeyLen;
    UINT16 ValWchars;
} LIBERPY_DICT_ENTRY;

C_ASSERT(sizeof(LIBERPY_DICT_HEADER) == 32);
C_ASSERT(sizeof(LIBERPY_DICT_ENTRY) == 12);

typedef struct _LIBERPY_DICT_VIEW
{
    BOOL                      bBuiltin;
    UINT32                    EntryCount;
    const LIBERPY_DICT_ENTRY *pEntries;
    const CHAR               *pKeyPool;
    SIZE_T                    cbKeyPool;
    const BYTE               *pValPool;
    SIZE_T                    cbValPool;
} LIBERPY_DICT_VIEW;

typedef struct _LIBERPY_DICT_STATE
{
    CRITICAL_SECTION    Lock;
    BOOL                bLockInit;
    BOOL                bLoaded;
    BOOL                bPendingUnload;
    UINT                uUsers;
    UINT                uActiveQueries;
    LIBERPY_DICT_STATUS Status;
    HANDLE              hFile;
    HANDLE              hMapping;
    const BYTE         *pBase;
    SIZE_T              cbSize;
    LIBERPY_DICT_VIEW   View;
} LIBERPY_DICT_STATE;

static LIBERPY_DICT_STATE g_Dict;

static const struct
{
    PCSTR Key;
    PCWSTR Words;
} BuiltinWords[] =
{
    { "an", L"安\t按" },
    { "guo", L"国\t过\t果" },
    { "hao", L"好\t号\t浩" },
    { "jishiben", L"记事本" },
    { "nh", L"你好" },
    { "ni", L"你\t呢\t拟\t泥\t妮\t逆\t尼\t倪\t腻\t匿\t霓\t昵" },
    { "nihao", L"你好" },
    { "pin", L"拼\t品" },
    { "pinyin", L"拼音" },
    { "shi", L"是\t时\t事\t市\t十\t世" },
    { "shijie", L"世界" },
    { "shurufa", L"输入法" },
    { "srf", L"输入法" },
    { "wen", L"文\t问\t闻" },
    { "wo", L"我" },
    { "xi", L"西\t系" },
    { "xian", L"先\t现" },
    { "yin", L"音\t因" },
    { "zg", L"中国" },
    { "zhong", L"中\t种\t重" },
    { "zhongguo", L"中国" },
    { "zhongwen", L"中文" },
    { "zw", L"中文" }
};

static const PCSTR g_Syllables[] =
{
    "a", "ai", "an", "ang", "ao",
    "ba", "bai", "ban", "bang", "bao", "bei", "ben", "beng", "bi", "bian", "biao", "bie", "bin",
    "bing", "bo", "bu",
    "ca", "cai", "can", "cang", "cao", "ce", "cen", "ceng", "cha", "chai", "chan", "chang", "chao",
    "che", "chen", "cheng", "chi", "chong", "chou", "chu", "chua", "chuai", "chuan", "chuang",
    "chui", "chun", "chuo", "ci", "cong", "cou", "cu", "cuan", "cui", "cun", "cuo",
    "da", "dai", "dan", "dang", "dao", "de", "dei", "den", "deng", "di", "dia", "dian", "diao",
    "die", "ding", "diu", "dong", "dou", "du", "duan", "dui", "dun", "duo",
    "e", "ei", "en", "eng", "er",
    "fa", "fan", "fang", "fei", "fen", "feng", "fiao", "fo", "fou", "fu",
    "ga", "gai", "gan", "gang", "gao", "ge", "gei", "gen", "geng", "gong", "gou", "gu", "gua",
    "guai", "guan", "guang", "gui", "gun", "guo",
    "ha", "hai", "han", "hang", "hao", "he", "hei", "hen", "heng", "hong", "hou", "hu", "hua",
    "huai", "huan", "huang", "hui", "hun", "huo",
    "ji", "jia", "jian", "jiang", "jiao", "jie", "jin", "jing", "jiong", "jiu", "ju", "juan",
    "jue", "jun",
    "ka", "kai", "kan", "kang", "kao", "ke", "kei", "ken", "keng", "kong", "kou", "ku", "kua",
    "kuai", "kuan", "kuang", "kui", "kun", "kuo",
    "la", "lai", "lan", "lang", "lao", "le", "lei", "leng", "li", "lia", "lian", "liang", "liao",
    "lie", "lin", "ling", "liu", "lo", "long", "lou", "lu", "luan", "lue", "lun", "luo", "lv",
    "lve",
    "ma", "mai", "man", "mang", "mao", "me", "mei", "men", "meng", "mi", "mian", "miao", "mie",
    "min", "ming", "miu", "mo", "mou", "mu",
    "na", "nai", "nan", "nang", "nao", "ne", "nei", "nen", "neng", "ni", "nian", "niang", "niao",
    "nie", "nin", "ning", "niu", "nong", "nou", "nu", "nuan", "nue", "nun", "nuo", "nv", "nve",
    "o", "ou",
    "pa", "pai", "pan", "pang", "pao", "pei", "pen", "peng", "pi", "pian", "piao", "pie", "pin",
    "ping", "po", "pou", "pu",
    "qi", "qia", "qian", "qiang", "qiao", "qie", "qin", "qing", "qiong", "qiu", "qu", "quan",
    "que", "qun",
    "ran", "rang", "rao", "re", "ren", "reng", "ri", "rong", "rou", "ru", "rua", "ruan", "rui",
    "run", "ruo",
    "sa", "sai", "san", "sang", "sao", "se", "sen", "seng", "sha", "shai", "shan", "shang", "shao",
    "she", "shei", "shen", "sheng", "shi", "shou", "shu", "shua", "shuai", "shuan", "shuang",
    "shui", "shun", "shuo", "si", "song", "sou", "su", "suan", "sui", "sun", "suo",
    "ta", "tai", "tan", "tang", "tao", "te", "tei", "teng", "ti", "tian", "tiao", "tie", "ting",
    "tong", "tou", "tu", "tuan", "tui", "tun", "tuo",
    "wa", "wai", "wan", "wang", "wei", "wen", "weng", "wo", "wu",
    "xi", "xia", "xian", "xiang", "xiao", "xie", "xin", "xing", "xiong", "xiu", "xu", "xuan",
    "xue", "xun",
    "ya", "yan", "yang", "yao", "ye", "yi", "yin", "ying", "yo", "yong", "you", "yu", "yuan",
    "yue", "yun",
    "za", "zai", "zan", "zang", "zao", "ze", "zei", "zen", "zeng", "zha", "zhai", "zhan", "zhang",
    "zhao", "zhe", "zhei", "zhen", "zheng", "zhi", "zhong", "zhou", "zhu", "zhua", "zhuai",
    "zhuan", "zhuang", "zhui", "zhun", "zhuo", "zi", "zong", "zou", "zu", "zuan", "zui", "zun",
    "zuo",
};

static
BOOL
IsValidSyllable(
    _In_reads_(uLen) PCSTR psz,
    _In_ UINT uLen)
{
    INT lo = 0;
    INT hi = (INT)_countof(g_Syllables) - 1;

    if (uLen == 0 || uLen > 6)
        return FALSE;

    while (lo <= hi)
    {
        INT mid = lo + ((hi - lo) >> 1);
        PCSTR s = g_Syllables[mid];
        INT cmp = strncmp(psz, s, uLen);
        if (cmp == 0)
        {
            if (strlen(s) == uLen)
                return TRUE;
            hi = mid - 1;
        }
        else if (cmp < 0)
        {
            hi = mid - 1;
        }
        else
        {
            lo = mid + 1;
        }
    }
    return FALSE;
}

static
BOOL
IsSyllablePrefix(
    _In_reads_(uLen) PCSTR psz,
    _In_ UINT uLen)
{
    INT lo = 0;
    INT hi = (INT)_countof(g_Syllables) - 1;

    if (uLen == 0 || uLen > 6)
        return FALSE;

    while (lo <= hi)
    {
        INT mid = lo + ((hi - lo) >> 1);
        PCSTR s = g_Syllables[mid];
        INT cmp = strncmp(psz, s, uLen);
        if (cmp == 0)
            return TRUE;
        if (cmp < 0)
            hi = mid - 1;
        else
            lo = mid + 1;
    }
    return FALSE;
}

static
VOID
DictUnloadUnlocked(VOID)
{
    if (g_Dict.pBase)
    {
        UnmapViewOfFile(g_Dict.pBase);
        g_Dict.pBase = NULL;
    }
    if (g_Dict.hMapping)
    {
        CloseHandle(g_Dict.hMapping);
        g_Dict.hMapping = NULL;
    }
    if (g_Dict.hFile != INVALID_HANDLE_VALUE)
    {
        CloseHandle(g_Dict.hFile);
        g_Dict.hFile = INVALID_HANDLE_VALUE;
    }
    g_Dict.bLoaded = FALSE;
    g_Dict.bPendingUnload = FALSE;
    g_Dict.cbSize = 0;
    ZeroMemory(&g_Dict.View, sizeof(g_Dict.View));
}

VOID
LiberPyDictInit(VOID)
{
    ZeroMemory(&g_Dict, sizeof(g_Dict));
    g_Dict.hFile = INVALID_HANDLE_VALUE;
    g_Dict.Status = LIBERPY_DICT_STATUS_UNLOADED;
    InitializeCriticalSection(&g_Dict.Lock);
    g_Dict.bLockInit = TRUE;
}

VOID
LiberPyDictShutdown(VOID)
{
    if (!g_Dict.bLockInit)
        return;

    EnterCriticalSection(&g_Dict.Lock);
    g_Dict.uUsers = 0;
    g_Dict.uActiveQueries = 0;
    DictUnloadUnlocked();
    g_Dict.Status = LIBERPY_DICT_STATUS_UNLOADED;
    LeaveCriticalSection(&g_Dict.Lock);

    DeleteCriticalSection(&g_Dict.Lock);
    g_Dict.bLockInit = FALSE;
}

BOOL
LiberPyDictAcquire(VOID)
{
    if (!g_Dict.bLockInit)
        return FALSE;

    EnterCriticalSection(&g_Dict.Lock);
    if (g_Dict.uUsers == MAXUINT)
    {
        LeaveCriticalSection(&g_Dict.Lock);
        return FALSE;
    }
    ++g_Dict.uUsers;
    g_Dict.bPendingUnload = FALSE;
    LeaveCriticalSection(&g_Dict.Lock);
    return TRUE;
}

VOID
LiberPyDictRelease(VOID)
{
    if (!g_Dict.bLockInit)
        return;

    EnterCriticalSection(&g_Dict.Lock);
    if (g_Dict.uUsers > 0)
        --g_Dict.uUsers;
    if (g_Dict.uUsers == 0)
    {
        if (g_Dict.uActiveQueries == 0)
        {
            DictUnloadUnlocked();
            g_Dict.Status = LIBERPY_DICT_STATUS_UNLOADED;
        }
        else
        {
            g_Dict.bPendingUnload = TRUE;
        }
    }
    LeaveCriticalSection(&g_Dict.Lock);
}

LIBERPY_DICT_STATUS
LiberPyDictGetLastStatus(VOID)
{
    LIBERPY_DICT_STATUS Status;

    if (!g_Dict.bLockInit)
        return LIBERPY_DICT_STATUS_UNLOADED;

    EnterCriticalSection(&g_Dict.Lock);
    Status = g_Dict.Status;
    LeaveCriticalSection(&g_Dict.Lock);
    return Status;
}

static
BOOL
DictValidateHeader(
    _In_reads_bytes_(cbSize) const BYTE *pBase,
    _In_ SIZE_T cbSize,
    _Out_ LIBERPY_DICT_VIEW *pView)
{
    const LIBERPY_DICT_HEADER *pHdr;
    SIZE_T cbEntries;

    ZeroMemory(pView, sizeof(*pView));

    if (!pBase || cbSize < sizeof(LIBERPY_DICT_HEADER))
        return FALSE;

    pHdr = (const LIBERPY_DICT_HEADER *)pBase;
    if (pHdr->Magic != LIBERPY_DICT_MAGIC || pHdr->Version != LIBERPY_DICT_VERSION)
        return FALSE;

    if (pHdr->EntriesOffset < sizeof(LIBERPY_DICT_HEADER) ||
        pHdr->EntriesOffset > cbSize ||
        (pHdr->EntriesOffset & 3u) != 0)
    {
        return FALSE;
    }

    if (pHdr->EntryCount == 0 ||
        pHdr->EntryCount > (cbSize - pHdr->EntriesOffset) / sizeof(LIBERPY_DICT_ENTRY))
    {
        return FALSE;
    }

    cbEntries = (SIZE_T)pHdr->EntryCount * sizeof(LIBERPY_DICT_ENTRY);
    if ((SIZE_T)pHdr->KeyPoolOffset < (SIZE_T)pHdr->EntriesOffset + cbEntries ||
        pHdr->KeyPoolOffset > cbSize ||
        pHdr->KeyPoolSize == 0 ||
        pHdr->KeyPoolSize > cbSize - pHdr->KeyPoolOffset)
    {
        return FALSE;
    }

    if ((SIZE_T)pHdr->ValPoolOffset < (SIZE_T)pHdr->KeyPoolOffset + pHdr->KeyPoolSize ||
        pHdr->ValPoolOffset > cbSize ||
        pHdr->ValPoolSize == 0 ||
        ((pHdr->ValPoolOffset | pHdr->ValPoolSize) & 1u) != 0 ||
        pHdr->ValPoolSize > cbSize - pHdr->ValPoolOffset)
    {
        return FALSE;
    }

    pView->bBuiltin = FALSE;
    pView->EntryCount = pHdr->EntryCount;
    pView->pEntries = (const LIBERPY_DICT_ENTRY *)(pBase + pHdr->EntriesOffset);
    pView->pKeyPool = (const CHAR *)(pBase + pHdr->KeyPoolOffset);
    pView->cbKeyPool = pHdr->KeyPoolSize;
    pView->pValPool = pBase + pHdr->ValPoolOffset;
    pView->cbValPool = pHdr->ValPoolSize;
    return TRUE;
}

static
BOOL
DictEnsureLoadedUnlocked(VOID)
{
    static const WCHAR szDictSuffix[] = L"\\liberpy.dat";
    static const WCHAR szSysnativeDictSuffix[] = L"\\Sysnative\\liberpy.dat";
    WCHAR szPath[MAX_PATH];
    LARGE_INTEGER liSize;
    LIBERPY_DICT_VIEW View;
    UINT uLen;
    DWORD dwError = ERROR_SUCCESS;

    if (g_Dict.bLoaded)
        return TRUE;

    uLen = GetSystemDirectoryW(szPath, _countof(szPath));
    if (uLen == 0 || uLen > _countof(szPath) - _countof(szDictSuffix))
    {
        g_Dict.Status = LIBERPY_DICT_STATUS_IO_ERROR;
        return FALSE;
    }

    if (FAILED(StringCchCatW(szPath, _countof(szPath), szDictSuffix)))
    {
        g_Dict.Status = LIBERPY_DICT_STATUS_IO_ERROR;
        return FALSE;
    }

    g_Dict.hFile = CreateFileW(szPath, GENERIC_READ, FILE_SHARE_READ, NULL,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_Dict.hFile == INVALID_HANDLE_VALUE)
    {
        dwError = GetLastError();
        if (dwError == ERROR_FILE_NOT_FOUND || dwError == ERROR_PATH_NOT_FOUND)
        {
            BOOL bWow64 = FALSE;
            if (IsWow64Process(GetCurrentProcess(), &bWow64) && bWow64)
            {
                uLen = GetSystemWindowsDirectoryW(szPath, _countof(szPath));
                if (uLen == 0 || uLen > _countof(szPath) - _countof(szSysnativeDictSuffix) ||
                    FAILED(StringCchCatW(szPath, _countof(szPath), szSysnativeDictSuffix)))
                {
                    g_Dict.Status = LIBERPY_DICT_STATUS_IO_ERROR;
                    return FALSE;
                }

                g_Dict.hFile = CreateFileW(szPath, GENERIC_READ, FILE_SHARE_READ, NULL,
                                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
                if (g_Dict.hFile == INVALID_HANDLE_VALUE)
                    dwError = GetLastError();
            }
        }
    }

    if (g_Dict.hFile == INVALID_HANDLE_VALUE)
    {
        if (dwError == ERROR_FILE_NOT_FOUND || dwError == ERROR_PATH_NOT_FOUND)
        {
            ZeroMemory(&g_Dict.View, sizeof(g_Dict.View));
            g_Dict.View.bBuiltin = TRUE;
            g_Dict.View.EntryCount = _countof(BuiltinWords);
            g_Dict.bLoaded = TRUE;
            g_Dict.Status = LIBERPY_DICT_STATUS_BUILTIN;
            return TRUE;
        }

        g_Dict.Status = (dwError == ERROR_ACCESS_DENIED || dwError == ERROR_SHARING_VIOLATION)
                            ? LIBERPY_DICT_STATUS_ACCESS_DENIED
                            : LIBERPY_DICT_STATUS_IO_ERROR;
        return FALSE;
    }

    if (!GetFileSizeEx(g_Dict.hFile, &liSize))
    {
        g_Dict.Status = LIBERPY_DICT_STATUS_IO_ERROR;
        goto Fail;
    }

    if (liSize.QuadPart < (LONGLONG)sizeof(LIBERPY_DICT_HEADER) ||
        liSize.QuadPart > (LONGLONG)(64 * 1024 * 1024))
    {
        g_Dict.Status = LIBERPY_DICT_STATUS_CORRUPT;
        goto Fail;
    }

    g_Dict.hMapping = CreateFileMappingW(g_Dict.hFile, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!g_Dict.hMapping)
    {
        g_Dict.Status = LIBERPY_DICT_STATUS_IO_ERROR;
        goto Fail;
    }

    g_Dict.pBase = (const BYTE *)MapViewOfFile(g_Dict.hMapping, FILE_MAP_READ, 0, 0, 0);
    if (!g_Dict.pBase)
    {
        g_Dict.Status = LIBERPY_DICT_STATUS_IO_ERROR;
        goto Fail;
    }

    g_Dict.cbSize = (SIZE_T)liSize.QuadPart;
    if (!DictValidateHeader(g_Dict.pBase, g_Dict.cbSize, &View))
    {
        g_Dict.Status = LIBERPY_DICT_STATUS_CORRUPT;
        goto Fail;
    }

    g_Dict.View = View;
    g_Dict.bLoaded = TRUE;
    g_Dict.Status = LIBERPY_DICT_STATUS_FILE;
    return TRUE;

Fail:
    DictUnloadUnlocked();
    return FALSE;
}

BOOL
LiberPyDictEnsureLoaded(VOID)
{
    BOOL bOk;

    if (!g_Dict.bLockInit)
        return FALSE;

    EnterCriticalSection(&g_Dict.Lock);
    bOk = DictEnsureLoadedUnlocked();
    LeaveCriticalSection(&g_Dict.Lock);
    return bOk;
}

static
BOOL
DictGetEntryKey(
    _In_ const LIBERPY_DICT_VIEW *pView,
    _In_ UINT32 uIndex,
    _Out_ PCSTR *ppszKey,
    _Out_ PUINT puKeyLen)
{
    const LIBERPY_DICT_ENTRY *pEnt;
    const CHAR *psz;

    *ppszKey = NULL;
    *puKeyLen = 0;

    if (uIndex >= pView->EntryCount)
        return FALSE;

    if (pView->bBuiltin)
    {
        *ppszKey = BuiltinWords[uIndex].Key;
        *puKeyLen = (UINT)strlen(*ppszKey);
        return TRUE;
    }

    pEnt = &pView->pEntries[uIndex];
    if (pEnt->KeyLen == 0 ||
        pEnt->KeyOffset >= pView->cbKeyPool ||
        (SIZE_T)pEnt->KeyLen >= pView->cbKeyPool - pEnt->KeyOffset)
    {
        return FALSE;
    }

    psz = pView->pKeyPool + pEnt->KeyOffset;
    if (psz[pEnt->KeyLen] != ANSI_NULL || memchr(psz, ANSI_NULL, pEnt->KeyLen))
        return FALSE;

    *ppszKey = psz;
    *puKeyLen = pEnt->KeyLen;
    return TRUE;
}

static
BOOL
DictGetEntryVal(
    _In_ const LIBERPY_DICT_VIEW *pView,
    _In_ UINT32 uIndex,
    _Out_ PCWSTR *ppszVal,
    _Out_ PUINT puValWchars)
{
    const LIBERPY_DICT_ENTRY *pEnt;
    SIZE_T cbRemaining;
    SIZE_T cbBytes;
    UINT i;
    const WCHAR *pwsz;

    *ppszVal = NULL;
    *puValWchars = 0;

    if (uIndex >= pView->EntryCount)
        return FALSE;

    if (pView->bBuiltin)
    {
        *ppszVal = BuiltinWords[uIndex].Words;
        *puValWchars = (UINT)wcslen(*ppszVal);
        return TRUE;
    }

    pEnt = &pView->pEntries[uIndex];
    if (pEnt->ValWchars == 0 ||
        (pEnt->ValOffset & 1u) != 0 ||
        pEnt->ValOffset >= pView->cbValPool)
    {
        return FALSE;
    }

    cbRemaining = pView->cbValPool - pEnt->ValOffset;
    cbBytes = (SIZE_T)pEnt->ValWchars * sizeof(WCHAR);
    if (cbBytes > cbRemaining || cbRemaining - cbBytes < sizeof(WCHAR))
        return FALSE;

    pwsz = (const WCHAR *)(pView->pValPool + pEnt->ValOffset);
    if (pwsz[pEnt->ValWchars] != UNICODE_NULL)
        return FALSE;
    for (i = 0; i < pEnt->ValWchars; ++i)
    {
        if (pwsz[i] == UNICODE_NULL)
            return FALSE;
    }

    *ppszVal = pwsz;
    *puValWchars = pEnt->ValWchars;
    return TRUE;
}

static
UINT32
DictLowerBound(
    _In_ const LIBERPY_DICT_VIEW *pView,
    _In_reads_(uKeyLen) PCSTR pszKey,
    _In_ UINT uKeyLen)
{
    UINT32 lo = 0;
    UINT32 hi = pView->EntryCount;

    while (lo < hi)
    {
        UINT32 mid = lo + ((hi - lo) >> 1);
        PCSTR pszMid;
        UINT uMidLen;
        INT cmp;

        if (!DictGetEntryKey(pView, mid, &pszMid, &uMidLen))
        {
            lo = mid + 1;
            continue;
        }

        cmp = strncmp(pszMid, pszKey, uKeyLen);
        if (cmp < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

static
BOOL
DictFindExact(
    _In_ const LIBERPY_DICT_VIEW *pView,
    _In_reads_(uKeyLen) PCSTR pszKey,
    _In_ UINT uKeyLen,
    _Out_ PUINT32 puIndex)
{
    UINT32 idx;
    PCSTR pszFound;
    UINT uFoundLen;

    *puIndex = 0;
    if (uKeyLen == 0)
        return FALSE;

    idx = DictLowerBound(pView, pszKey, uKeyLen);
    if (idx >= pView->EntryCount)
        return FALSE;

    if (!DictGetEntryKey(pView, idx, &pszFound, &uFoundLen))
        return FALSE;

    if (uFoundLen == uKeyLen && memcmp(pszFound, pszKey, uKeyLen) == 0)
    {
        *puIndex = idx;
        return TRUE;
    }
    return FALSE;
}

static
VOID
AddCandidateUnique(
    _Inout_updates_(uMaxCands) LIBERPY_CANDIDATE *pCands,
    _In_ UINT uMaxCands,
    _Inout_ PUINT puCount,
    _In_reads_(uWordLen) PCWSTR pwszWord,
    _In_ UINT uWordLen,
    _In_ UINT uConsumed)
{
    UINT i;

    if (!pwszWord || uWordLen == 0 || uWordLen >= LIBERPY_MAX_CAND_LEN)
        return;

    if (*puCount >= uMaxCands)
        return;

    for (i = 0; i < *puCount; ++i)
    {
        if (wcsncmp(pCands[i].szText, pwszWord, uWordLen) == 0 &&
            pCands[i].szText[uWordLen] == UNICODE_NULL)
        {
            return;
        }
    }

    CopyMemory(pCands[*puCount].szText, pwszWord, uWordLen * sizeof(WCHAR));
    pCands[*puCount].szText[uWordLen] = UNICODE_NULL;
    pCands[*puCount].uConsumed = uConsumed;
    (*puCount)++;
}

static
VOID
AppendEntryCandidates(
    _In_ const LIBERPY_DICT_VIEW *pView,
    _In_ UINT32 uIndex,
    _In_ UINT uConsumed,
    _In_ UINT uMaxFromEntry,
    _Inout_updates_(uMaxCands) LIBERPY_CANDIDATE *pCands,
    _In_ UINT uMaxCands,
    _Inout_ PUINT puCount)
{
    PCWSTR pwszVal;
    UINT uValLen;
    UINT pos = 0;
    UINT added = 0;

    if (!DictGetEntryVal(pView, uIndex, &pwszVal, &uValLen))
        return;

    while (pos < uValLen && *puCount < uMaxCands && added < uMaxFromEntry)
    {
        UINT start = pos;
        while (pos < uValLen && pwszVal[pos] != L'\t')
            ++pos;

        if (pos > start)
        {
            UINT before = *puCount;
            AddCandidateUnique(pCands, uMaxCands, puCount, pwszVal + start, pos - start, uConsumed);
            if (*puCount > before)
                ++added;
        }

        if (pos < uValLen && pwszVal[pos] == L'\t')
            ++pos;
    }
}

static
BOOL
GetFirstWordOfEntry(
    _In_ const LIBERPY_DICT_VIEW *pView,
    _In_ UINT32 uIndex,
    _Out_writes_(cchBuf) PWSTR pwszBuf,
    _In_ UINT cchBuf,
    _Out_ PUINT puLen)
{
    PCWSTR pwszVal;
    UINT uValLen;
    UINT len = 0;

    *puLen = 0;
    if (cchBuf > 0)
        pwszBuf[0] = UNICODE_NULL;

    if (!DictGetEntryVal(pView, uIndex, &pwszVal, &uValLen))
        return FALSE;

    while (len < uValLen && pwszVal[len] != L'\t')
        ++len;

    if (len == 0 || len >= cchBuf)
        return FALSE;

    CopyMemory(pwszBuf, pwszVal, len * sizeof(WCHAR));
    pwszBuf[len] = UNICODE_NULL;
    *puLen = len;
    return TRUE;
}

static
UINT
SegmentPinyin(
    _In_z_ PCSTR pszCompact,
    _In_ const BOOL *Boundaries,
    _Out_writes_(uMaxSegs) UINT *pSegStarts,
    _Out_writes_(uMaxSegs) UINT *pSegLens,
    _In_ UINT uMaxSegs)
{
    UINT uLen = (UINT)strlen(pszCompact);
    UINT pos = 0;
    UINT nSegs = 0;

    while (pos < uLen && nSegs < uMaxSegs)
    {
        UINT best = 0;
        UINT tryLen;
        UINT maxTry = (uLen - pos < 6) ? (uLen - pos) : 6;

        for (tryLen = 1; tryLen < maxTry; ++tryLen)
        {
            if (Boundaries[pos + tryLen])
            {
                maxTry = tryLen;
                break;
            }
        }

        for (tryLen = maxTry; tryLen >= 1; --tryLen)
        {
            if (IsValidSyllable(pszCompact + pos, tryLen))
            {
                UINT rem = uLen - (pos + tryLen);
                if (rem == 0 || IsSyllablePrefix(pszCompact + pos + tryLen, 1))
                {
                    best = tryLen;
                    break;
                }
                if (best == 0)
                    best = tryLen;
            }
        }

        if (best == 0)
        {
            for (tryLen = maxTry; tryLen >= 1; --tryLen)
            {
                if (IsSyllablePrefix(pszCompact + pos, tryLen))
                {
                    best = tryLen;
                    break;
                }
            }
            if (best == 0)
                best = 1;
        }

        pSegStarts[nSegs] = pos;
        pSegLens[nSegs] = best;
        ++nSegs;
        pos += best;
    }

    return nSegs;
}

static
BOOL
ComposeGreedySentence(
    _In_ const LIBERPY_DICT_VIEW *pView,
    _In_z_ PCSTR pszCompact,
    _In_reads_(nSegs) const UINT *pSegStarts,
    _In_reads_(nSegs) const UINT *pSegLens,
    _In_ UINT nSegs,
    _Out_writes_(cchOut) PWSTR pwszOut,
    _In_ UINT cchOut)
{
    UINT seg = 0;
    UINT outLen = 0;
    UINT pieces = 0;

    if (cchOut == 0)
        return FALSE;
    pwszOut[0] = UNICODE_NULL;

    while (seg < nSegs)
    {
        UINT matchedEnd = seg;
        UINT32 matchedIdx = 0;
        BOOL bFound = FALSE;
        UINT endSeg;
        UINT maxSpan = (nSegs - seg < 6) ? (nSegs - seg) : 6;

        for (endSeg = seg + maxSpan; endSeg > seg; --endSeg)
        {
            UINT startPos = pSegStarts[seg];
            UINT spanLen = (pSegStarts[endSeg - 1] + pSegLens[endSeg - 1]) - startPos;
            UINT32 idx;
            if (DictFindExact(pView, pszCompact + startPos, spanLen, &idx))
            {
                matchedEnd = endSeg;
                matchedIdx = idx;
                bFound = TRUE;
                break;
            }
        }

        if (!bFound)
            return FALSE;

        {
            WCHAR szPiece[LIBERPY_MAX_CAND_LEN];
            UINT uPieceLen = 0;
            if (!GetFirstWordOfEntry(pView, matchedIdx, szPiece, _countof(szPiece), &uPieceLen))
                return FALSE;
            if (outLen + uPieceLen >= cchOut)
                return FALSE;
            CopyMemory(pwszOut + outLen, szPiece, uPieceLen * sizeof(WCHAR));
            outLen += uPieceLen;
            pwszOut[outLen] = UNICODE_NULL;
        }

        seg = matchedEnd;
        ++pieces;
    }

    return (pieces >= 2 && outLen > 0);
}

static
BOOL
DictBeginQuery(
    _Out_ LIBERPY_DICT_VIEW *pView)
{
    BOOL bOk;

    ZeroMemory(pView, sizeof(*pView));
    if (!g_Dict.bLockInit)
        return FALSE;

    EnterCriticalSection(&g_Dict.Lock);
    bOk = DictEnsureLoadedUnlocked();
    if (bOk)
    {
        *pView = g_Dict.View;
        ++g_Dict.uActiveQueries;
    }
    LeaveCriticalSection(&g_Dict.Lock);
    return bOk;
}

static
VOID
DictEndQuery(VOID)
{
    if (!g_Dict.bLockInit)
        return;

    EnterCriticalSection(&g_Dict.Lock);
    if (g_Dict.uActiveQueries > 0)
        --g_Dict.uActiveQueries;
    if (g_Dict.uActiveQueries == 0 && g_Dict.uUsers == 0 && g_Dict.bPendingUnload)
    {
        DictUnloadUnlocked();
        g_Dict.Status = LIBERPY_DICT_STATUS_UNLOADED;
    }
    LeaveCriticalSection(&g_Dict.Lock);
}

VOID
LiberPyDictQuery(
    _In_z_ PCSTR pszRawPinyin,
    _Out_writes_(cchDisplay) PWSTR pszDisplay,
    _In_ UINT cchDisplay,
    _Out_writes_(uMaxCands) LIBERPY_CANDIDATE *pCands,
    _In_ UINT uMaxCands,
    _Out_ PUINT puCandCount)
{
    CHAR szCompact[LIBERPY_MAX_PINYIN + 1];
    UINT uCompactLen = 0;
    UINT uRawLen;
    UINT i;
    UINT SegStarts[LIBERPY_MAX_PINYIN];
    UINT SegLens[LIBERPY_MAX_PINYIN];
    UINT nSegs = 0;
    UINT32 uIdx;
    BOOL bHasManualSep = FALSE;
    BOOL Boundaries[LIBERPY_MAX_PINYIN + 1] = { FALSE };
    LIBERPY_DICT_VIEW View;

    if (puCandCount)
        *puCandCount = 0;
    if (pszDisplay && cchDisplay > 0)
        pszDisplay[0] = UNICODE_NULL;

    if (!pszRawPinyin || !pszDisplay || !pCands || !puCandCount || uMaxCands == 0 || cchDisplay == 0)
        return;

    uRawLen = (UINT)strlen(pszRawPinyin);
    for (i = 0; i < uRawLen && uCompactLen < LIBERPY_MAX_PINYIN; ++i)
    {
        CHAR c = pszRawPinyin[i];
        if (c >= 'A' && c <= 'Z')
            c = (CHAR)(c - 'A' + 'a');
        if (c >= 'a' && c <= 'z')
        {
            szCompact[uCompactLen++] = c;
        }
        else if (c == '\'')
        {
            Boundaries[uCompactLen] = TRUE;
            bHasManualSep = TRUE;
        }
    }
    szCompact[uCompactLen] = ANSI_NULL;

    if (uCompactLen == 0)
        return;

    nSegs = SegmentPinyin(szCompact, Boundaries, SegStarts, SegLens, _countof(SegStarts));

    if (bHasManualSep)
    {
        UINT d = 0;
        for (i = 0; i < uRawLen && d + 1 < cchDisplay; ++i)
            pszDisplay[d++] = (WCHAR)(BYTE)pszRawPinyin[i];
        pszDisplay[d] = UNICODE_NULL;
    }
    else
    {
        UINT d = 0;
        for (i = 0; i < nSegs && d + 1 < cchDisplay; ++i)
        {
            UINT k;
            if (i > 0 && d + 1 < cchDisplay)
                pszDisplay[d++] = L'\'';
            for (k = 0; k < SegLens[i] && d + 1 < cchDisplay; ++k)
                pszDisplay[d++] = (WCHAR)(BYTE)szCompact[SegStarts[i] + k];
        }
        pszDisplay[d] = UNICODE_NULL;
    }

    if (!DictBeginQuery(&View))
        return;

    /* An explicit boundary in xi'an rules out the single syllable xian. */
    if (bHasManualSep && nSegs > 1 && IsValidSyllable(szCompact, uCompactLen) &&
        DictFindExact(&View, szCompact, SegLens[0], &uIdx))
    {
        AppendEntryCandidates(&View, uIdx, SegLens[0], 36, pCands, uMaxCands, puCandCount);
        DictEndQuery();
        return;
    }

    if (DictFindExact(&View, szCompact, uCompactLen, &uIdx))
    {
        AppendEntryCandidates(&View, uIdx, uCompactLen, (nSegs <= 1) ? 64 : 18, pCands, uMaxCands, puCandCount);
    }

    if (nSegs >= 2)
    {
        WCHAR szSentence[LIBERPY_MAX_CAND_LEN];
        if (ComposeGreedySentence(&View, szCompact, SegStarts, SegLens, nSegs, szSentence, _countof(szSentence)))
        {
            AddCandidateUnique(pCands, uMaxCands, puCandCount,
                               szSentence, (UINT)wcslen(szSentence), uCompactLen);
        }
    }

    if (nSegs >= 2)
    {
        UINT endSeg;
        for (endSeg = nSegs - 1; endSeg >= 2; --endSeg)
        {
            UINT spanLen = SegStarts[endSeg - 1] + SegLens[endSeg - 1];
            if (DictFindExact(&View, szCompact, spanLen, &uIdx))
            {
                AppendEntryCandidates(&View, uIdx, spanLen, 6, pCands, uMaxCands, puCandCount);
            }
        }
    }

    if (*puCandCount < LIBERPY_PAGE_SIZE && uCompactLen >= 2)
    {
        UINT32 lb = DictLowerBound(&View, szCompact, uCompactLen);
        UINT32 scan;
        for (scan = lb; scan < View.EntryCount && scan < lb + 16 && *puCandCount < uMaxCands; ++scan)
        {
            PCSTR pszKey;
            UINT uKeyLen;
            if (!DictGetEntryKey(&View, scan, &pszKey, &uKeyLen))
                break;
            if (uKeyLen < uCompactLen || memcmp(pszKey, szCompact, uCompactLen) != 0)
                break;
            if (uKeyLen == uCompactLen)
                continue;
            AppendEntryCandidates(&View, scan, uCompactLen, 2, pCands, uMaxCands, puCandCount);
        }
    }

    if (nSegs >= 1 && SegLens[0] < uCompactLen)
    {
        if (DictFindExact(&View, szCompact, SegLens[0], &uIdx))
        {
            AppendEntryCandidates(&View, uIdx, SegLens[0], 36, pCands, uMaxCands, puCandCount);
        }
    }
    else if (*puCandCount == 0 && uCompactLen >= 1)
    {
        UINT32 lb = DictLowerBound(&View, szCompact, uCompactLen);
        UINT32 scan;
        for (scan = lb; scan < View.EntryCount && scan < lb + 12 && *puCandCount < LIBERPY_PAGE_SIZE * 2; ++scan)
        {
            PCSTR pszKey;
            UINT uKeyLen;
            if (!DictGetEntryKey(&View, scan, &pszKey, &uKeyLen))
                break;
            if (uKeyLen < uCompactLen || memcmp(pszKey, szCompact, uCompactLen) != 0)
                break;
            AppendEntryCandidates(&View, scan, uCompactLen, 3, pCands, uMaxCands, puCandCount);
        }
    }

    DictEndQuery();
}
