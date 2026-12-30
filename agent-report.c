#include "agent-report.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct buf {
    char *data;
    size_t len;
    size_t size;
    bool failed;
};

static void
buf_reserve(struct buf *b, size_t extra)
{
    if (b->failed || b->len + extra < b->size)
        return;

    size_t size = b->size > 0 ? b->size : 256;
    while (size <= b->len + extra)
        size *= 2;

    char *data = realloc(b->data, size);
    if (data == NULL) {
        b->failed = true;
        return;
    }
    b->data = data;
    b->size = size;
}

static void
buf_append(struct buf *b, const char *s, size_t len)
{
    buf_reserve(b, len);
    if (b->failed)
        return;
    memcpy(b->data + b->len, s, len);
    b->len += len;
    b->data[b->len] = '\0';
}

static void
buf_printf(struct buf *b, const char *fmt, ...)
{
    char tmp[64];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);

    if (n < 0 || (size_t)n >= sizeof(tmp)) {
        b->failed = true;
        return;
    }
    buf_append(b, tmp, (size_t)n);
}

/* A JSON string. Control characters, which a terminal title can carry,
 * are written as \u escapes; other bytes pass through. */
static void
buf_json_string(struct buf *b, const char *s)
{
    buf_append(b, "\"", 1);
    for (const char *p = s != NULL ? s : ""; *p != '\0'; p++) {
        const unsigned char c = (unsigned char)*p;
        if (c == '"')
            buf_append(b, "\\\"", 2);
        else if (c == '\\')
            buf_append(b, "\\\\", 2);
        else if (c < 0x20 || c == 0x7f)
            buf_printf(b, "\\u%04x", c);
        else
            buf_append(b, p, 1);
    }
    buf_append(b, "\"", 1);
}

char *
agent_report_json(long pid, const struct agent_report_entry *entries,
                  size_t count)
{
    struct buf b = {0};

    buf_printf(&b, "{\"pid\":%ld,\"agents\":[", pid);
    for (size_t i = 0; i < count; i++) {
        const struct agent_report_entry *e = &entries[i];
        buf_printf(&b, "%s{\"id\":%" PRIu32 ",\"agent\":", i > 0 ? "," : "",
                   e->id);
        buf_json_string(&b, e->agent);
        buf_printf(&b, ",\"color\":\"#%06" PRIx32 "\",\"state\":\"%s\"",
                   e->color & 0xffffff,
                   e->state == AGENT_REPORT_DONE ? "done" : "working");
        buf_printf(&b, ",\"since\":%" PRId64 ",\"title\":", e->since);
        buf_json_string(&b, e->title);
        buf_append(&b, ",\"window\":", 10);
        buf_json_string(&b, e->window);
        buf_printf(&b, ",\"shown\":%s}", e->shown ? "true" : "false");
    }
    buf_append(&b, "]}\n", 3);

    if (b.failed) {
        free(b.data);
        return NULL;
    }
    return b.data;
}

/* "<prefix><id>", the id in decimal */
static bool
parse_id_command(const char *prefix, const char *line, size_t len,
                 uint32_t *id)
{
    const size_t prefix_len = strlen(prefix);

    if (len <= prefix_len || memcmp(line, prefix, prefix_len) != 0)
        return false;

    uint64_t value = 0;
    for (size_t i = prefix_len; i < len; i++) {
        if (line[i] < '0' || line[i] > '9')
            return false;
        value = value * 10 + (uint64_t)(line[i] - '0');
        if (value > UINT32_MAX)
            return false;
    }

    *id = (uint32_t)value;
    return true;
}

bool
agent_report_parse_focus(const char *line, size_t len, uint32_t *id)
{
    return parse_id_command("focus ", line, len, id);
}

bool
agent_report_parse_seen(const char *line, size_t len, uint32_t *id)
{
    return parse_id_command("seen ", line, len, id);
}

bool
agent_report_parse_run(const char *line, size_t len, char *path,
                       size_t path_size)
{
    static const char prefix[] = "run ";
    const size_t prefix_len = sizeof(prefix) - 1;

    if (len <= prefix_len || memcmp(line, prefix, prefix_len) != 0)
        return false;

    const char *p = line + prefix_len;
    const size_t p_len = len - prefix_len;
    if (p[0] != '/' || p_len >= path_size)
        return false;

    for (size_t i = 0; i < p_len; i++) {
        /* Printable ASCII without spaces: no quoting needed anywhere */
        if (p[i] <= ' ' || p[i] > '~')
            return false;
    }

    memcpy(path, p, p_len);
    path[p_len] = '\0';
    return true;
}
