#ifndef SCAN_H
#define SCAN_H

/* a small lexical model of one .mxy source: tokens plus the names declared in it.
   The server has no AST (it shells out to the compiler for anything typed), so
   navigation works on this model: declarations, their scopes, and name lookup. */

enum { TK_ID, TK_NUM, TK_STR, TK_CHR, TK_PUNCT };
enum { DK_TYPE, DK_FUNC, DK_METHOD, DK_VAR, DK_VARIANT, DK_MACRO, DK_FIELD, DK_NS, DK_LOCAL, DK_PARAM };

typedef struct {
    int kind;
    int start, end; /* byte offsets */
} Tok;

typedef struct {
    int tok;       /* token index of the declared name */
    int kind;
    int from, to;  /* scope as token indices; -1 for file wide */
    int has_body;
} Decl;

typedef struct {
    char *text;
    int len;
    Tok *toks;
    int ntoks, cap;
    int *match;    /* partner token of ( [ { ) ] }, or -1 */
    int *lines;    /* byte offset of each line start */
    int nlines;
    Decl *decls;
    int ndecls, dcap;
    char **incs;   /* quoted #include paths */
    int ninc;
} Scan;

Scan *scan_new(const char *text);
void scan_free(Scan *s);

int scan_is(const Scan *s, int tok, const char *punct_or_word);
int scan_tok_eq(const Scan *s, int tok, const char *name);
char *scan_tok_text(const Scan *s, int tok);
int scan_tok_at(const Scan *s, int byte);          /* token containing a byte offset, or -1 */
int scan_reserved(const char *word);

/* LSP position (line, UTF-16 column) <-> byte offset */
int scan_offset(const Scan *s, int line, int ch);
void scan_position(const Scan *s, int offset, int *line, int *ch);

/* ---- units: a document plus the files it includes ---- */

typedef struct {
    char *path;
    Scan *sc;
} Unit;

typedef struct {
    Unit *u;
    int n, cap;
} Units;

typedef struct {
    int unit, tok, kind;
    int member;    /* 1 when resolved by member name only (fields, methods) */
    int ambiguous; /* member name declared more than once */
} Def;

char *uri_path(const char *uri);
char *path_canon(const char *path);
const char *doc_uri_for_path(const char *path);
char *path_uri(const char *path);

void units_free(Units *us);
/* load the document (from the open-document store when present) and what it includes */
int units_load(Units *us, const char *path);
int units_find(const Units *us, const char *path);
Def scan_resolve(const Units *us, int unit, int tok);
int def_same(const Units *us, Def a, const Units *bs, Def b);
const char *def_name_path(const Units *us, Def d);

#endif
