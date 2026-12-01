#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"
#include "scan.h"

/* ---- lexer ---- */

typedef struct {
    Scan *s;
    const char *p;
    int i, bol;
} Lex;

static void tok_add(Scan *s, int kind, int a, int b) {
    if (s->ntoks >= s->cap) {
        s->cap = s->cap ? s->cap * 2 : 256;
        s->toks = realloc(s->toks, (size_t)s->cap * sizeof(Tok));
    }
    s->toks[s->ntoks++] = (Tok){kind, a, b};
}

static void decl_add(Scan *s, int tok, int kind, int from, int to, int has_body) {
    if (s->ndecls >= s->dcap) {
        s->dcap = s->dcap ? s->dcap * 2 : 64;
        s->decls = realloc(s->decls, (size_t)s->dcap * sizeof(Decl));
    }
    s->decls[s->ndecls++] = (Decl){tok, kind, from, to, has_body};
}

static int idstart(int c) { return isalpha(c) || c == '_' || c >= 0x80; }
static int idchar(int c) { return isalnum(c) || c == '_' || c >= 0x80; }

static void lex_range(Lex *lx, int stop_at_rparen);

static void lex_string(Lex *lx) {
    const char *p = lx->p;
    int seg = lx->i;
    lx->i++;
    while (p[lx->i] && p[lx->i] != '\n') {
        if (p[lx->i] == '\\') {
            if (p[lx->i + 1] == '(') {
                tok_add(lx->s, TK_STR, seg, lx->i);
                lx->i += 2;
                lex_range(lx, 1);
                seg = lx->i;
                continue;
            }
            if (p[lx->i + 1]) lx->i++;
        } else if (p[lx->i] == '"') {
            lx->i++;
            tok_add(lx->s, TK_STR, seg, lx->i);
            return;
        }
        lx->i++;
    }
    tok_add(lx->s, TK_STR, seg, lx->i);
}

static void lex_directive(Lex *lx) {
    const char *p = lx->p;
    int i = lx->i + 1;
    while (p[i] == ' ' || p[i] == '\t') i++;
    int ns = i;
    while (isalpha((unsigned char)p[i])) i++;
    int nl = i - ns;
    while (p[i] == ' ' || p[i] == '\t') i++;
    if (nl == 7 && strncmp(p + ns, "include", 7) == 0 && p[i] == '"') {
        int a = ++i;
        while (p[i] && p[i] != '"' && p[i] != '\n') i++;
        Scan *s = lx->s;
        s->incs = realloc(s->incs, (size_t)(s->ninc + 1) * sizeof(char *));
        s->incs[s->ninc++] = strndup(p + a, (size_t)(i - a));
    } else if (nl == 6 && strncmp(p + ns, "define", 6) == 0 && idstart((unsigned char)p[i])) {
        int a = i;
        while (idchar((unsigned char)p[i])) i++;
        tok_add(lx->s, TK_ID, a, i);
        decl_add(lx->s, lx->s->ntoks - 1, DK_MACRO, -1, -1, 1);
    }
    while (p[i] && p[i] != '\n') {
        if (p[i] == '\\' && p[i + 1] == '\n') i++;
        i++;
    }
    lx->i = i;
}

