#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * Publishes the state of every agent tab (working, or finished and not
 * seen yet) to $XDG_RUNTIME_DIR/foot-agents/<pid>.json for desktop
 * widgets, and takes "focus <id>" and "run <path>" commands on the FIFO
 * <pid>.ctl beside it. A tab counts as seen while it is shown in the focused window. The
 * report format and the command parser live in agent-report.c.
 *
 * The FIFO is created at startup, the report once the first agent tab
 * has something to report; both are removed when foot exits.
 */

struct fdm;
struct wayland;
struct agent_status;

/* Returns NULL when XDG_RUNTIME_DIR is unset or the timer cannot be
 * created; every function below accepts NULL. */
struct agent_status *agent_status_init(struct fdm *fdm, struct wayland *wayl);
void agent_status_destroy(struct agent_status *as);

/* Something the report shows may have changed: an agent tab's output,
 * a tab switch, a window gaining or losing focus, a terminal going
 * away. Schedules a check; cheap when one is already scheduled. */
void agent_status_changed(struct agent_status *as);
