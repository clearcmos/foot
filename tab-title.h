#pragma once

/* Programs that set the terminal title often put a status glyph in front
 * of it, such as a spinner or an idle mark. Returns a pointer into `title`
 * past every leading word made only of symbols and punctuation, or NULL
 * when no word with a letter or digit remains. Words are separated by
 * spaces or tabs. */
const char *tab_title_topic(const char *title);
