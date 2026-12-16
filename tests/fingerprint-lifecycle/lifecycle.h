/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef SYNTHETIC_LIFECYCLE_H
#define SYNTHETIC_LIFECYCLE_H

#include <linux/kref.h>
#include <linux/types.h>

enum lc_state {
	LC_EMPTY, LC_ACQUIRING, LC_ACTIVE, LC_DRAINING, LC_RELEASING,
	LC_BLOCKED, LC_QUARANTINED,
};

enum lc_result { LC_OK, LC_FAILED, LC_UNKNOWN };
enum lc_kind { LC_OWNED, LC_BORROWED };
enum lc_event { LC_GET, LC_PUT };

struct lc_receiver {
	struct kref refs;
	enum lc_result (*mock)(struct lc_receiver *rx, enum lc_event event);
	void (*destroy)(struct kref *refs);
};

/* Handles are values, never pointers to client-owned slot storage. */
struct lc_lease {
	u64 generation;
	u32 client;
	u32 id;
};

struct lc_ticket {
	struct lc_lease lease;
	u64 serial;
};

int lc_acquire(u32 client, u32 id, enum lc_kind kind, struct lc_receiver *rx,
	       struct lc_lease *out);
int lc_begin(struct lc_lease lease, struct lc_ticket *out);
int lc_complete(struct lc_ticket ticket, enum lc_result result);
int lc_drain(struct lc_lease lease);
int lc_release(struct lc_lease lease);
enum lc_state lc_state(void);

#endif
