# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Test the registry lazy flusher and the self-heal queue on the real sources
# COPYRIGHT:   Copyright 2026 LiberNT

foreach(name IN ITEMS busy_timer hold_deadline lazy_flush retry_share self_heal timer_stop worker_stop)
    host_c_test(NAME cmflusher.${name} SOURCE t_${name}.c COMPONENT ntoskrnl)
endforeach()
