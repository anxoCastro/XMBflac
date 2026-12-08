/* SPDX-License-Identifier: GPL-3.0-or-later */
# XMBflac - import stubs for ARK-4's SystemCtrlForKernel (see sysctrl.h).
#
# NIDs and library flags match ARK-4's libpspsystemctrl_kernel.

	.set noreorder

#include "pspimport.s"

	IMPORT_START "SystemCtrlForKernel", 0x00090000
	IMPORT_FUNC  "SystemCtrlForKernel", 0x159AF5CC, sctrlHENFindFunction
	IMPORT_FUNC  "SystemCtrlForKernel", 0x1C90BECB, sctrlHENSetStartModuleHandler
