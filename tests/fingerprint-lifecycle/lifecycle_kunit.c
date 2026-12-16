// SPDX-License-Identifier: GPL-2.0-only
#include <kunit/test.h>
#include <linux/completion.h>
#include <linux/cpumask.h>
#include <linux/jiffies.h>
#include <linux/kthread.h>
#include <linux/sched/task.h>
#include "fixture.h"
#include "lifecycle.h"

struct fake {
	struct lc_receiver rx;
	enum lc_result get, put;
	unsigned int gets, puts, destroyed;
	bool contend;
	int competitor;
	struct lc_receiver *other;
};

static void fake_destroy(struct kref *refs)
{
	struct lc_receiver *rx = container_of(refs, struct lc_receiver, refs);
	struct fake *f = container_of(rx, struct fake, rx);

	/* KUnit owns the bytes until case cleanup. */
	f->destroyed++;
}

static enum lc_result fake_call(struct lc_receiver *rx, enum lc_event event)
{
	struct fake *f = container_of(rx, struct fake, rx);
	struct lc_lease unused;

	if (f->contend)
		f->competitor = lc_acquire(2, 17, LC_BORROWED, f->other, &unused);
	if (event == LC_GET) {
		f->gets++;
		return f->get;
	}
	f->puts++;
	return f->put;
}

static int fixture_init(struct kunit *test)
{
	struct fake *f;
	int i;

	f = kunit_kcalloc(test, 2, sizeof(*f), GFP_KERNEL);
	if (!f)
		return -ENOMEM;
	for (i = 0; i < 2; i++) {
		kref_init(&f[i].rx.refs);
		f[i].rx.mock = fake_call;
		f[i].rx.destroy = fake_destroy;
	}
	f->other = &f[1].rx;
	test->priv = f;
	return 0;
}

static void fixture_exit(struct kunit *test)
{
	struct fake *f = test->priv;
	int i;

	lc_fixture_end();
	for (i = 0; i < 2; i++) {
		if (kref_read(&f[i].rx.refs))
			kref_put(&f[i].rx.refs, fake_destroy);
		KUNIT_EXPECT_EQ(test, f[i].destroyed, 1U);
	}
}

static void competing_clients(struct kunit *test)
{
	struct fake *f = test->priv;
	struct lc_lease a, b;

	f->contend = true;
	KUNIT_ASSERT_EQ(test, lc_acquire(1, 17, LC_OWNED, &f->rx, &a), 0);
	KUNIT_EXPECT_EQ(test, f->competitor, -EBUSY);
	KUNIT_EXPECT_EQ(test, lc_acquire(2, 17, LC_OWNED, f->other, &b), -EBUSY);
	KUNIT_EXPECT_EQ(test, kref_read(&f->other->refs), 1U);
	b = a;
	b.client = 2;
	KUNIT_EXPECT_EQ(test, lc_drain(b), -ESTALE);
	KUNIT_ASSERT_EQ(test, lc_drain(a), 0);
	f->competitor = 0;
	KUNIT_EXPECT_EQ(test, lc_release(a), 0);
	KUNIT_EXPECT_EQ(test, f->competitor, -EBUSY);
}

static void recycled_id(struct kunit *test)
{
	struct fake *f = test->priv;
	struct lc_lease a, b;
	struct lc_ticket t;

	KUNIT_ASSERT_EQ(test, lc_acquire(1, 17, LC_BORROWED, &f->rx, &a), 0);
	KUNIT_ASSERT_EQ(test, lc_drain(a), 0);
	KUNIT_ASSERT_EQ(test, lc_release(a), 0);
	KUNIT_EXPECT_EQ(test, f->gets + f->puts, 0U);
	KUNIT_ASSERT_EQ(test, lc_acquire(1, 17, LC_OWNED, &f->rx, &b), 0);
	KUNIT_EXPECT_NE(test, a.generation, b.generation);
	KUNIT_EXPECT_EQ(test, lc_begin(a, &t), -ESTALE);
	KUNIT_ASSERT_EQ(test, lc_drain(b), 0);
	KUNIT_EXPECT_EQ(test, lc_release(a), -ESTALE);
	KUNIT_EXPECT_EQ(test, lc_release(b), 0);
}

