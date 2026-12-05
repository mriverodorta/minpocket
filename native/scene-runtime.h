/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_SCENE_RUNTIME_H
#define MINPOCKET_SCENE_RUNTIME_H
/* Call only after the second confirmed refresh. Failure keeps native bootstrap. */
int mp_scene_runtime_ready(void);
void mp_scene_runtime_dma_target(int,unsigned,unsigned);
#endif
