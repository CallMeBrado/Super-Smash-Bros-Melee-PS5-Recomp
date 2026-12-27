/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>

/* A single verified HTTPS request, with no redirects or retries. Returns
 * the status and a NUL-terminated response body. Transport errors, invalid
 * framing and bodies too large for reply return zero with an empty reply. */
int https_post(const char *host,unsigned port,const char *path,const char *content_type,
               const void *data,size_t length,char *reply,size_t capacity,const _Atomic bool *cancel);
/* The same, leaving the connection open for the next call. Only for requests
 * that are safe to send twice: if an idle connection turns out to be dead, the
 * request is sent once more on a new one. Call both from one thread only. */
int https_post_keep(const char *host,unsigned port,const char *path,const char *content_type,
                    const void *data,size_t length,char *reply,size_t capacity,const _Atomic bool *cancel);
void https_close(void);
