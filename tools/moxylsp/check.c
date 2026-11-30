#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "check.h"
#include "proc.h"
#include "scan.h"

typedef struct {
    int open;
    int severity;
    char msg[1024];
    char help[512];
    int line, col, span;
    int here; /* location is in the checked file */
    int has_loc;
} Rec;

static JsonNode *range_at(const Scan *s, int line, int col, int span) {
    int a = scan_offset(s, line, 0) + (col > 0 ? col : 0);
    int b = a + (span > 0 ? span : 1);
    if (line < s->nlines) {
        int eol = s->lines[line];
        while (eol < s->len && s->text[eol] != '\n') eol++;
        if (a > eol) a = eol;
        if (b > eol) b = eol;
    }
    if (b < a) b = a;
    JsonNode *r = json_object();
    int l1, c1, l2, c2;
    scan_position(s, a, &l1, &c1);
    scan_position(s, b, &l2, &c2);
    JsonNode *p1 = json_object(), *p2 = json_object();
    json_object_set(p1, "line", json_int(l1));
    json_object_set(p1, "character", json_int(c1));
    json_object_set(p2, "line", json_int(l2));
    json_object_set(p2, "character", json_int(c2));
    json_object_set(r, "start", p1);
    json_object_set(r, "end", p2);
    return r;
}

static void flush(Rec *r, const Scan *s, const char *uri, JsonNode *diags) {
    if (!r->open) return;
    r->open = 0;
    if (r->has_loc && !r->here) return;
    if (r->severity == 3) {
        /* a note points at related code: attach it to the diagnostic before it */
        int n = json_array_len(diags);
        if (n == 0 || !r->has_loc) return;
        JsonNode *prev = json_array_get(diags, n - 1);
        JsonNode *rel = json_object_get(prev, "relatedInformation");
        if (!rel) {
            json_object_set(prev, "relatedInformation", json_array());
            rel = json_object_get(prev, "relatedInformation");
        }
        JsonNode *item = json_object();
        JsonNode *loc = json_object();
        json_object_set(loc, "uri", json_string(uri));
        json_object_set(loc, "range", range_at(s, r->line, r->col, r->span));
        json_object_set(item, "location", loc);
        json_object_set(item, "message", json_string(r->msg));
        json_array_push(rel, item);
        return;
    }
    JsonNode *d = json_object();
    json_object_set(d, "range", r->has_loc ? range_at(s, r->line, r->col, r->span) : range_at(s, 0, 0, 1));
    json_object_set(d, "severity", json_int(r->severity));
    json_object_set(d, "source", json_string("moxy"));
    char full[1600];
    if (r->help[0]) snprintf(full, sizeof full, "%s\nhelp: %s", r->msg, r->help);
    else snprintf(full, sizeof full, "%s", r->msg);
    json_object_set(d, "message", json_string(full));
    json_array_push(diags, d);
}

static void parse_loc(char *loc, Rec *r, const char *tmp_base) {
    while (*loc == ' ') loc++;
    char *nl = strchr(loc, '\n');
    if (nl) *nl = '\0';
    char *c2 = strrchr(loc, ':');
    if (!c2) return;
    int col = atoi(c2 + 1);
    *c2 = '\0';
    char *c1 = strrchr(loc, ':');
    if (!c1) return;
    int line = atoi(c1 + 1);
    *c1 = '\0';
    r->line = line > 0 ? line - 1 : 0;
    r->col = col > 0 ? col - 1 : 0;
    r->has_loc = 1;
    r->here = strcmp(proc_base(loc), tmp_base) == 0;
}

JsonNode *run_diagnostics(const char *uri, const char *content, const char *moxy) {
    JsonNode *diags = json_array();
    char *tmp = proc_tmp(uri, content);
    if (!tmp) return diags;
    char *qm = proc_quote(moxy), *qt = proc_quote(tmp);
    char *cmd = malloc(strlen(qm) + strlen(qt) + 40);
    sprintf(cmd, "NO_COLOR=1 %s check %s 2>&1", qm, qt);
    char *out = proc_run(cmd, NULL);
    unlink(tmp);
    Scan *s = scan_new(content);
    Rec r = {0};
    for (char *line = strtok(out, "\n"); line; line = strtok(NULL, "\n")) {
        int sev = 0;
        const char *rest = NULL;
        if (strncmp(line, "error: ", 7) == 0) { sev = 1; rest = line + 7; }
        else if (strncmp(line, "warning: ", 9) == 0) { sev = 2; rest = line + 9; }
        else if (strncmp(line, "note: ", 6) == 0) { sev = 3; rest = line + 6; }
        if (sev) {
            flush(&r, s, uri, diags);
            memset(&r, 0, sizeof r);
            r.open = 1;
            r.severity = sev;
            snprintf(r.msg, sizeof r.msg, "%s", rest);
            continue;
        }
        if (!r.open) continue;
        char *arrow = strstr(line, "--> ");
        if (arrow) { parse_loc(arrow + 4, &r, proc_base(tmp)); continue; }
        char *help = strstr(line, "= help: ");
        if (help) { snprintf(r.help, sizeof r.help, "%s", help + 8); continue; }
        char *bar = strchr(line, '|');
        if (bar && !strchr(line, '=')) {
            int n = 0;
            for (char *c = strchr(bar, '^'); c && *c == '^'; c++) n++;
            if (n > 0 && strspn(bar + 1, " ^") == strlen(bar + 1)) r.span = n;
        }
    }
    flush(&r, s, uri, diags);
    scan_free(s);
    free(out);
    free(qm);
    free(qt);
    free(cmd);
    free(tmp);
    return diags;
}
