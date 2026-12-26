/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif
void *arena_open(void);
void arena_close(void *w);
bool arena_write(void *w,const char *msg);
int arena_read(void *w,char *text,size_t cap,int timeout);
void arena_cancel(bool stop);
#ifdef __cplusplus
}
#endif
