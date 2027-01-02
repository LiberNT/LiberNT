# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Base API server host tests
# COPYRIGHT:   Copyright 2027 LiberNT

host_c_test(NAME basesrv.vdm_process SOURCE t_vdm_process.c COMPONENT basesrv)
host_c_test(NAME basesrv.sound_sentry SOURCE t_sound_sentry.c COMPONENT basesrv)
