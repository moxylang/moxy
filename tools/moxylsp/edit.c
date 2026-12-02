#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "check.h"
#include "edit.h"
#include "proc.h"
#include "scan.h"

static char errbuf[256];

const char *edit_error(void) { return errbuf; }

static JsonNode *pos(const Scan *s, int offset) {
    int l, c;
    scan_position(s, offset, &l, &c);
    JsonNode *p = json_object();
    json_object_set(p, "line", json_int(l));
    json_object_set(p, "character", json_int(c));
    return p;
}

static JsonNode *range(const Scan *s, int a, int b) {
    JsonNode *r = json_object();
    json_object_set(r, "start", pos(s, a));
    json_object_set(r, "end", pos(s, b));
    return r;
}

static JsonNode *text_edit(const Scan *s, int a, int b, const char *text) {
    JsonNode *e = json_object();
    json_object_set(e, "range", range(s, a, b));
    json_object_set(e, "newText", json_string(text));
    return e;
}

JsonNode *edit_format(const char *uri, const char *content, const char *moxy) {
    errbuf[0] = '\0';
    char *tmp = proc_tmp(uri, content);
    if (!tmp) {
        snprintf(errbuf, sizeof errbuf, "cannot write a temporary file");
        return NULL;
    }
    char *qm = proc_quote(moxy), *qt = proc_quote(tmp);
    char *cmd = malloc(strlen(qm) + strlen(qt) + 48);
    /* the formatter rewrites whatever it is given, so refuse source that does not parse */
    sprintf(cmd, "NO_COLOR=1 %s check %s 2>&1", qm, qt);
    char *report = proc_run(cmd, NULL);
    /* lexing and syntax errors are E01xx and E02xx */
    int broken = 0;
    for (char *line = report; line && *line && !broken;) {
        char code[8] = "";
        if (header(line, code) == 1) broken = strncmp(code, "E01", 3) == 0 || strncmp(code, "E02", 3) == 0;
        line = strchr(line, '\n');
        if (line) line++;
    }
    if (broken) {
        snprintf(errbuf, sizeof errbuf, "not formatting: the file has a syntax error");
        unlink(tmp);
        free(report);
        free(qm);
        free(qt);
        free(cmd);
        free(tmp);
        return NULL;
    }
    free(report);
    sprintf(cmd, "%s fmt %s 2>&1", qm, qt);
    int status = 0;
    char *log = proc_run(cmd, &status);
    char *out = status == 0 ? proc_read(tmp) : NULL;
    unlink(tmp);
    JsonNode *result = NULL;
    if (!out || (!*out && *content)) {
        snprintf(errbuf, sizeof errbuf, "moxy fmt failed");
    } else if (strcmp(out, content) == 0) {
        result = json_array();
    } else {
        Scan *s = scan_new(content);
        result = json_array();
        json_array_push(result, text_edit(s, 0, s->len, out));
        scan_free(s);
    }
    free(log);
    free(out);
    free(qm);
    free(qt);
    free(cmd);
    free(tmp);
    return result;
}

/* "type <path>:<line>:<col> <name> <type>" */
static int parse_type_line(const char *line, const char *base, int *ln, int *col, char *name, char *type) {
    if (strncmp(line, "type ", 5) != 0) return 0;
    const char *p = line + 5;
    for (const char *c = p; *c; c++) {
        if (*c != ':' || !isdigit((unsigned char)c[1])) continue;
        char *e1, *e2;
        long l = strtol(c + 1, &e1, 10);
        if (*e1 != ':') continue;
        long k = strtol(e1 + 1, &e2, 10);
        if (*e2 != ' ') continue;
        char path[1024];
        size_t pl = (size_t)(c - p);
        if (pl >= sizeof path) return 0;
        memcpy(path, p, pl);
        path[pl] = '\0';
        if (strcmp(proc_base(path), base) != 0) return 0;
        if (sscanf(e2 + 1, "%255s %255[^\n]", name, type) != 2) return 0;
        *ln = (int)l - 1;
        *col = (int)k - 1;
        return 1;
    }
    return 0;
}

JsonNode *edit_inlay(const char *uri, const char *content, const char *moxy, int first, int last) {
    JsonNode *hints = json_array();
    char *tmp = proc_tmp(uri, content);
    if (!tmp) return hints;
    char *qm = proc_quote(moxy), *qt = proc_quote(tmp);
    char *cmd = malloc(strlen(qm) + strlen(qt) + 48);
    sprintf(cmd, "%s check --types %s 2>/dev/null", qm, qt);
    char *out = proc_run(cmd, NULL);
    unlink(tmp);
    Scan *s = scan_new(content);
    for (char *line = strtok(out, "\n"); line; line = strtok(NULL, "\n")) {
        int ln, col;
        char name[256], type[256];
        if (!parse_type_line(line, proc_base(tmp), &ln, &col, name, type)) continue;
        if (ln < first || ln > last) continue;
        int off = scan_offset(s, ln, 0);
        /* the compiler's column is in bytes; walk it forward from the line start */
        off += col + (int)strlen(name);
        JsonNode *h = json_object();
        json_object_set(h, "position", pos(s, off));
        char label[300];
        snprintf(label, sizeof label, ": %s", type);
        json_object_set(h, "label", json_string(label));
        json_object_set(h, "kind", json_int(1));
        json_array_push(hints, h);
    }
    scan_free(s);
    free(out);
    free(qm);
    free(qt);
    free(cmd);
    free(tmp);
    return hints;
}