static void lex_range(Lex *lx, int stop_at_rparen) {
    const char *p = lx->p;
    int depth = 0;
    while (p[lx->i]) {
        int c = (unsigned char)p[lx->i];
        if (c == '\n') { lx->bol = 1; lx->i++; continue; }
        if (c == ' ' || c == '\t' || c == '\r') { lx->i++; continue; }
        if (c == '#' && lx->bol) { lex_directive(lx); continue; }
        lx->bol = 0;
        if (c == '/' && p[lx->i + 1] == '/') {
            while (p[lx->i] && p[lx->i] != '\n') lx->i++;
            continue;
        }
        if (c == '/' && p[lx->i + 1] == '*') {
            lx->i += 2;
            while (p[lx->i] && !(p[lx->i] == '*' && p[lx->i + 1] == '/')) {
                lx->i++;
            }
            if (p[lx->i]) lx->i += 2;
            continue;
        }
        if (c == '"') { lex_string(lx); continue; }
        if (c == '\'') {
            int a = lx->i++;
            while (p[lx->i] && p[lx->i] != '\'' && p[lx->i] != '\n') {
                if (p[lx->i] == '\\' && p[lx->i + 1]) lx->i++;
                lx->i++;
            }
            if (p[lx->i] == '\'') lx->i++;
            tok_add(lx->s, TK_CHR, a, lx->i);
            continue;
        }
        if (idstart(c)) {
            int a = lx->i;
            while (idchar((unsigned char)p[lx->i])) lx->i++;
            tok_add(lx->s, TK_ID, a, lx->i);
            continue;
        }
        if (isdigit(c)) {
            int a = lx->i;
            while (idchar((unsigned char)p[lx->i]) ||
                   (p[lx->i] == '.' && isdigit((unsigned char)p[lx->i + 1])))
                lx->i++;
            tok_add(lx->s, TK_NUM, a, lx->i);
            continue;
        }
        if (stop_at_rparen) {
            if (c == '(') depth++;
            if (c == ')') {
                if (depth == 0) { lx->i++; return; }
                depth--;
            }
        }
        static const char *two[] = {"->", "=>", "::", "..", "|>", "?.", "??", "==", "!=", "<=", ">=",
                                    "&&", "||", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", NULL};
        int len = 1;
        for (int k = 0; two[k]; k++)
            if (p[lx->i] == two[k][0] && p[lx->i + 1] == two[k][1]) { len = 2; break; }
        tok_add(lx->s, TK_PUNCT, lx->i, lx->i + len);
        lx->i += len;
    }
}

/* ---- token helpers ---- */

int scan_tok_eq(const Scan *s, int t, const char *name) {
    if (t < 0 || t >= s->ntoks) return 0;
    size_t n = (size_t)(s->toks[t].end - s->toks[t].start);
    return strlen(name) == n && strncmp(s->text + s->toks[t].start, name, n) == 0;
}

int scan_is(const Scan *s, int t, const char *w) {
    if (t < 0 || t >= s->ntoks) return 0;
    if (s->toks[t].kind == TK_STR || s->toks[t].kind == TK_CHR) return 0;
    return scan_tok_eq(s, t, w);
}

char *scan_tok_text(const Scan *s, int t) {
    return strndup(s->text + s->toks[t].start, (size_t)(s->toks[t].end - s->toks[t].start));
}

static int is_id(const Scan *s, int t) { return t >= 0 && t < s->ntoks && s->toks[t].kind == TK_ID; }

int scan_tok_at(const Scan *s, int byte) {
    int lo = 0, hi = s->ntoks - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (byte < s->toks[mid].start) hi = mid - 1;
        else if (byte >= s->toks[mid].end) lo = mid + 1;
        else return mid;
    }
    return -1;
}

int scan_reserved(const char *w) {
    static const char *kw[] = {
        "if", "else", "for", "while", "do", "return", "match", "switch", "case", "default", "break",
        "continue", "goto", "enum", "struct", "union", "typedef", "sizeof", "static", "const", "extern",
        "in", "defer", "await", "impl", "interface", "namespace", "using", "ref", "weak", "fn", "dyn",
        "true", "false", "null", "int", "long", "short", "char", "float", "double", "bool", "string",
        "void", "unsigned", "signed", "auto", "map", "Result", "Future", "volatile", "inline", NULL};
    for (int i = 0; kw[i]; i++)
        if (strcmp(w, kw[i]) == 0) return 1;
    return 0;
}

static int reserved_tok(const Scan *s, int t) {
    if (!is_id(s, t)) return 1;
    char buf[64];
    int n = s->toks[t].end - s->toks[t].start;
    if (n >= 64) return 0;
    memcpy(buf, s->text + s->toks[t].start, (size_t)n);
    buf[n] = '\0';
    return scan_reserved(buf);
}

static int word_in(const Scan *s, int t, const char *const *set) {
    if (!is_id(s, t)) return 0;
    for (int i = 0; set[i]; i++)
        if (scan_tok_eq(s, t, set[i])) return 1;
    return 0;
}

/* ---- bracket matching ---- */

static void match_all(Scan *s) {
    s->match = malloc((size_t)(s->ntoks + 1) * sizeof(int));
    int *stack = malloc((size_t)(s->ntoks + 1) * sizeof(int));
    int sp = 0;
    for (int i = 0; i < s->ntoks; i++) {
        s->match[i] = -1;
        if (s->toks[i].kind != TK_PUNCT) continue;
        char c = s->text[s->toks[i].start];
        if (s->toks[i].end - s->toks[i].start != 1) continue;
        if (c == '(' || c == '[' || c == '{') stack[sp++] = i;
        else if (c == ')' || c == ']' || c == '}') {
            char want = c == ')' ? '(' : c == ']' ? '[' : '{';
            if (sp > 0 && s->text[s->toks[stack[sp - 1]].start] == want) {
                s->match[i] = stack[sp - 1];
                s->match[stack[sp - 1]] = i;
                sp--;
            }
        }
    }
    free(stack);
}

