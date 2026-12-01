/* the macros a C library header puts around its declarations (cJSON.h style) */
#ifndef LIBAPI_H
#define LIBAPI_H

#include <stddef.h>

#define LIB_PUBLIC(type) __attribute__((visibility("default"))) type
#define LIB_CDECL

typedef int lib_bool;

typedef struct lib_item {
    struct lib_item *next;
    int value;
} lib_item;

#define lib_each(element, first) for (element = (first); element != NULL; element = element->next)

LIB_PUBLIC(lib_bool) lib_positive(const lib_item *const item);
LIB_PUBLIC(lib_item *) lib_last(lib_item *first);

#endif
