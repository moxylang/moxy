#ifndef NAV_H
#define NAV_H

#include "json.h"

/* navigation over the lexical model in scan.h; positions are LSP (line, UTF-16 column) */
JsonNode *nav_definition(const char *uri, int line, int ch);
JsonNode *nav_references(const char *uri, int line, int ch, int with_decl);
JsonNode *nav_prepare_rename(const char *uri, int line, int ch);
JsonNode *nav_rename(const char *uri, int line, int ch, const char *name);
const char *nav_hover(const char *uri, int line, int ch);
/* message for the last NULL result of a nav_ function that failed (as opposed to found nothing) */
const char *nav_error(void);

#endif
