/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hardware virtualization operations chosen at run time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

extern const struct vmm_ops *HvpOps;

#define vmmops_modinit HvpOps->modinit
#define vmmops_modcleanup HvpOps->modcleanup
#define vmmops_modsuspend HvpOps->modsuspend
#define vmmops_modresume HvpOps->modresume
#define vmmops_init HvpOps->init
#define vmmops_run HvpOps->run
#define vmmops_cleanup HvpOps->cleanup
#define vmmops_vcpu_init HvpOps->vcpu_init
#define vmmops_vcpu_cleanup HvpOps->vcpu_cleanup
#define vmmops_getreg HvpOps->getreg
#define vmmops_setreg HvpOps->setreg
#define vmmops_getdesc HvpOps->getdesc
#define vmmops_setdesc HvpOps->setdesc
#define vmmops_getcap HvpOps->getcap
#define vmmops_setcap HvpOps->setcap
#define vmmops_vlapic_init HvpOps->vlapic_init
#define vmmops_vlapic_cleanup HvpOps->vlapic_cleanup