/* index just past the bracket pair opening at t (end of file when unmatched) */
static int skip_pair(const Scan *s, int t) { return s->match[t] >= 0 ? s->match[t] + 1 : s->ntoks; }

/* ---- declarations ---- */

static int type_like(const Scan *s, int a, int b) {
    int depth = 0, saw_id = 0, saw_fn = 0;
    for (int k = a; k < b; k++) {
        if (s->toks[k].kind == TK_ID) {
            saw_id = 1;
            if (scan_tok_eq(s, k, "fn")) saw_fn = 1;
            continue;
        }
        if (s->toks[k].kind == TK_NUM) { if (depth == 0) return 0; continue; }
        if (s->toks[k].kind != TK_PUNCT) return 0;
        if (scan_is(s, k, "<") || scan_is(s, k, "[")) { depth++; continue; }
        if (scan_is(s, k, ">") || scan_is(s, k, "]")) { if (depth > 0) depth--; continue; }
        if (scan_is(s, k, "*") || scan_is(s, k, "?") || scan_is(s, k, "::") || scan_is(s, k, "&")) continue;
        if (scan_is(s, k, ",")) { if (depth > 0 || saw_fn) continue; return 0; }
        if (saw_fn && (scan_is(s, k, "(") || scan_is(s, k, ")") || scan_is(s, k, "->"))) continue;
        return 0;
    }
    return saw_id && depth == 0 && b > a;
}

static int declarator_end(const Scan *s, int t, int e) {
    if (t + 1 >= e) return 1;
    return scan_is(s, t + 1, "=") || scan_is(s, t + 1, ",") || scan_is(s, t + 1, ";") || scan_is(s, t + 1, "[");
}

/* declarators in the statement tokens [a, e): `T name`, `T a = 1, *b`, ... */
static void decl_scan(Scan *s, int a, int e, int kind, int from_tok, int to, int single) {
    int j = a;
    for (; j < e; j++) {
        if (!is_id(s, j) || reserved_tok(s, j)) continue;
        if (j > a && declarator_end(s, j, e) && type_like(s, a, j)) break;
        if (j > a && !is_id(s, j - 1) && !scan_is(s, j - 1, "*") && !scan_is(s, j - 1, ">") &&
            !scan_is(s, j - 1, "]") && !scan_is(s, j - 1, "?"))
            return;
    }
    if (j >= e) return;
    for (;;) {
        decl_add(s, j, kind, from_tok < 0 ? -1 : j, to, 0);
        if (single) return;
        int d = 0, k = j + 1;
        for (; k < e; k++) {
            if (scan_is(s, k, "(") || scan_is(s, k, "[") || scan_is(s, k, "{")) { k = skip_pair(s, k) - 1; continue; }
            if (scan_is(s, k, ",")) break;
            (void)d;
        }
        if (k >= e) return;
        k++;
        while (k < e && scan_is(s, k, "*")) k++;
        if (k < e && is_id(s, k) && !reserved_tok(s, k) && declarator_end(s, k, e)) j = k;
        else return;
    }
}

/* last token of a `=>` arm or lambda body that starts at token k */
static int body_end(const Scan *s, int k) {
    if (scan_is(s, k, "{") && s->match[k] >= 0) return s->match[k];
    for (int m = k; m < s->ntoks; m++) {
        if (scan_is(s, m, "(") || scan_is(s, m, "[") || scan_is(s, m, "{")) { m = skip_pair(s, m) - 1; continue; }
        if (scan_is(s, m, ")") || scan_is(s, m, "]") || scan_is(s, m, "}")) return m - 1;
        if (scan_is(s, m, ",") || scan_is(s, m, ";")) return m - 1;
    }
    return s->ntoks - 1;
}

/* comma separated parameters in (open, close) */
static void params(Scan *s, int open, int close, int to) {
    int a = open + 1, angle = 0;
    for (int k = open + 1; k <= close; k++) {
        if (k < close && (scan_is(s, k, "(") || scan_is(s, k, "[") || scan_is(s, k, "{"))) { k = skip_pair(s, k) - 1; continue; }
        if (scan_is(s, k, "<") && is_id(s, k - 1)) angle++;
        else if (scan_is(s, k, ">") && angle > 0) angle--;
        if (k == close || (scan_is(s, k, ",") && angle == 0)) {
            if (k - a == 1 && is_id(s, a) && !reserved_tok(s, a)) decl_add(s, a, DK_PARAM, a, to, 0);
            else if (k - a >= 2) decl_scan(s, a, k, DK_PARAM, a, to, 1);
            a = k + 1;
        }
    }
}

