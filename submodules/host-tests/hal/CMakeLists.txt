# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     HAL DMA tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME hal.dma_adapter SOURCE t_dma_adapter.c COMPONENT lib_hal_generic)
host_c_test(NAME hal.dma_buffers SOURCE t_dma_buffers.c COMPONENT lib_hal_generic)
host_c_test(NAME hal.dma_channel SOURCE t_dma_channel.c COMPONENT lib_hal_generic)
host_c_test(NAME hal.dma_dump_registers SOURCE t_dma_dump_registers.c COMPONENT lib_hal_generic)
host_c_test(NAME hal.dma_system SOURCE t_dma_system.c COMPONENT lib_hal_generic)
host_c_test(NAME hal.dma_transfer SOURCE t_dma_transfer.c COMPONENT lib_hal_generic)
host_c_test(NAME hal.scatter_gather_no_memory SOURCE t_scatter_gather_no_memory.c COMPONENT lib_hal_generic)
host_c_test(NAME hal.scatter_gather_size SOURCE t_scatter_gather_size.c COMPONENT lib_hal_generic)
