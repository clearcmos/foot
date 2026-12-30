#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The agent status report: a JSON document listing the agent tabs that
 * are working or have finished unseen, written to
 * $XDG_RUNTIME_DIR/foot-agents/<pid>.json for desktop widgets, and the
 * commands foot accepts back on <pid>.ctl. Pure; agent-status.c does the
 * I/O.
 */

enum agent_report_state {
    AGENT_REPORT_WORKING,
    AGENT_REPORT_DONE,      /* finished while not viewed, not seen since */
};

struct agent_report_entry {
    uint32_t id;            /* the tab, as the focus command names it */
    const char *agent;      /* process name, e.g. "claude" */
    uint32_t color;         /* 0xRRGGBB */
    enum agent_report_state state;
    int64_t since;          /* epoch ms: the run's start, or its finish */
    const char *title;      /* tab title, may be NULL */
    const char *window;     /* the window's xdg toplevel tag, may be NULL */
    bool shown;             /* the window's current tab (or a split pane),
                             * whether or not the window has focus */
};

/*
 * The report for foot process pid, as a NUL-terminated JSON object:
 * {"pid":N,"agents":[{"id":N,"agent":"...","color":"#rrggbb",
 * "state":"working"|"done","since":N,"title":"...","window":"...",
 * "shown":true|false}]}
 * Strings are escaped; NULL strings are written as "". Returns a
 * malloc'd string, or NULL when out of memory.
 */
char *agent_report_json(long pid, const struct agent_report_entry *entries,
                        size_t count);

/*
 * Parses one control line, without its newline. "focus <id>" (the id in
 * decimal) asks foot to show that tab. Returns true and stores the id
 * for a well-formed focus command.
 */
bool agent_report_parse_focus(const char *line, size_t len, uint32_t *id);

/*
 * "seen <id>" says the user has looked at that tab without focusing its
 * window (a gaze tracker, say), so a finished run there stops being
 * reported. Returns true and stores the id for a well-formed command.
 */
bool agent_report_parse_seen(const char *line, size_t len, uint32_t *id);

/*
 * "run <path>" asks foot to open a new tab running the executable at
 * path. The path must be absolute, printable ASCII without spaces, and
 * shorter than path_size. Returns true and stores the NUL-terminated
 * path for a well-formed run command.
 */
bool agent_report_parse_run(const char *line, size_t len, char *path,
                            size_t path_size);
