#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nav.h"
#include "scan.h"

static char errbuf[256];

const char *nav_error(void) { return errbuf; }

static JsonNode *jpos(const Scan *s, int offset) {
    int line, ch;
    scan_position(s, offset, &line, &ch);
    JsonNode *p = json_object();
    json_object_set(p, "line", json_int(line));
    json_object_set(p, "character", json_int(ch));
    return p;
}

static JsonNode *jrange(const Scan *s, int a, int b) {
    JsonNode *r = json_object();
    json_object_set(r, "start", jpos(s, a));
    json_object_set(r, "end", jpos(s, b));
    return r;
}

static JsonNode *jtokrange(const Scan *s, int tok) { return jrange(s, s->toks[tok].start, s->toks[tok].end); }

static const char *uri_for(const char *path) {
    const char *open = doc_uri_for_path(path);
    if (open) return open;
    return NULL;
}

static JsonNode *jlocation(const char *path, const Scan *s, int tok) {
    JsonNode *l = json_object();
    const char *open = uri_for(path);
    if (open) json_object_set(l, "uri", json_string(open));
    else {
        char *u = path_uri(path);
        json_object_set(l, "uri", json_string(u));
        free(u);
    }
    json_object_set(l, "range", jtokrange(s, tok));
    return l;
}

typedef struct {
    Units us;
    int unit;
    int tok;
    Def def;
} Target;

static void target_free(Target *t) { units_free(&t->us); }

/* the identifier under the cursor, also when the cursor sits just past it */
static int target_open(Target *t, const char *uri, int line, int ch) {
    memset(t, 0, sizeof(*t));
    char *p = uri_path(uri);
    t->unit = units_load(&t->us, p);
    free(p);
    t->tok = -1;
    t->def = (Def){-1, -1, -1, 0, 0};
    if (t->unit < 0) return 0;
    const Scan *s = t->us.u[t->unit].sc;
    int off = scan_offset(s, line, ch);
    int tok = scan_tok_at(s, off);
    if ((tok < 0 || s->toks[tok].kind != TK_ID) && off > 0) tok = scan_tok_at(s, off - 1);
    if (tok < 0 || s->toks[tok].kind != TK_ID) return 0;
    t->tok = tok;
    t->def = scan_resolve(&t->us, t->unit, tok);
    return t->def.unit >= 0;
}

static void push_member_decls(const Target *t, JsonNode *out) {
    const Scan *me = t->us.u[t->unit].sc;
    for (int u = 0; u < t->us.n; u++) {
        const Scan *s = t->us.u[u].sc;
        for (int i = 0; i < s->ndecls; i++) {
            int k = s->decls[i].kind;
            if (k != DK_FIELD && k != DK_METHOD) continue;
            int a = s->toks[s->decls[i].tok].start, n = s->toks[s->decls[i].tok].end - a;
            int b = me->toks[t->def.tok >= 0 ? t->tok : 0].start;
            (void)b;
            char *want = scan_tok_text(t->us.u[t->def.unit].sc, t->def.tok);
            if ((int)strlen(want) == n && strncmp(s->text + a, want, (size_t)n) == 0)
                json_array_push(out, jlocation(t->us.u[u].path, s, s->decls[i].tok));
            free(want);
        }
    }
}

JsonNode *nav_definition(const char *uri, int line, int ch) {
    Target t;
    if (!target_open(&t, uri, line, ch)) { target_free(&t); return json_null(); }
    JsonNode *out;
    if (t.def.member && t.def.ambiguous) {
        out = json_array();
        push_member_decls(&t, out);
    } else {
        out = jlocation(t.us.u[t.def.unit].path, t.us.u[t.def.unit].sc, t.def.tok);
    }
    target_free(&t);
    return out;
}