static void pinned_drain(struct kunit *test)
{
	struct fake *f = test->priv;
	struct lc_lease a;
	struct lc_ticket t, u, extra;

	KUNIT_ASSERT_EQ(test, lc_acquire(1, 17, LC_OWNED, &f->rx, &a), 0);
	KUNIT_EXPECT_EQ(test, kref_read(&f->rx.refs), 2U);
	kref_put(&f->rx.refs, fake_destroy);
	KUNIT_ASSERT_EQ(test, lc_begin(a, &t), 0);
	KUNIT_ASSERT_EQ(test, lc_begin(a, &u), 0);
	KUNIT_ASSERT_EQ(test, lc_drain(a), 0);
	KUNIT_EXPECT_EQ(test, lc_begin(a, &extra), -EBUSY);
	KUNIT_EXPECT_EQ(test, lc_complete(u, LC_FAILED), -EIO);
	KUNIT_EXPECT_EQ(test, lc_complete(u, LC_OK), -ESTALE);
	KUNIT_EXPECT_EQ(test, lc_release(a), -EBUSY);
	KUNIT_EXPECT_EQ(test, f->destroyed + f->puts, 0U);
	KUNIT_ASSERT_EQ(test, lc_complete(t, LC_OK), 0);
	KUNIT_EXPECT_EQ(test, lc_release(a), 0);
	KUNIT_EXPECT_EQ(test, f->puts, 1U);
	KUNIT_EXPECT_EQ(test, f->destroyed, 1U);
}

static void final_put(struct kunit *test, enum lc_result result)
{
	struct fake *f = test->priv;
	struct lc_lease a, b;

	f->put = result;
	KUNIT_ASSERT_EQ(test, lc_acquire(1, 17, LC_OWNED, &f->rx, &a), 0);
	KUNIT_ASSERT_EQ(test, lc_drain(a), 0);
	KUNIT_EXPECT_EQ(test, lc_release(a), result == LC_FAILED ? -EIO : -ESHUTDOWN);
	KUNIT_EXPECT_EQ(test, lc_state(), result == LC_FAILED ? LC_BLOCKED : LC_QUARANTINED);
	KUNIT_EXPECT_EQ(test, lc_release(a), -ESHUTDOWN);
	KUNIT_EXPECT_EQ(test, lc_acquire(2, 17, LC_OWNED, f->other, &b), -EBUSY);
	KUNIT_EXPECT_EQ(test, kref_read(&f->rx.refs), 2U);
	KUNIT_EXPECT_EQ(test, f->puts, 1U);
}

static void failed_put(struct kunit *test)
{
	final_put(test, LC_FAILED);
}

static void uncertain_put(struct kunit *test)
{
	final_put(test, LC_UNKNOWN);
}

static void uncertain_work(struct kunit *test)
{
	struct fake *f = test->priv;
	struct lc_lease a, b;
	struct lc_ticket t;

	KUNIT_ASSERT_EQ(test, lc_acquire(1, 17, LC_OWNED, &f->rx, &a), 0);
	KUNIT_ASSERT_EQ(test, lc_begin(a, &t), 0);
	KUNIT_EXPECT_EQ(test, lc_complete(t, LC_UNKNOWN), -ESHUTDOWN);
	KUNIT_EXPECT_EQ(test, lc_state(), LC_QUARANTINED);
	KUNIT_EXPECT_EQ(test, lc_complete(t, LC_OK), -ESHUTDOWN);
	KUNIT_EXPECT_EQ(test, lc_release(a), -ESHUTDOWN);
	KUNIT_EXPECT_EQ(test, lc_acquire(2, 17, LC_OWNED, f->other, &b), -EBUSY);
	KUNIT_EXPECT_EQ(test, kref_read(&f->rx.refs), 2U);
	KUNIT_EXPECT_EQ(test, f->puts, 0U);
}

