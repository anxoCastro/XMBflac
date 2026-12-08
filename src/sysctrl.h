/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - the subset of ARK-4's SystemCtrlForKernel API the plugin uses.
 *
 * Declared here, with the import stubs in sysctrl_imports.S, so the plugin
 * builds with a stock PSPSDK and does not depend on ARK-4's SDK files.
 */
#ifndef XMBFLAC_SYSCTRL_H
#define XMBFLAC_SYSCTRL_H

#include <psploadcore.h>
#include <psptypes.h>

/* Address of an exported function, or 0 if the module or NID is not found. */
u32 sctrlHENFindFunction(const char *module_name, const char *library_name, u32 nid);

/* Called for every module after it is loaded and relocated, before its
 * module_start runs. Handlers chain: call the previous one. */
typedef int (*STMOD_HANDLER)(SceModule *module);

/* Installs `handler`; returns the previous one (may be NULL). */
STMOD_HANDLER sctrlHENSetStartModuleHandler(STMOD_HANDLER handler);

#endif /* XMBFLAC_SYSCTRL_H */