static void bindings(Scan *s, int open, int close, int to) {
    for (int k = open + 1; k < close; k++) {
        if (!is_id(s, k) || reserved_tok(s, k) || scan_tok_eq(s, k, "_")) continue;
        if ((scan_is(s, k - 1, "(") || scan_is(s, k - 1, ",")) && (scan_is(s, k + 1, ",") || scan_is(s, k + 1, ")")))
            decl_add(s, k, DK_LOCAL, k, to, 0);
    }
}

/* the '{' of the block holding token k, or -1 when k is inside parentheses */
static int enclosing_brace(const Scan *s, int k) {
    for (int m = k - 1; m >= 0; m--) {
        if ((scan_is(s, m, ")") || scan_is(s, m, "]") || scan_is(s, m, "}")) && s->match[m] >= 0) m = s->match[m];
        else if (scan_is(s, m, "{")) return m;
        else if (scan_is(s, m, "(") || scan_is(s, m, "[")) return -1;
    }
    return -1;
}

/* the '{' opens a match's arms: `match x {` */
static int match_brace(const Scan *s, int open) {
    for (int m = open - 1; m >= 0; m--) {
        if (scan_is(s, m, ";") || scan_is(s, m, "{") || scan_is(s, m, "}") || scan_is(s, m, "=>")) return 0;
        if ((scan_is(s, m, ")") || scan_is(s, m, "]")) && s->match[m] >= 0) m = s->match[m];
        else if (scan_is(s, m, "match")) return 1;
    }
    return 0;
}

/* where the pattern ending at the arm's '=>' starts: after the arm before it */
static int arm_start(const Scan *s, int arrow, int open) {
    for (int m = arrow - 1; m > open; m--) {
        if ((scan_is(s, m, ")") || scan_is(s, m, "]")) && s->match[m] >= 0) {
            m = s->match[m];
        } else if (scan_is(s, m, "}") && s->match[m] >= 0) {
            /* Point{ ... } belongs to the pattern; any other block ended the arm before */
            if (!is_id(s, s->match[m] - 1)) return m + 1;
            m = s->match[m];
        } else if (scan_is(s, m, ",") || scan_is(s, m, ";")) {
            return m + 1;
        }
    }
    return open + 1;
}

/* names a match pattern binds: lowercase names that are not called, qualified,
   a field after '.', or inside the guard */
static void pattern_bindings(Scan *s, int from, int arrow, int to) {
    for (int k = from; k < arrow; k++) {
        if (scan_is(s, k, "if")) return;
        if (!is_id(s, k) || reserved_tok(s, k) || scan_tok_eq(s, k, "_")) continue;
        char c = s->text[s->toks[k].start];
        if (!(c >= 'a' && c <= 'z') && c != '_') continue;
        if (scan_is(s, k + 1, "(") || scan_is(s, k + 1, "::") || scan_is(s, k + 1, "{") || scan_is(s, k + 1, ".")) continue;
        if (scan_is(s, k - 1, "::") || scan_is(s, k - 1, ".")) continue;
        decl_add(s, k, DK_LOCAL, k, to, 0);
    }
}

static void arrows(Scan *s, int a, int b) {
    for (int k = a; k <= b && k < s->ntoks; k++) {
        if (!scan_is(s, k, "=>")) continue;
        int to = body_end(s, k + 1);
        int open = enclosing_brace(s, k);
        if (open >= 0 && match_brace(s, open)) {
            int from = arm_start(s, k, open);
            pattern_bindings(s, from, k, to);
            continue;
        }
        if (!scan_is(s, k - 1, ")") || s->match[k - 1] < 0) continue;
        int po = s->match[k - 1], close = k - 1;
        if (is_id(s, po - 1) && !reserved_tok(s, po - 1)) bindings(s, po, close, to);
        else params(s, po, close, to);
    }
}

static void segment(Scan *s, int a, int e, int block_end) {
    static const char *skipw[] = {"else", "do", NULL};
    static const char *nodecl[] = {"return", "goto", "using", "defer", "case", "default", "break", "continue",
                                   "typedef", "if", "while", "switch", "match", "sizeof", "await", NULL};
    while (a < e && word_in(s, a, skipw)) a++;
    if (a >= e) return;
    if (scan_tok_eq(s, a, "for")) {
        if (scan_is(s, a + 1, "(") && s->match[a + 1] >= 0) {
            int c = s->match[a + 1];
            int to = scan_is(s, c + 1, "{") && s->match[c + 1] >= 0 ? s->match[c + 1] : block_end;
            decl_scan(s, a + 2, e, DK_LOCAL, 1, to, 0);
        } else if (is_id(s, a + 1)) {
            int in = a + 1;
            while (in < e && !scan_tok_eq(s, in, "in")) in++;
            if (in >= e) return;
            int to = scan_is(s, e, "{") && s->match[e] >= 0 ? s->match[e] : block_end;
            for (int k = a + 1; k < in; k++)
                if (is_id(s, k) && !reserved_tok(s, k)) decl_add(s, k, DK_LOCAL, k, to, 0);
        }
        return;
    }
    if (word_in(s, a, nodecl)) return;
    decl_scan(s, a, e, DK_LOCAL, 1, block_end, 0);
}

