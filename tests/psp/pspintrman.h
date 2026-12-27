/* SPDX-License-Identifier: GPL-3.0-or-later */
/* XMBflac - what the tested code needs of the SDK's pspintrman.h, for the host tests. */
#ifndef XMBFLAC_TEST_PSPINTRMAN_H
#define XMBFLAC_TEST_PSPINTRMAN_H

int sceKernelCpuSuspendIntr(void);
void sceKernelCpuResumeIntr(int state);

#endif /* XMBFLAC_TEST_PSPINTRMAN_H */
