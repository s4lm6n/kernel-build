/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LC_FIXTURE_H
#define LC_FIXTURE_H
/* Only between serial KUnit cases, after every synthetic client has exited. */
void lc_fixture_end(void);
#endif