/* ---- code actions ---- */

static JsonNode *action(const char *uri, const char *title, JsonNode *diag, JsonNode *edit) {
    JsonNode *a = json_object();
    json_object_set(a, "title", json_string(title));
    json_object_set(a, "kind", json_string("quickfix"));
    JsonNode *ds = json_array();
    json_array_push(ds, json_clone(diag));
    json_object_set(a, "diagnostics", ds);
    JsonNode *list = json_array();
    json_array_push(list, edit);
    JsonNode *changes = json_object();
    json_object_set(changes, uri, list);
    JsonNode *we = json_object();
    json_object_set(we, "changes", changes);
    json_object_set(a, "edit", we);
    return a;
}

static int range_offsets(const Scan *s, JsonNode *range, int *a, int *b) {
    JsonNode *st = json_object_get(range, "start"), *en = json_object_get(range, "end");
    if (!st || !en) return 0;
    *a = scan_offset(s, json_int_val(json_object_get(st, "line")), json_int_val(json_object_get(st, "character")));
    *b = scan_offset(s, json_int_val(json_object_get(en, "line")), json_int_val(json_object_get(en, "character")));
    return 1;
}

static int is_word(const char *t, int n) {
    if (n <= 0) return 0;
    for (int i = 0; i < n; i++)
        if (!isalnum((unsigned char)t[i]) && t[i] != '_') return 0;
    return 1;
}

JsonNode *edit_actions(const char *uri, const char *content, JsonNode *diagnostics) {
    JsonNode *out = json_array();
    if (!diagnostics) return out;
    Scan *s = scan_new(content);
    for (int i = 0; i < json_array_len(diagnostics); i++) {
        JsonNode *d = json_array_get(diagnostics, i);
        const char *msg = json_string_val(json_object_get(d, "message"));
        JsonNode *rng = json_object_get(d, "range");
        int a, b;
        if (!msg || !rng || !range_offsets(s, rng, &a, &b)) continue;
        const char *help = strstr(msg, "\nhelp: ");
        if (!help) continue;
        help += 7;
        if (strncmp(help, "add ';' at the end", 18) == 0) {
            json_array_push(out, action(uri, "Add ';'", d, text_edit(s, a, a, ";")));
        } else if (strncmp(help, "unclosed '", 10) == 0 && strstr(help, "add '")) {
            const char *q = strstr(help, "add '") + 5;
            char c[2] = {q[0], 0};
            char title[32];
            snprintf(title, sizeof title, "Add '%c'", q[0]);
            json_array_push(out, action(uri, title, d, text_edit(s, a, a, c)));
        } else if (strncmp(help, "did you mean '", 14) == 0) {
            const char *n = help + 14;
            const char *e = strchr(n, '\'');
            if (!e || !is_word(s->text + a, b - a)) continue;
            char name[128];
            snprintf(name, sizeof name, "%.*s", (int)(e - n), n);
            char title[160];
            snprintf(title, sizeof title, "Change to '%s'", name);
            json_array_push(out, action(uri, title, d, text_edit(s, a, b, name)));
        } else if (strncmp(help, "make it weak: ", 14) == 0) {
            /* a strong reference cycle: qualify the field's declaration */
            int start = a;
            while (start > 0 && !strchr(";{}\n", s->text[start - 1])) start--;
            while (start < a && (s->text[start] == ' ' || s->text[start] == '\t')) start++;
            json_array_push(out, action(uri, "Make the field weak", d, text_edit(s, start, start, "weak ")));
            json_array_push(out, action(uri, "Keep the field strong", d, text_edit(s, start, start, "strong ")));
        } else if (strncmp(help, "or unwrap it with '!' to keep this check: ", 42) == 0) {
            /* a member reached through a weak field: `!` before the '.' that reaches it */
            if (a == 0 || s->text[a - 1] != '.') continue;
            json_array_push(out, action(uri, "Unwrap with '!'", d, text_edit(s, a - 1, a - 1, "!")));
        } else if (strncmp(help, "make it optional: ", 18) == 0) {
            /* a non-optional ref struct that may be null: `?` after the declared type,
               which ends where the blanks before the name begin */
            int at = a;
            while (at > 0 && (s->text[at - 1] == ' ' || s->text[at - 1] == '\t')) at--;
            if (at == a || at == 0 || s->text[at - 1] == '?') continue;
            json_array_push(out, action(uri, "Make it optional", d, text_edit(s, at, at, "?")));
        } else if (strncmp(help, "convert with string(value)", 26) == 0) {
            int e = b;
            while (e < s->len && (s->text[e] == ' ' || s->text[e] == '\t')) e++;
            int single = b > a && !memchr(s->text + a, ' ', (size_t)(b - a));
            if (!single || !(s->text[e] == ';' || s->text[e] == ',' || s->text[e] == ')')) continue;
            char *wrapped = malloc((size_t)(b - a) + 16);
            sprintf(wrapped, "string(%.*s)", b - a, s->text + a);
            json_array_push(out, action(uri, "Wrap in string(...)", d, text_edit(s, a, b, wrapped)));
            free(wrapped);
        }
    }
    scan_free(s);
    return out;
}
