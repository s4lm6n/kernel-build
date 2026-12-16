// SPDX-License-Identifier: GPL-2.0-only
#include <linux/string.h>
#include <linux/array_size.h>
#include <linux/cleanup.h>
#include <linux/errno.h>
#include <linux/limits.h>
#include <linux/mutex.h>
#include "lifecycle.h"
#include "fixture.h"

/*
 * One permanent slot shared by all synthetic clients. Only registry_lock
 * protects transitions. No mock or final kref_put under the mutex. Callers
 * are sleepable and must hold a live receiver reference across acquire.
 * A single registry pin covers all tickets until drained and released.
 */
static DEFINE_MUTEX(registry_lock);
static struct {
	enum lc_state state;
	struct lc_lease owner;
	struct lc_receiver *rx;
	enum lc_kind kind;
	u64 serial;
	u64 pending[8];
} slot;

enum lc_state lc_state(void)
{
	guard(mutex)(&registry_lock);
	return slot.state;
}

static int validate(struct lc_lease lease)
{
	lockdep_assert_held(&registry_lock);
	if (!lease.id || lease.id != slot.owner.id ||
	    lease.client != slot.owner.client ||
	    lease.generation != slot.owner.generation)
		return -ESTALE;
	if (slot.state == LC_BLOCKED || slot.state == LC_QUARANTINED)
		return -ESHUTDOWN;
	return 0;
}

static void detach_locked(void)
{
	lockdep_assert_held(&registry_lock);
	slot.owner.id = 0;
	slot.owner.client = 0;
	slot.rx = NULL;
	slot.state = LC_EMPTY;
}

int lc_acquire(u32 client, u32 id, enum lc_kind kind, struct lc_receiver *rx,
	       struct lc_lease *out)
{
	enum lc_result result = LC_OK;

	if (!client || !id || !out || !rx || !rx->mock || !rx->destroy ||
	    (kind != LC_OWNED && kind != LC_BORROWED))
		return -EINVAL;

	scoped_guard(mutex, &registry_lock) {
		if (slot.state != LC_EMPTY)
			return -EBUSY;
		if (slot.owner.generation == U64_MAX)
			return -EOVERFLOW;
		kref_get(&rx->refs);
		slot.rx = rx;
		slot.owner.generation++;
		slot.owner.client = client;
		slot.owner.id = id;
		slot.kind = kind;
		slot.state = LC_ACQUIRING;
	}

	if (kind == LC_OWNED)
		result = rx->mock(rx, LC_GET);

	scoped_guard(mutex, &registry_lock) {
		if (result == LC_OK) {
			slot.state = LC_ACTIVE;
			*out = slot.owner;
			return 0;
		}
		if (result != LC_FAILED) {
			slot.state = LC_QUARANTINED;
			return -ESHUTDOWN;
		}
		detach_locked();
	}
	kref_put(&rx->refs, rx->destroy);
	return -EIO;
}

int lc_begin(struct lc_lease lease, struct lc_ticket *out)
{
	int ret;
	size_t i;

	guard(mutex)(&registry_lock);
	ret = validate(lease);
	if (ret)
		return ret;
	if (!out)
		return -EINVAL;
	if (slot.state != LC_ACTIVE)
		return -EBUSY;
	if (slot.serial == U64_MAX)
		return -EOVERFLOW;
	for (i = 0; i < ARRAY_SIZE(slot.pending); i++) {
		if (!slot.pending[i]) {
			slot.pending[i] = ++slot.serial;
			*out = (struct lc_ticket){ lease, slot.serial };
			return 0;
		}
	}
	return -ENOSPC;
}

int lc_complete(struct lc_ticket ticket, enum lc_result result)
{
	size_t i;
	int ret;

	guard(mutex)(&registry_lock);
	ret = validate(ticket.lease);
	if (ret)
		return ret;
	if (!ticket.serial)
		return -EINVAL;
	for (i = 0; i < ARRAY_SIZE(slot.pending); i++) {
		if (slot.pending[i] != ticket.serial)
			continue;
		if (result != LC_OK && result != LC_FAILED) {
			slot.state = LC_QUARANTINED;
			return -ESHUTDOWN;
		}
		slot.pending[i] = 0;
		return result == LC_OK ? 0 : -EIO;
	}
	return -ESTALE;
}

int lc_drain(struct lc_lease lease)
{
	int ret;

	guard(mutex)(&registry_lock);
	ret = validate(lease);
	if (ret)
		return ret;
	if (slot.state != LC_ACTIVE)
		return -EBUSY;
	slot.state = LC_DRAINING;
	return 0;
}

int lc_release(struct lc_lease lease)
{
	struct lc_receiver *rx;
	enum lc_result result = LC_OK;
	bool owned;
	size_t i;
	int ret;

	scoped_guard(mutex, &registry_lock) {
		ret = validate(lease);
		if (ret)
			return ret;
		if (slot.state != LC_DRAINING)
			return -EBUSY;
		for (i = 0; i < ARRAY_SIZE(slot.pending); i++)
			if (slot.pending[i])
				return -EBUSY;
		slot.state = LC_RELEASING;
		rx = slot.rx;
		owned = slot.kind == LC_OWNED;
	}

	if (owned)
		result = rx->mock(rx, LC_PUT);

	scoped_guard(mutex, &registry_lock) {
		if (result != LC_OK) {
			slot.state = result == LC_FAILED ? LC_BLOCKED : LC_QUARANTINED;
			return result == LC_FAILED ? -EIO : -ESHUTDOWN;
		}
		detach_locked();
	}
	kref_put(&rx->refs, rx->destroy);
	return 0;
}

/*
 * Test fixture disposal only. Workers must be joined before this point.
 * There are no real resources or deferred callbacks. Never expose as recovery.
 * Preserve generation and serial high-water marks between test cases.
 */
void lc_fixture_end(void)
{
	struct lc_receiver *rx;

	scoped_guard(mutex, &registry_lock) {
		rx = slot.rx;
		memset(slot.pending, 0, sizeof(slot.pending));
		detach_locked();
	}
	if (rx)
		kref_put(&rx->refs, rx->destroy);
}
