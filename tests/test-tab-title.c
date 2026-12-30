#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "../tab-title.h"

#define CHECK(condition)                                                  \
    do {                                                                  \
        if (!(condition)) {                                               \
            fprintf(stderr, "%s:%d: check failed: %s\n",                 \
                    __FILE__, __LINE__, #condition);                       \
            return false;                                                 \
        }                                                                 \
    } while (0)

static bool
topic_is(const char *title, const char *expected)
{
    const char *topic = tab_title_topic(title);
    return topic != NULL && strcmp(topic, expected) == 0;
}

static bool
test_status_glyphs_stripped(void)
{
    /* Spinner and idle marks in front of the topic */
    CHECK(topic_is("◐ Local AI for tab naming", "Local AI for tab naming"));
    CHECK(topic_is("✳ Claude Code", "Claude Code"));
    CHECK(topic_is("⠋ · Building", "Building"));
    CHECK(topic_is("✳️ Topic", "Topic"));
    CHECK(topic_is("\U0001f916 Fix bug", "Fix bug"));
    CHECK(topic_is("* - Topic", "Topic"));
    CHECK(topic_is("  Topic", "Topic"));
    return true;
}

static bool
test_titles_kept(void)
{
    const char *plain = "vim main.c";
    CHECK(tab_title_topic(plain) == plain);

    /* A leading word with any letter or digit is part of the topic */
    CHECK(topic_is("~/git/foot", "~/git/foot"));
    CHECK(topic_is("#12 crash", "#12 crash"));
    CHECK(topic_is("Éclair recipe", "Éclair recipe"));
    CHECK(topic_is("日本語", "日本語"));
    return true;
}

static bool
test_no_topic(void)
{
    CHECK(tab_title_topic("") == NULL);
    CHECK(tab_title_topic("   ") == NULL);
    CHECK(tab_title_topic("◐") == NULL);
    CHECK(tab_title_topic("* - ·") == NULL);
    return true;
}

static bool
test_busy(void)
{
    CHECK(tab_title_busy("◐ Claude Code"));
    CHECK(tab_title_busy("◑ Fix the bar"));
    CHECK(tab_title_busy("  ⠋ Building"));
    CHECK(tab_title_busy("◴"));

    CHECK(!tab_title_busy("✳ Fix the bar"));
    CHECK(!tab_title_busy("Claude Code"));
    CHECK(!tab_title_busy("⠀ blank braille"));
    CHECK(!tab_title_busy(""));
    CHECK(!tab_title_busy(NULL));
    return true;
}

int
main(void)
{
    return test_busy() && test_status_glyphs_stripped() && test_titles_kept() &&
        test_no_topic() ? 0 : 1;
}
