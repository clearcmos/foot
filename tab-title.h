#pragma once

#include <stdbool.h>

/* Programs that set the terminal title often put a status glyph in front
 * of it, such as a spinner or an idle mark. Returns a pointer into `title`
 * past every leading word made only of symbols and punctuation, or NULL
 * when no word with a letter or digit remains. Words are separated by
 * spaces or tabs. */
const char *tab_title_topic(const char *title);

/* The title's leading glyph is a spinner frame: a quarter circle
 * (U+25D0-25D3, U+25F4-25F7) or a braille dot pattern (U+2801-28FF).
 * Claude Code spins one in front of its title for a whole turn, pauses in
 * output included, and puts its idle mark (U+2733) there when the turn
 * ends; Codex's spinner title item is braille. */
bool tab_title_busy(const char *title);