static void body(Scan *s, int open, int close) {
    int *stack = malloc((size_t)(s->ntoks + 1) * sizeof(int));
    int sp = 0;
    stack[sp++] = open;
    int a = open + 1;
    for (int k = open + 1; k < close; k++) {
        int brace = scan_is(s, k, "{"), end = scan_is(s, k, "}"), semi = scan_is(s, k, ";");
        if (!brace && !end && !semi) continue;
        int top = stack[sp - 1];
        int block_end = s->match[top] >= 0 ? s->match[top] : close;
        segment(s, a, k, block_end);
        if (brace) stack[sp++] = k;
        else if (end && sp > 1) sp--;
        a = k + 1;
    }
    free(stack);
    arrows(s, open, close);
}

static int name_before_paren(const Scan *s, int p) {
    int n = p - 1;
    if (scan_is(s, n, ">")) {
        int depth = 0;
        for (; n >= 0; n--) {
            if (scan_is(s, n, ">")) depth++;
            else if (scan_is(s, n, "<") && --depth == 0) break;
        }
        n--;
    }
    return n;
}

static void enum_body(Scan *s, int open, int close) {
    int want = 1;
    for (int k = open + 1; k < close; k++) {
        if (scan_is(s, k, "(") || scan_is(s, k, "{") || scan_is(s, k, "[")) { k = skip_pair(s, k) - 1; continue; }
        if (scan_is(s, k, ",")) { want = 1; continue; }
        if (want && is_id(s, k)) decl_add(s, k, DK_VARIANT, -1, -1, 0);
        want = 0;
    }
}

static void field_body(Scan *s, int open, int close) {
    int a = open + 1;
    for (int k = open + 1; k <= close; k++) {
        if (k < close && (scan_is(s, k, "(") || scan_is(s, k, "["))) { k = skip_pair(s, k) - 1; continue; }
        if (k == close || scan_is(s, k, ";") || scan_is(s, k, "{") || scan_is(s, k, "}")) {
            if (k > a) decl_scan(s, a, k, DK_FIELD, -1, -1, 0);
            a = k + 1;
        }
    }
}

/* container: 0 file scope, 1 a namespace or extern block, 2 an impl or
   interface (functions are methods), 3 an actor (and declarations are fields) */
