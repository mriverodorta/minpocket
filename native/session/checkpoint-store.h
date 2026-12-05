/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_CHECKPOINT_STORE_H
#define MP_CHECKPOINT_STORE_H
struct mp_boot_checkpoint {char app[64],version[64],content[512],token[65],boot_id[40];};
/* Return zero or a positive errno. Claim consumes the armed record before use.
 * The package owns the state bytes; the OS stores only this bounded reference. */
int mp_checkpoint_store(const char *,const struct mp_boot_checkpoint *);
int mp_checkpoint_peek(const char *,struct mp_boot_checkpoint *);
int mp_checkpoint_claim(const char *,struct mp_boot_checkpoint *);
int mp_checkpoint_clear(const char *);
#endif