/* file names reachable from the document and from every open document */
static void gather_files(const Target *t, char ***files, int *n) {
    for (int u = 0; u < t->us.n; u++) {
        *files = realloc(*files, (size_t)(*n + 1) * sizeof(char *));
        (*files)[(*n)++] = strdup(t->us.u[u].path);
    }
    for (int d = 0; d < doc_count(); d++) {
        char *raw = uri_path(doc_uri_at(d));
        char *p = path_canon(raw);
        free(raw);
        Units tmp = {0};
        units_load(&tmp, p);
        for (int u = 0; u < tmp.n; u++) {
            int seen = 0;
            for (int k = 0; k < *n && !seen; k++) seen = strcmp((*files)[k], tmp.u[u].path) == 0;
            if (seen) continue;
            *files = realloc(*files, (size_t)(*n + 1) * sizeof(char *));
            (*files)[(*n)++] = strdup(tmp.u[u].path);
        }
        units_free(&tmp);
        free(p);
    }
}

typedef struct {
    char *path;
    int a, b;
} Hit;

/* every token that resolves to the target's declaration */
static Hit *find_hits(const Target *t, int with_decl, int *count) {
    char **files = NULL;
    int nfiles = 0;
    gather_files(t, &files, &nfiles);
    char *name = scan_tok_text(t->us.u[t->def.unit].sc, t->def.tok);
    int nlen = (int)strlen(name);
    Hit *hits = NULL;
    int n = 0;
    for (int f = 0; f < nfiles; f++) {
        Units fu = {0};
        int ui = units_load(&fu, files[f]);
        if (ui < 0) { units_free(&fu); continue; }
        const Scan *s = fu.u[ui].sc;
        for (int k = 0; k < s->ntoks; k++) {
            if (s->toks[k].kind != TK_ID || s->toks[k].end - s->toks[k].start != nlen) continue;
            if (strncmp(s->text + s->toks[k].start, name, (size_t)nlen) != 0) continue;
            Def d = scan_resolve(&fu, ui, k);
            if (!def_same(&t->us, t->def, &fu, d)) continue;
            if (!with_decl) {
                int is_decl = 0;
                for (int i = 0; i < s->ndecls; i++) if (s->decls[i].tok == k) is_decl = 1;
                if (is_decl) continue;
            }
            hits = realloc(hits, (size_t)(n + 1) * sizeof(Hit));
            hits[n++] = (Hit){strdup(fu.u[ui].path), s->toks[k].start, s->toks[k].end};
        }
        units_free(&fu);
    }
    for (int f = 0; f < nfiles; f++) free(files[f]);
    free(files);
    free(name);
    *count = n;
    return hits;
}

static void hits_free(Hit *h, int n) {
    for (int i = 0; i < n; i++) free(h[i].path);
    free(h);
}

/* build a Location for a hit by loading its file */
static JsonNode *hit_location(const Hit *h) {
    Units u = {0};
    int ui = units_load(&u, h->path);
    JsonNode *l = json_object();
    if (ui < 0) { units_free(&u); return l; }
    const char *open = uri_for(h->path);
    if (open) json_object_set(l, "uri", json_string(open));
    else {
        char *s = path_uri(h->path);
        json_object_set(l, "uri", json_string(s));
        free(s);
    }
    json_object_set(l, "range", jrange(u.u[ui].sc, h->a, h->b));
    units_free(&u);
    return l;
}

JsonNode *nav_references(const char *uri, int line, int ch, int with_decl) {
    Target t;
    if (!target_open(&t, uri, line, ch)) { target_free(&t); return json_null(); }
    int n;
    Hit *hits = find_hits(&t, with_decl, &n);
    JsonNode *out = json_array();
    for (int i = 0; i < n; i++) json_array_push(out, hit_location(&hits[i]));
    hits_free(hits, n);
    target_free(&t);
    return out;
}

static int valid_name(const char *n) {
    if (!n || !*n || !(isalpha((unsigned char)*n) || *n == '_')) return 0;
    for (const char *p = n; *p; p++)
        if (!isalnum((unsigned char)*p) && *p != '_') return 0;
    return !scan_reserved(n);
}

