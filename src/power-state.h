// SPDX-License-Identifier: MIT
#ifndef PHONE_POWER_STATE_H
#define PHONE_POWER_STATE_H
struct phone_wake {
    unsigned long first;
    int taps, held, armed;
};
static inline void phone_wake_reset(struct phone_wake *s)
{
    *s = (struct phone_wake){0};
}
/* Require a release before a double tap; invalid reports never wake. */
static inline int phone_wake_touch(struct phone_wake *s, int sample, unsigned long now)
{
    if (sample < 0) { phone_wake_reset(s); return 0; }
    if (!sample) {
        if (s->held && s->armed) {
            if (s->taps && now - s->first >= 50 && now - s->first <= 450) {
                phone_wake_reset(s);
                return 1;
            }
            s->first = now;
            s->taps = 1;
        }
        s->held = 0;
        s->armed = 1;
    } else if (s->armed) {
        s->held = 1;
    }
    return 0;
}
/* Asia/Kolkata is UTC+05:30 (no daylight saving for supported RTC dates).
 * The resolved UTC epoch is never modified or written to the RTC. */
static inline unsigned int phone_local_epoch(unsigned int utc, int ist)
{
    return utc + (ist ? 19800U : 0U);
}
#endif
