/* LNG_SCRIPT with LNG_TEST_HIDDEN: an automated run whose window nobody sees
 * (launcher_debug.h). It creates its window hidden, and nothing else of it may
 * come up on the desktop either: a file dialog of the system would wait there
 * for a person, so the in-app browser is used, and no link or folder opens. */
#ifndef LAUNCHER_TEST_HIDDEN_H
#define LAUNCHER_TEST_HIDDEN_H
#include <stdlib.h>
static inline int launcher_test_hidden(void) {
    return getenv("LNG_SCRIPT") != NULL && getenv("LNG_TEST_HIDDEN") != NULL;
}
#endif
