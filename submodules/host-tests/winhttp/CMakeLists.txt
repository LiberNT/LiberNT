#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     WinHTTP host tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

host_c_test(NAME winhttp.async_errors SOURCE t_async_errors.c COMPONENT winhttp
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined wcsicmp=_wcsicmp wcsnicmp=_wcsnicmp
        wcsdup=TestDuplicate wcstoul=TestToUlong wcstol=TestToLong)