static void toplevel(Scan *s, int i, int end, int container) {
    static const char *boxes[] = {"namespace", "interface", "impl", "extern", NULL};
    while (i < end) {
        if (scan_is(s, i, ";")) { i++; continue; }
        if (scan_is(s, i, "@")) {
            if (scan_tok_eq(s, i + 1, "type") && is_id(s, i + 2)) decl_add(s, i + 2, DK_TYPE, -1, -1, 0);
            while (i < end && !scan_is(s, i, ";")) i++;
            continue;
        }
        if (word_in(s, i, boxes)) {
            int j = i + 1;
            while (j < end && !scan_is(s, j, "{") && !scan_is(s, j, ";")) j++;
            if (j < end && scan_is(s, j, "{") && s->match[j] >= 0) {
                int inner = 1;
                if (scan_tok_eq(s, i, "namespace") && is_id(s, i + 1)) decl_add(s, i + 1, DK_NS, -1, -1, 0);
                if (scan_tok_eq(s, i, "interface") && is_id(s, i + 1)) { decl_add(s, i + 1, DK_TYPE, -1, -1, 0); inner = 2; }
                if (scan_tok_eq(s, i, "impl")) inner = 2;
                toplevel(s, j + 1, s->match[j], inner);
                i = s->match[j] + 1;
                continue;
            }
        }
        if (scan_tok_eq(s, i, "using")) {
            while (i < end && !scan_is(s, i, ";")) i++;
            continue;
        }
        /* actor Name { fields; methods }: its members, with methods as in an impl */
        if (container == 0 && scan_tok_eq(s, i, "actor") && is_id(s, i + 1) && scan_is(s, i + 2, "{") && s->match[i + 2] >= 0) {
            decl_add(s, i + 1, DK_TYPE, -1, -1, 1);
            toplevel(s, i + 3, s->match[i + 2], 3);
            i = s->match[i + 2] + 1;
            continue;
        }
        int j = i, seen_eq = 0, paren = -1;
        while (j < end) {
            if (scan_is(s, j, "(")) { if (paren < 0 && !seen_eq) paren = j; j = skip_pair(s, j); continue; }
            if (scan_is(s, j, "[")) { j = skip_pair(s, j); continue; }
            if (scan_is(s, j, "=")) seen_eq = 1;
            if (scan_is(s, j, ";")) break;
            if (scan_is(s, j, "{")) {
                if (seen_eq) { j = skip_pair(s, j); continue; }
                break;
            }
            j++;
        }
        if (j > end) j = end;
        int is_typedef = scan_tok_eq(s, i, "typedef");
        int kw = -1;
        for (int k = i; k < j && kw < 0; k++)
            if (scan_tok_eq(s, k, "enum") || scan_tok_eq(s, k, "struct") || scan_tok_eq(s, k, "union")) kw = k;
        if (j < end && scan_is(s, j, "{") && kw >= 0 && paren < 0 && s->match[j] >= 0) {
            if (is_id(s, kw + 1) && !reserved_tok(s, kw + 1)) decl_add(s, kw + 1, DK_TYPE, -1, -1, 1);
            if (scan_tok_eq(s, kw, "enum")) enum_body(s, j, s->match[j]);
            else field_body(s, j, s->match[j]);
            int close = s->match[j], semi = close + 1;
            int k = close + 1;
            while (scan_is(s, k, "*")) k++;
            /* `} name;` declares variables; a bare `}` ends the declaration (the `;` is optional) */
            int tail = is_typedef || scan_is(s, close + 1, ";") ||
                       (is_id(s, k) && (scan_is(s, k + 1, ";") || scan_is(s, k + 1, ",") || scan_is(s, k + 1, "=") ||
                                        scan_is(s, k + 1, "[")));
            if (!tail) { i = close + 1; continue; }
            while (semi < end && !scan_is(s, semi, ";")) semi++;
            if (is_typedef) {
                int n = semi - 1;
                while (n > close && !is_id(s, n)) n--;
                if (n > close) decl_add(s, n, DK_TYPE, -1, -1, 1);
            } else {
                for (int m = close + 1; m < semi; m++)
                    if (is_id(s, m) && (scan_is(s, m + 1, ",") || scan_is(s, m + 1, ";") || scan_is(s, m + 1, "=")))
                        decl_add(s, m, DK_VAR, -1, -1, 0);
            }
            i = semi + 1;
            continue;
        }
        if (paren >= 0 && !is_typedef) {
            int n = name_before_paren(s, paren);
            int def = j < end && scan_is(s, j, "{") && s->match[j] >= 0;
            if (n > i && is_id(s, n) && !reserved_tok(s, n)) {
                decl_add(s, n, container >= 2 ? DK_METHOD : DK_FUNC, -1, -1, def);
                if (s->match[paren] >= 0) params(s, paren, s->match[paren], def ? s->match[j] : -1);
                if (def) body(s, j, s->match[j]);
            }
            i = def ? s->match[j] + 1 : j + 1;
            continue;
        }
        if (is_typedef) {
            int n = -1;
            for (int k = i; k < j; k++)
                if (scan_is(s, k, "(") && scan_is(s, k + 1, "*") && is_id(s, k + 2)) n = k + 2;
            if (n < 0)
                for (int k = j - 1; k > i; k--)
                    if (is_id(s, k)) { n = k; break; }
            if (n >= 0) decl_add(s, n, DK_TYPE, -1, -1, 1);
        } else if (kw >= 0 && is_id(s, kw + 1) && kw + 2 >= j) {
            decl_add(s, kw + 1, DK_TYPE, -1, -1, 0);
        } else {
            decl_scan(s, i, j, container == 3 ? DK_FIELD : DK_VAR, -1, -1, 0);
        }
        i = j + 1;
    }
}

/* ---- construction ---- */

Scan *scan_new(const char *text) {
    Scan *s = calloc(1, sizeof(Scan));
    s->text = strdup(text);
    s->len = (int)strlen(text);
    Lex lx = {s, s->text, 0, 1};
    lex_range(&lx, 0);
    match_all(s);
    s->lines = malloc(sizeof(int) * (size_t)(s->len + 2));
    s->lines[0] = 0;
    s->nlines = 1;
    for (int i = 0; i < s->len; i++)
        if (s->text[i] == '\n') s->lines[s->nlines++] = i + 1;
    /* macro declarations were added while lexing, before any token indices shift: they stay valid */
    toplevel(s, 0, s->ntoks, 0);
    return s;
}

