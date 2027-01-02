#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Background Intelligent Transfer Service host tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

host_c_test(NAME qmgr.cancelled_read SOURCE t_cancelled_read.c COMPONENT qmgr
    DEFINES _WINSOCK2API_ _WINSOCKAPI_ wcsnicmp=_wcsnicmp)
