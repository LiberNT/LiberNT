#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the winlogon host tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

host_c_test(NAME winlogon.netdrives SOURCE t_netdrives.c INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/base/system/winlogon)
