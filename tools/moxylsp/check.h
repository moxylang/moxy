#ifndef CHECK_H
#define CHECK_H

#include "json.h"

/* run `moxy check` on the buffer and turn its report into LSP diagnostics */
JsonNode *run_diagnostics(const char *uri, const char *content, const char *moxy);

#endif
