#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../agent-report.h"

#define CHECK(condition)                                                  \
    do {                                                                  \
        if (!(condition)) {                                               \
            fprintf(stderr, "%s:%d: check failed: %s\n",                 \
                    __FILE__, __LINE__, #condition);                       \
            return false;                                                 \
        }                                                                 \
    } while (0)

static bool
json_is(const struct agent_report_entry *entries, size_t count,
        const char *expected)
{
    char *json = agent_report_json(1234, entries, count);
    const bool ok = json != NULL && strcmp(json, expected) == 0;
    if (!ok)
        fprintf(stderr, "got:      %s\nexpected: %s\n", json, expected);
    free(json);
    return ok;
}

static bool
test_empty(void)
{
    CHECK(json_is(NULL, 0, "{\"pid\":1234,\"agents\":[]}\n"));
    return true;
}

static bool
test_entries(void)
{
    const struct agent_report_entry entries[] = {
        {.id = 3, .agent = "claude", .color = 0xd97757,
         .state = AGENT_REPORT_WORKING, .since = 1764850000123,
         .title = "Fix the bar", .window = "foot-1234-1", .shown = true},
        {.id = 12, .agent = "codex", .color = 0x10a37f,
         .state = AGENT_REPORT_DONE, .since = 1764850001000,
         .title = NULL, .window = NULL},
    };
    CHECK(json_is(entries, 2,
        "{\"pid\":1234,\"agents\":["
        "{\"id\":3,\"agent\":\"claude\",\"color\":\"#d97757\","
        "\"state\":\"working\",\"since\":1764850000123,"
        "\"title\":\"Fix the bar\",\"window\":\"foot-1234-1\",\"shown\":true},"
        "{\"id\":12,\"agent\":\"codex\",\"color\":\"#10a37f\","
        "\"state\":\"done\",\"since\":1764850001000,"
        "\"title\":\"\",\"window\":\"\",\"shown\":false}"
        "]}\n"));
    return true;
}

static bool
test_escaping(void)
{
    /* A title is whatever the program in the terminal sent */
    const struct agent_report_entry entry = {
        .id = 1, .agent = "agy", .color = 0x1a73e8,
        .state = AGENT_REPORT_DONE, .since = 5,
        .title = "a \"quoted\" \\ path\twith\x1b[0m \x7f é",
        .window = "w",
    };
    CHECK(json_is(&entry, 1,
        "{\"pid\":1234,\"agents\":["
        "{\"id\":1,\"agent\":\"agy\",\"color\":\"#1a73e8\","
        "\"state\":\"done\",\"since\":5,"
        "\"title\":\"a \\\"quoted\\\" \\\\ path\\u0009with\\u001b[0m "
        "\\u007f é\",\"window\":\"w\",\"shown\":false}"
        "]}\n"));
    return true;
}

static bool
test_long_title(void)
{
    /* Longer than the initial buffer, so it has to grow */
    char title[1000];
    memset(title, 'x', sizeof(title) - 1);
    title[sizeof(title) - 1] = '\0';

    const struct agent_report_entry entry = {
        .id = 1, .agent = "claude", .color = 0, .title = title};
    char *json = agent_report_json(1, &entry, 1);
    CHECK(json != NULL);
    CHECK(strstr(json, title) != NULL);
    CHECK(strcmp(json + strlen(json) - 18, ",\"shown\":false}]}\n") == 0);
    free(json);
    return true;
}

static bool
focus_is(const char *line, uint32_t expected)
{
    uint32_t id = 0;
    return agent_report_parse_focus(line, strlen(line), &id) &&
        id == expected;
}

static bool
rejected(const char *line)
{
    uint32_t id = 77;
    return !agent_report_parse_focus(line, strlen(line), &id) && id == 77;
}

static bool
test_parse_focus(void)
{
    CHECK(focus_is("focus 0", 0));
    CHECK(focus_is("focus 42", 42));
    CHECK(focus_is("focus 4294967295", UINT32_MAX));

    CHECK(rejected(""));
    CHECK(rejected("focus"));
    CHECK(rejected("focus "));
    CHECK(rejected("focus -1"));
    CHECK(rejected("focus 1 2"));
    CHECK(rejected("focus 4294967296"));
    CHECK(rejected("focus 99999999999999999999999"));
    CHECK(rejected("Focus 1"));
    CHECK(rejected("close 1"));
    return true;
}

static bool
run_is(const char *line, const char *expected)
{
    char path[32] = "untouched";
    return agent_report_parse_run(line, strlen(line), path, sizeof(path)) &&
        strcmp(path, expected) == 0;
}

static bool
run_rejected(const char *line)
{
    char path[32] = "untouched";
    return !agent_report_parse_run(line, strlen(line), path, sizeof(path)) &&
        strcmp(path, "untouched") == 0;
}

static bool
test_parse_run(void)
{
    CHECK(run_is("run /x", "/x"));
    CHECK(run_is("run /run/user/1000/a-b_c.sh", "/run/user/1000/a-b_c.sh"));
    /* 31 bytes is the most a 32-byte buffer holds */
    CHECK(run_is("run /aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
                 "/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));

    CHECK(run_rejected("run /aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
    CHECK(run_rejected(""));
    CHECK(run_rejected("run"));
    CHECK(run_rejected("run "));
    CHECK(run_rejected("run x"));
    CHECK(run_rejected("run ./x"));
    CHECK(run_rejected("run /a b"));
    CHECK(run_rejected("run /a\tb"));
    CHECK(run_rejected("run /a\x7f"));
    CHECK(run_rejected("run /\xc3\xa9"));
    CHECK(run_rejected("Run /x"));
    CHECK(run_rejected("focus 1"));
    return true;
}

static bool
seen_is(const char *line, uint32_t expected)
{
    uint32_t id = 0;
    return agent_report_parse_seen(line, strlen(line), &id) &&
        id == expected;
}

static bool
seen_rejected(const char *line)
{
    uint32_t id = 77;
    return !agent_report_parse_seen(line, strlen(line), &id) && id == 77;
}

static bool
test_parse_seen(void)
{
    CHECK(seen_is("seen 0", 0));
    CHECK(seen_is("seen 42", 42));
    CHECK(seen_is("seen 4294967295", UINT32_MAX));

    CHECK(seen_rejected(""));
    CHECK(seen_rejected("seen"));
    CHECK(seen_rejected("seen "));
    CHECK(seen_rejected("seen x"));
    CHECK(seen_rejected("seen 4294967296"));
    CHECK(seen_rejected("seen 1 "));
    CHECK(seen_rejected("focus 1"));
    CHECK(rejected("seen 1"));
    return true;
}

int
main(void)
{
    return test_empty() && test_entries() && test_escaping() &&
        test_long_title() && test_parse_focus() && test_parse_run() &&
        test_parse_seen()
        ? 0 : 1;
}
