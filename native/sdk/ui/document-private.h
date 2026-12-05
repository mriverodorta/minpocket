/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_DOCUMENT_PRIVATE_H
#define MP_DOCUMENT_PRIVATE_H
#include "../include/minpocket-document.h"
/* Settle inherited floating clips without touching destination pixels. */
int ui_document_layout(mp_ui_document *);
/* Sends the last accelerated frame's commands to the GPU compositor again (0, or -1 when it cannot). */
int ui_document_replay(mp_ui_document *, const mp_ui_canvas *, mp_ui_custom_painter, void *);
#endif
