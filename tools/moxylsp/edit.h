#ifndef EDIT_H
#define EDIT_H

#include "json.h"

/* whole-document edits from `moxy fmt`; NULL (see edit_error) when the formatter fails */
JsonNode *edit_format(const char *uri, const char *content, const char *moxy);
/* `: type` hints for auto declarations in lines [first, last], from `moxy check --types` */
JsonNode *edit_inlay(const char *uri, const char *content, const char *moxy, int first, int last);
/* quick fixes for the compiler's mechanical `help:` suggestions among the given diagnostics */
JsonNode *edit_actions(const char *uri, const char *content, JsonNode *diagnostics);
const char *edit_error(void);

#endif
