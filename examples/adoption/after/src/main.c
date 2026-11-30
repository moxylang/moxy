#include <stdio.h>
#include <stdlib.h>

#include "text.h"

int main(void) {
    const char *line = "The Quick  Brown Fox";
    char *lower = to_lower(line);
    printf("%d words: %s\n", count_words(line), lower);
    free(lower);
    return 0;
}