void scan_free(Scan *s) {
    if (!s) return;
    for (int i = 0; i < s->ninc; i++) free(s->incs[i]);
    free(s->incs);
    free(s->text);
    free(s->toks);
    free(s->match);
    free(s->lines);
    free(s->decls);
    free(s);
}

/* ---- positions ---- */

static int u16_len(const unsigned char *p, int *adv) {
    if (*p < 0x80) { *adv = 1; return 1; }
    if (*p < 0xE0) { *adv = 2; return 1; }
    if (*p < 0xF0) { *adv = 3; return 1; }
    *adv = 4;
    return 2;
}

int scan_offset(const Scan *s, int line, int ch) {
    if (line < 0) return 0;
    if (line >= s->nlines) return s->len;
    int o = s->lines[line];
    int units = 0;
    while (o < s->len && s->text[o] != '\n' && units < ch) {
        int adv;
        units += u16_len((const unsigned char *)s->text + o, &adv);
        o += adv;
    }
    return o > s->len ? s->len : o;
}

void scan_position(const Scan *s, int offset, int *line, int *ch) {
    int lo = 0, hi = s->nlines - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (s->lines[mid] <= offset) lo = mid;
        else hi = mid - 1;
    }
    *line = lo;
    int units = 0;
    for (int o = s->lines[lo]; o < offset && o < s->len;) {
        int adv;
        units += u16_len((const unsigned char *)s->text + o, &adv);
        o += adv;
    }
    *ch = units;
}

/* ---- paths ---- */

char *uri_path(const char *uri) {
    const char *p = uri;
    if (strncmp(p, "file://", 7) == 0) p += 7;
    char *out = malloc(strlen(p) + 1);
    int n = 0;
    for (; *p; p++) {
        if (*p == '%' && isxdigit((unsigned char)p[1]) && isxdigit((unsigned char)p[2])) {
            char h[3] = {p[1], p[2], 0};
            out[n++] = (char)strtol(h, NULL, 16);
            p += 2;
        } else out[n++] = *p;
    }
    out[n] = '\0';
    return out;
}

char *path_uri(const char *path) {
    char *out = malloc(strlen(path) * 3 + 8);
    int n = sprintf(out, "file://");
    for (const char *p = path; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (isalnum(c) || strchr("/-._~", c)) out[n++] = (char)c;
        else n += sprintf(out + n, "%%%02X", c);
    }
    out[n] = '\0';
    return out;
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)n + 1);
    size_t got = fread(buf, 1, (size_t)n, f);
    buf[got] = '\0';
    fclose(f);
    return buf;
}

/* ---- units ---- */

void units_free(Units *us) {
    for (int i = 0; i < us->n; i++) { free(us->u[i].path); scan_free(us->u[i].sc); }
    free(us->u);
    us->u = NULL;
    us->n = us->cap = 0;
}

int units_find(const Units *us, const char *path) {
    for (int i = 0; i < us->n; i++)
        if (strcmp(us->u[i].path, path) == 0) return i;
    return -1;
}

/* lexical normalisation: collapse //, . and .. so one file has one name */
char *path_canon(const char *path) {
    char *out = malloc(strlen(path) + 2);
    int n = 0;
    const char *p = path;
    while (*p) {
        while (*p == '/') p++;
        const char *a = p;
        while (*p && *p != '/') p++;
        int l = (int)(p - a);
        if (l == 0 || (l == 1 && a[0] == '.')) continue;
        if (l == 2 && a[0] == '.' && a[1] == '.') {
            while (n > 0 && out[n - 1] != '/') n--;
            if (n > 0) n--;
            continue;
        }
        out[n++] = '/';
        memcpy(out + n, a, (size_t)l);
        n += l;
    }
    if (n == 0) out[n++] = '/';
    out[n] = '\0';
    return out;
}

const char *doc_uri_for_path(const char *path) {
    char *cp = path_canon(path);
    const char *found = NULL;
    for (int i = 0; i < doc_count() && !found; i++) {
        char *dp = uri_path(doc_uri_at(i));
        char *dc = path_canon(dp);
        if (strcmp(dc, cp) == 0) found = doc_uri_at(i);
        free(dp);
        free(dc);
    }
    free(cp);
    return found;
}

