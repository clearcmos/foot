#include "agent-status.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#define LOG_MODULE "agent-status"
#define LOG_ENABLE_DBG 0
#include "log.h"

#include "agent-report.h"
#include "fdm.h"
#include "tab.h"
#include "wayland.h"
#include "xmalloc.h"

/* A burst of changes (a tab switch, then output) is checked once */
#define CHECK_DELAY_MS 50

/* Checks repeat this often while an agent tab's run of output is in
 * progress, since working and done follow from time passing */
#define TICK_MS 250

struct agent_status {
    struct fdm *fdm;
    struct wayland *wayl;

    char *dir;
    char *path;         /* <dir>/<pid>.json */
    char *tmp_path;     /* written, then renamed over path */
    char *ctl_path;     /* <dir>/<pid>.ctl */

    int timer_fd;
    bool armed;

    int ctl_fd;         /* read end of the FIFO, -1 until created */
    int ctl_keep_fd;    /* a write end held open so reads never hit EOF */
    char ctl_buf[128];
    size_t ctl_len;

    char *written;      /* the report last written, NULL before the first */
    int64_t epoch_offset;
};

static int64_t
clock_ms(clockid_t clock)
{
    struct timespec t;
    clock_gettime(clock, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* Tabs keep monotonic times; the report has wall clock times. The offset
 * is re-taken only when it drifts, after a suspend for example, so
 * unchanged state writes an unchanged report. */
static void
update_epoch_offset(struct agent_status *as, int64_t mono_now)
{
    const int64_t offset = clock_ms(CLOCK_REALTIME) - mono_now;
    if (llabs(offset - as->epoch_offset) > 1000)
        as->epoch_offset = offset;
}

static void
arm(struct agent_status *as, int64_t delay_ms)
{
    const struct itimerspec timer = {
        .it_value = {.tv_sec = delay_ms / 1000,
                     .tv_nsec = delay_ms % 1000 * 1000000},
    };
    if (timerfd_settime(as->timer_fd, 0, &timer, NULL) < 0) {
        LOG_ERRNO("failed to arm agent status timer");
        return;
    }
    as->armed = true;
}

static bool fdm_ctl(struct fdm *fdm, int fd, int events, void *data);

/* The directory and the control FIFO, created at startup */
static bool
create_files(struct agent_status *as)
{
    if (mkdir(as->dir, 0700) < 0 && errno != EEXIST) {
        LOG_ERRNO("%s: failed to create directory", as->dir);
        return false;
    }

    if (as->ctl_fd >= 0)
        return true;

    unlink(as->ctl_path);
    if (mkfifo(as->ctl_path, 0600) < 0) {
        LOG_ERRNO("%s: failed to create control FIFO", as->ctl_path);
        return true;  /* the report still works without it */
    }

    int fd = open(as->ctl_path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    int keep = fd >= 0
        ? open(as->ctl_path, O_WRONLY | O_NONBLOCK | O_CLOEXEC) : -1;
    if (fd < 0 || keep < 0 || !fdm_add(as->fdm, fd, EPOLLIN, &fdm_ctl, as)) {
        LOG_ERRNO("%s: failed to open control FIFO", as->ctl_path);
        if (fd >= 0)
            close(fd);
        if (keep >= 0)
            close(keep);
        unlink(as->ctl_path);
        return true;
    }

    as->ctl_fd = fd;
    as->ctl_keep_fd = keep;
    return true;
}

static bool
write_report(struct agent_status *as, const char *json)
{
    if (!create_files(as))
        return false;

    int fd = open(as->tmp_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC,
                  0600);
    if (fd < 0) {
        LOG_ERRNO("%s: failed to open", as->tmp_path);
        return false;
    }

    const size_t len = strlen(json);
    size_t done = 0;
    while (done < len) {
        ssize_t r = write(fd, json + done, len - done);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            LOG_ERRNO("%s: failed to write", as->tmp_path);
            close(fd);
            unlink(as->tmp_path);
            return false;
        }
        done += (size_t)r;
    }
    close(fd);

    if (rename(as->tmp_path, as->path) < 0) {
        LOG_ERRNO("%s: failed to rename to %s", as->tmp_path, as->path);
        unlink(as->tmp_path);
        return false;
    }
    return true;
}

static void
check(struct agent_status *as)
{
    const int64_t now = clock_ms(CLOCK_MONOTONIC);
    update_epoch_offset(as, now);

    const size_t max = tll_length(as->wayl->terms);
    struct agent_report_entry *entries =
        xcalloc(max > 0 ? max : 1, sizeof(entries[0]));
    size_t count = 0;
    bool changing = false;

    tll_foreach(as->wayl->terms, it) {
        bool tab_changing = false;
        if (count < max &&
            tab_agent_report(it->item, now, &entries[count], &tab_changing))
        {
            entries[count].since += as->epoch_offset;
            count++;
        }
        changing |= tab_changing;
    }

    char *json = agent_report_json((long)getpid(), entries, count);
    free(entries);

    if (json != NULL &&
        !(as->written == NULL && count == 0) &&
        !(as->written != NULL && strcmp(as->written, json) == 0) &&
        write_report(as, json))
    {
        LOG_DBG("report: %s", json);
        free(as->written);
        as->written = json;
        json = NULL;
    }
    free(json);

    if (changing)
        arm(as, TICK_MS);
}

static bool
fdm_timer(struct fdm *fdm, int fd, int events, void *data)
{
    struct agent_status *as = data;

    uint64_t expirations;
    ssize_t r = read(fd, &expirations, sizeof(expirations));
    (void)r;

    as->armed = false;
    check(as);
    return true;
}

static void
run_command(struct agent_status *as, const char *line, size_t len)
{
    uint32_t id;
    char path[sizeof(as->ctl_buf)];
    if (agent_report_parse_focus(line, len, &id)) {
        if (!tab_agent_focus(as->wayl, id))
            LOG_DBG("focus %u: no such agent tab", id);
    } else if (agent_report_parse_seen(line, len, &id)) {
        if (tab_agent_seen(as->wayl, id))
            agent_status_changed(as);
        else
            LOG_DBG("seen %u: no such finished tab on screen", id);
    } else if (agent_report_parse_run(line, len, path, sizeof(path))) {
        if (!tab_run(as->wayl, path))
            LOG_WARN("run %s: no window to open a tab in", path);
    } else {
        LOG_WARN("ignoring unknown agent control command: %.*s",
                 (int)len, line);
    }
}

static bool
fdm_ctl(struct fdm *fdm, int fd, int events, void *data)
{
    struct agent_status *as = data;

    for (;;) {
        ssize_t r = read(fd, as->ctl_buf + as->ctl_len,
                         sizeof(as->ctl_buf) - as->ctl_len);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        as->ctl_len += (size_t)r;

        char *start = as->ctl_buf;
        char *nl;
        while ((nl = memchr(start, '\n',
                            as->ctl_len - (size_t)(start - as->ctl_buf))))
        {
            run_command(as, start, (size_t)(nl - start));
            start = nl + 1;
        }

        const size_t rest = as->ctl_len - (size_t)(start - as->ctl_buf);
        memmove(as->ctl_buf, start, rest);
        as->ctl_len = rest;

        /* A line longer than any command: drop it */
        if (as->ctl_len == sizeof(as->ctl_buf))
            as->ctl_len = 0;
    }

    return true;
}

struct agent_status *
agent_status_init(struct fdm *fdm, struct wayland *wayl)
{
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (runtime == NULL || runtime[0] != '/')
        return NULL;

    int timer_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    if (timer_fd < 0) {
        LOG_ERRNO("failed to create agent status timer");
        return NULL;
    }

    struct agent_status *as = xcalloc(1, sizeof(*as));
    as->fdm = fdm;
    as->wayl = wayl;
    as->timer_fd = timer_fd;
    as->ctl_fd = -1;
    as->ctl_keep_fd = -1;

    const long pid = (long)getpid();
    as->dir = xasprintf("%s/foot-agents", runtime);
    as->path = xasprintf("%s/%ld.json", as->dir, pid);
    as->tmp_path = xasprintf("%s/.%ld.json.tmp", as->dir, pid);
    as->ctl_path = xasprintf("%s/%ld.ctl", as->dir, pid);
    as->epoch_offset =
        clock_ms(CLOCK_REALTIME) - clock_ms(CLOCK_MONOTONIC);

    if (!fdm_add(fdm, timer_fd, EPOLLIN, &fdm_timer, as)) {
        close(timer_fd);
        as->timer_fd = -1;
        agent_status_destroy(as);
        return NULL;
    }

    /* The FIFO from the start, so "run" reaches a window with no agent
     * tab; the report waits for something to report */
    create_files(as);
    return as;
}

void
agent_status_destroy(struct agent_status *as)
{
    if (as == NULL)
        return;

    if (as->timer_fd >= 0)
        fdm_del(as->fdm, as->timer_fd);
    if (as->ctl_fd >= 0) {
        fdm_del(as->fdm, as->ctl_fd);
        close(as->ctl_keep_fd);
        unlink(as->ctl_path);
    }
    if (as->written != NULL)
        unlink(as->path);

    free(as->written);
    free(as->dir);
    free(as->path);
    free(as->tmp_path);
    free(as->ctl_path);
    free(as);
}

void
agent_status_changed(struct agent_status *as)
{
    if (as == NULL || as->armed)
        return;
    arm(as, CHECK_DELAY_MS);
}
