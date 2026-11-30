#ifndef TEXT_H
#define TEXT_H

/* number of whitespace-separated words in s */
int count_words(const char *s);

/* lowercase s into a new buffer; free it with free() */
char *to_lower(const char *s);

#endif