static void acquisition_failure(struct kunit *test)
{
	struct fake *f = test->priv;
	struct lc_lease a;

	f->get = LC_FAILED;
	KUNIT_EXPECT_EQ(test, lc_acquire(1, 17, LC_OWNED, &f->rx, &a), -EIO);
	KUNIT_EXPECT_EQ(test, kref_read(&f->rx.refs), 1U);
	f->get = LC_UNKNOWN;
	KUNIT_EXPECT_EQ(test, lc_acquire(1, 17, LC_OWNED, &f->rx, &a), -ESHUTDOWN);
	KUNIT_EXPECT_EQ(test, lc_state(), LC_QUARANTINED);
	KUNIT_EXPECT_EQ(test, kref_read(&f->rx.refs), 2U);
}

/* All data below is case-local. No assertion may abort a live worker. */
#define WAIT_LIMIT (5 * HZ)

struct race {
	struct completion ready[2], go, finished[2];
	struct completion pinned, draining;
	struct lc_lease lease[2];
	struct fake *receivers;
	int result[2];
	int early_put;
	int admission;
	unsigned int held;
	bool teardown;
};

struct worker {
	struct race *race;
	unsigned int index;
};

static int run_client(void *arg)
{
	struct worker *w = arg;
	struct race *r = w->race;
	unsigned int i = w->index;
	struct lc_ticket ticket;
	int rc = -ETIMEDOUT;

	complete(&r->ready[i]);
	if (!wait_for_completion_timeout(&r->go, WAIT_LIMIT) ||
	    kthread_should_stop())
		goto done;
	if (!r->teardown) {
		rc = lc_acquire(i + 1, 17, LC_OWNED, &r->receivers[i].rx,
				&r->lease[i]);
	} else if (!i) {
		rc = lc_begin(r->lease[0], &ticket);
		if (rc)
			goto done;
		complete(&r->pinned);
		if (!wait_for_completion_timeout(&r->draining, WAIT_LIMIT) ||
		    kthread_should_stop()) {
			rc = -ETIMEDOUT;
			goto done;
		}
		rc = lc_complete(ticket, LC_OK);
	} else {
		if (!wait_for_completion_timeout(&r->pinned, WAIT_LIMIT) ||
		    kthread_should_stop())
			goto done;
		rc = lc_drain(r->lease[0]);
		if (rc)
			goto done;
		r->admission = lc_begin(r->lease[0], &ticket);
		r->early_put = lc_release(r->lease[0]);
		r->held = kref_read(&r->receivers->rx.refs);
		complete(&r->draining);
		if (!wait_for_completion_timeout(&r->finished[0], WAIT_LIMIT) ||
		    kthread_should_stop()) {
			rc = -ETIMEDOUT;
			goto done;
		}
		rc = lc_release(r->lease[0]);
	}
done:
	r->result[i] = rc;
	complete_all(&r->finished[i]);
	return 0;
}

static int run_pair(struct race *r)
{
	struct task_struct *tasks[2] = {};
	struct worker workers[2];
	int i, err = -ETIMEDOUT;

	if (!cpu_online(0) || !cpu_online(1))
		return -ENODEV;
	init_completion(&r->go);
	init_completion(&r->pinned);
	init_completion(&r->draining);
	for (i = 0; i < 2; i++) {
		init_completion(&r->ready[i]);
		init_completion(&r->finished[i]);
		workers[i] = (struct worker){ r, i };
	}
	for (i = 0; i < 2; i++) {
		struct task_struct *task;

		task = kthread_create(run_client, &workers[i], "lc-test-%d", i);
		if (IS_ERR(task)) {
			err = PTR_ERR(task);
			goto join;
		}
		get_task_struct(task);
		tasks[i] = task;
		kthread_bind(task, i);
		wake_up_process(task);
	}
	for (i = 0; i < 2; i++)
		if (!wait_for_completion_timeout(&r->ready[i], WAIT_LIMIT))
			goto join;
	complete_all(&r->go);
	for (i = 0; i < 2; i++)
		if (!wait_for_completion_timeout(&r->finished[i], WAIT_LIMIT))
			goto join;
	err = 0;
join:
	/* Wake all waiters even on partial startup. Never abandon stack users. */
	complete_all(&r->go);
	complete_all(&r->pinned);
	complete_all(&r->draining);
	/* Worker 1 may still wait for worker 0. Join in dependency order. */
	for (i = 0; i < 2; i++)
		if (tasks[i])
			kthread_stop_put(tasks[i]);
	return err;
}