int units_load(Units *us, const char *path) {
    char *cp = path_canon(path);
    int have = units_find(us, cp);
    if (have >= 0 || us->n >= 64) { free(cp); return have; }
    const char *ouri = doc_uri_for_path(cp);
    const char *open = ouri ? doc_content(ouri) : NULL;
    char *text = open ? strdup(open) : read_file(cp);
    if (!text) { free(cp); return -1; }
    if (us->n >= us->cap) {
        us->cap = us->cap ? us->cap * 2 : 8;
        us->u = realloc(us->u, (size_t)us->cap * sizeof(Unit));
    }
    int idx = us->n++;
    us->u[idx].path = cp;
    us->u[idx].sc = scan_new(text);
    free(text);
    char *dir = strdup(cp);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = '\0';
    Scan *sc = us->u[idx].sc;
    for (int i = 0; i < sc->ninc; i++) {
        char *full = malloc(strlen(dir) + strlen(sc->incs[i]) + 2);
        sprintf(full, "%s/%s", dir, sc->incs[i]);
        units_load(us, full);
        free(full);
        sc = us->u[idx].sc;
    }
    free(dir);
    return idx;
}

/* ---- name resolution ---- */

static int member_kind(int k) { return k == DK_FIELD || k == DK_METHOD; }

static const Decl *decl_of_tok(const Scan *s, int tok) {
    for (int i = 0; i < s->ndecls; i++)
        if (s->decls[i].tok == tok) return &s->decls[i];
    return NULL;
}

static int same_name(const Scan *a, int ta, const Scan *b, int tb) {
    int n = a->toks[ta].end - a->toks[ta].start;
    return n == b->toks[tb].end - b->toks[tb].start &&
           strncmp(a->text + a->toks[ta].start, b->text + b->toks[tb].start, (size_t)n) == 0;
}

Def scan_resolve(const Units *us, int ui, int tok) {
    Def none = {-1, -1, -1, 0, 0};
    const Scan *s = us->u[ui].sc;
    if (!is_id(s, tok) || reserved_tok(s, tok)) return none;
    int member = scan_is(s, tok - 1, ".") || scan_is(s, tok - 1, "->") || scan_is(s, tok - 1, "?.");
    int scoped = scan_is(s, tok - 1, "::");
    const Decl *own = decl_of_tok(s, tok);
    if (own && !member_kind(own->kind)) return (Def){ui, tok, own->kind, 0, 0};
    if (member || (own && member_kind(own->kind))) {
        Def d = none;
        int count = 0;
        for (int u = 0; u < us->n; u++) {
            const Scan *t = us->u[u].sc;
            for (int i = 0; i < t->ndecls; i++) {
                if (!member_kind(t->decls[i].kind) || !same_name(s, tok, t, t->decls[i].tok)) continue;
                if (count++ == 0 || (u == ui && d.unit != ui)) d = (Def){u, t->decls[i].tok, t->decls[i].kind, 1, 0};
            }
        }
        d.ambiguous = count > 1;
        return d;
    }
    if (!scoped) {
        int best = -1;
        for (int i = 0; i < s->ndecls; i++) {
            const Decl *d = &s->decls[i];
            if ((d->kind != DK_LOCAL && d->kind != DK_PARAM) || d->tok > tok) continue;
            if (d->from > tok || d->to < tok || !same_name(s, tok, s, d->tok)) continue;
            if (best < 0 || d->tok > s->decls[best].tok) best = i;
        }
        if (best >= 0) return (Def){ui, s->decls[best].tok, s->decls[best].kind, 0, 0};
    }
    Def found = none;
    int found_body = 0;
    for (int k = 0; k < us->n; k++) {
        int u = (k + ui) % us->n;
        const Scan *t = us->u[u].sc;
        for (int i = 0; i < t->ndecls; i++) {
            const Decl *d = &t->decls[i];
            if (d->kind == DK_LOCAL || d->kind == DK_PARAM || d->kind == DK_FIELD) continue;
            if (d->kind == DK_METHOD && !scoped) continue;
            if (!same_name(s, tok, t, d->tok)) continue;
            if (found.unit < 0 || (d->has_body && !found_body)) {
                found = (Def){u, d->tok, d->kind, 0, 0};
                found_body = d->has_body;
            }
        }
        if (found.unit >= 0 && found_body) break;
    }
    return found;
}

int def_same(const Units *us, Def a, const Units *bs, Def b) {
    if (a.unit < 0 || b.unit < 0) return 0;
    const Scan *sa = us->u[a.unit].sc, *sb = bs->u[b.unit].sc;
    if (a.member || b.member) return a.member && b.member && same_name(sa, a.tok, sb, b.tok);
    return strcmp(us->u[a.unit].path, bs->u[b.unit].path) == 0 && sa->toks[a.tok].start == sb->toks[b.tok].start;
}

const char *def_name_path(const Units *us, Def d) { return us->u[d.unit].path; }
