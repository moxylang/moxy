#ifndef CHECK_H
#define CHECK_H

#include "json.h"

/* run `moxy check` on the buffer and turn its report into LSP diagnostics */
JsonNode *run_diagnostics(const char *uri, const char *content, const char *moxy);

/* a line of moxy's report: 1 error, 2 warning, 3 note, 0 not a diagnostic header.
   `code` (8 bytes) gets the code in brackets, as in error[E0412], or stays as it was */
int header(const char *line, char *code);

#endif