static void parallel_acquire(struct kunit *test)
{
	struct race r = { .receivers = test->priv };
	unsigned int winner;

	KUNIT_ASSERT_EQ(test, run_pair(&r), 0);
	winner = r.result[0] == 0 ? 0 : 1;
	KUNIT_ASSERT_EQ(test, r.result[winner], 0);
	KUNIT_EXPECT_EQ(test, r.result[1 - winner], -EBUSY);
	KUNIT_EXPECT_EQ(test, r.receivers[1 - winner].gets, 0U);
	KUNIT_ASSERT_EQ(test, lc_drain(r.lease[winner]), 0);
	KUNIT_EXPECT_EQ(test, lc_release(r.lease[winner]), 0);
}

static void parallel_release(struct kunit *test, enum lc_result outcome)
{
	struct fake *f = test->priv;
	struct race r = { .receivers = f, .teardown = true };
	struct lc_lease other;
	bool failed = outcome == LC_FAILED;

	f->put = outcome;
	KUNIT_ASSERT_EQ(test, lc_acquire(1, 17, LC_OWNED, &f->rx, &r.lease[0]), 0);
	/* Only the registry pin survives while the two workers run. */
	kref_put(&f->rx.refs, fake_destroy);
	KUNIT_ASSERT_EQ(test, run_pair(&r), 0);
	KUNIT_ASSERT_EQ(test, r.result[0], 0);
	KUNIT_EXPECT_EQ(test, r.admission, -EBUSY);
	KUNIT_EXPECT_EQ(test, r.early_put, -EBUSY);
	KUNIT_EXPECT_EQ(test, r.held, 1U);
	KUNIT_EXPECT_EQ(test, f->puts, 1U);
	if (outcome == LC_OK) {
		KUNIT_EXPECT_EQ(test, r.result[1], 0);
		KUNIT_EXPECT_EQ(test, f->destroyed, 1U);
		KUNIT_EXPECT_EQ(test, lc_state(), LC_EMPTY);
		return;
	}
	KUNIT_EXPECT_EQ(test, r.result[1], failed ? -EIO : -ESHUTDOWN);
	KUNIT_EXPECT_EQ(test, lc_state(), failed ? LC_BLOCKED : LC_QUARANTINED);
	KUNIT_EXPECT_EQ(test, f->destroyed, 0U);
	KUNIT_EXPECT_EQ(test, kref_read(&f->rx.refs), 1U);
	KUNIT_EXPECT_EQ(test, lc_acquire(2, 17, LC_OWNED, f->other, &other), -EBUSY);
	KUNIT_EXPECT_EQ(test, lc_release(r.lease[0]), -ESHUTDOWN);
	KUNIT_EXPECT_EQ(test, f->puts, 1U);
}

static void parallel_drain(struct kunit *test)
{
	parallel_release(test, LC_OK);
}

static void parallel_failure(struct kunit *test)
{
	parallel_release(test, LC_FAILED);
}

static void parallel_quarantine(struct kunit *test)
{
	parallel_release(test, LC_UNKNOWN);
}

static struct kunit_case cases[] = {
	KUNIT_CASE(competing_clients),
	KUNIT_CASE(recycled_id),
	KUNIT_CASE(pinned_drain),
	KUNIT_CASE(failed_put),
	KUNIT_CASE(uncertain_put),
	KUNIT_CASE(uncertain_work),
	KUNIT_CASE(acquisition_failure),
	KUNIT_CASE(parallel_acquire),
	KUNIT_CASE(parallel_drain),
	KUNIT_CASE(parallel_failure),
	KUNIT_CASE(parallel_quarantine),
	{}
};

static struct kunit_suite suite = {
	.name = "synthetic-lifecycle",
	.init = fixture_init,
	.exit = fixture_exit,
	.test_cases = cases,
};

kunit_test_suite(suite);