static int renamable(const Target *t) {
    int k = t->def.kind;
    if (t->def.member && t->def.ambiguous) {
        snprintf(errbuf, sizeof errbuf, "field or method name is declared more than once; rename it by hand");
        return 0;
    }
    if (k == DK_MACRO) {
        snprintf(errbuf, sizeof errbuf, "macros are not renamed");
        return 0;
    }
    return 1;
}

JsonNode *nav_prepare_rename(const char *uri, int line, int ch) {
    Target t;
    errbuf[0] = '\0';
    if (!target_open(&t, uri, line, ch)) {
        snprintf(errbuf, sizeof errbuf, "nothing to rename here");
        target_free(&t);
        return NULL;
    }
    if (!renamable(&t)) { target_free(&t); return NULL; }
    const Scan *s = t.us.u[t.unit].sc;
    JsonNode *r = json_object();
    char *name = scan_tok_text(s, t.tok);
    json_object_set(r, "range", jtokrange(s, t.tok));
    json_object_set(r, "placeholder", json_string(name));
    free(name);
    target_free(&t);
    return r;
}

JsonNode *nav_rename(const char *uri, int line, int ch, const char *name) {
    Target t;
    errbuf[0] = '\0';
    if (!valid_name(name)) {
        snprintf(errbuf, sizeof errbuf, "'%s' is not a valid new name", name ? name : "");
        return NULL;
    }
    if (!target_open(&t, uri, line, ch)) {
        snprintf(errbuf, sizeof errbuf, "nothing to rename here");
        target_free(&t);
        return NULL;
    }
    if (!renamable(&t)) { target_free(&t); return NULL; }
    int n;
    Hit *hits = find_hits(&t, 1, &n);
    JsonNode *changes = json_object();
    for (int i = 0; i < n; i++) {
        JsonNode *loc = hit_location(&hits[i]);
        const char *u = json_string_val(json_object_get(loc, "uri"));
        JsonNode *list = json_object_get(changes, u);
        if (!list) {
            list = json_array();
            json_object_set(changes, u, list);
            list = json_object_get(changes, u);
        }
        JsonNode *edit = json_object();
        json_object_set(edit, "range", json_clone(json_object_get(loc, "range")));
        json_object_set(edit, "newText", json_string(name));
        json_array_push(list, edit);
        json_free(loc);
    }
    hits_free(hits, n);
    JsonNode *we = json_object();
    json_object_set(we, "changes", changes);
    target_free(&t);
    return we;
}

static const char *kind_word(int k) {
    switch (k) {
    case DK_TYPE: return "type";
    case DK_FUNC: return "function";
    case DK_METHOD: return "method";
    case DK_VAR: return "variable";
    case DK_VARIANT: return "variant";
    case DK_MACRO: return "macro";
    case DK_FIELD: return "field";
    case DK_NS: return "namespace";
    case DK_PARAM: return "parameter";
    default: return "local";
    }
}

/* the declaring source line, for hover on names the server knows */
const char *nav_hover(const char *uri, int line, int ch) {
    static char out[600];
    Target t;
    out[0] = '\0';
    if (!target_open(&t, uri, line, ch)) { target_free(&t); return NULL; }
    const Scan *d = t.us.u[t.def.unit].sc;
    int l, c;
    scan_position(d, d->toks[t.def.tok].start, &l, &c);
    int a = d->lines[l], b = a;
    while (b < d->len && d->text[b] != '\n') b++;
    while (a < b && (d->text[a] == ' ' || d->text[a] == '\t')) a++;
    int len = b - a;
    if (len > 300) len = 300;
    snprintf(out, sizeof out, "*%s*\n\n```c\n%.*s\n```", kind_word(t.def.kind), len, d->text + a);
    target_free(&t);
    return out;
}
