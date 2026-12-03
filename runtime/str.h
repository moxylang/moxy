/* moxy runtime: strings (immutable, reference counted, NUL terminated) */
typedef const char *mxy_str;

/* a string for printf's %s: null prints as nothing. A function rather than
   `s ? s : ""`, which gcc's -Waddress flags when s is a literal */
MXY_INLINE const char *mxy_cstr(mxy_str s) { return s ? s : ""; }

typedef struct {
    int64_t rc;
    int64_t len;
} mxy_strhdr;

#define MXY_STRHDR(s) ((mxy_strhdr *)(s) - 1)
#define MXY_LIT(name, text) static struct { mxy_strhdr h; char s[sizeof(text)]; } name __attribute__((unused)) = {{-1, (int64_t)sizeof(text) - 1}, text}

MXY_FN char *mxy_str_alloc(int64_t len) {
    mxy_strhdr *h = (mxy_strhdr *)mxy_valloc(sizeof(mxy_strhdr) + (size_t)len + 1);
    h->rc = 1;
    h->len = len;
    char *s = (char *)(h + 1);
    s[len] = '\0';
    return s;
}

MXY_FN mxy_str mxy_str_fromn(const char *p, int64_t n) {
    char *s = mxy_str_alloc(n);
    if (n) memcpy(s, p, (size_t)n);
    return s;
}

MXY_FN mxy_str mxy_str_from(const char *p) {
    if (!p) return NULL;
    return mxy_str_fromn(p, (int64_t)strlen(p));
}

/* takes ownership of the buffer's bytes */
MXY_FN mxy_str mxy_str_from_buf(mxy_buf *b) {
    mxy_str s = mxy_str_fromn(b->data ? b->data : "", b->len);
    mxy_buf_drop(b);
    return s;
}

MXY_INLINE mxy_str mxy_str_retain(mxy_str s) {
    if (s) mxy_rc_inc(&MXY_STRHDR(s)->rc);
    return s;
}

/* literals are immortal (rc < 0) and never reach free(); gcc cannot see through the atomic check */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wfree-nonheap-object"
#endif
MXY_INLINE void mxy_str_release(mxy_str s) {
    if (s && mxy_rc_dec(&MXY_STRHDR(s)->rc)) mxy_vfree(MXY_STRHDR(s));
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

MXY_INLINE void mxy_str_share(mxy_str s) {
#ifdef MXY_CYCLES
    if (mxy_cyc_visit) return; /* a string holds no objects */
#endif
    if (s) mxy_rc_mark(&MXY_STRHDR(s)->rc);
}

MXY_INLINE int64_t mxy_str_len(mxy_str s) { return s ? MXY_STRHDR(s)->len : 0; }

MXY_FN mxy_str mxy_str_concat(mxy_str a, mxy_str b) {
    int64_t la = mxy_str_len(a), lb = mxy_str_len(b);
    char *s = mxy_str_alloc(la + lb);
    if (la) memcpy(s, a, (size_t)la);
    if (lb) memcpy(s + la, b, (size_t)lb);
    return s;
}

/* usable size of a malloc block, or 0 where the platform can't say. Declared
   here rather than through <malloc.h>, which breaks under strict feature macros */
#if defined(__APPLE__)
extern size_t malloc_size(const void *ptr);
#define MXY_MALLOC_SIZE(p) malloc_size(p)
#elif defined(__linux__)
extern size_t malloc_usable_size(void *ptr);
#define MXY_MALLOC_SIZE(p) malloc_usable_size(p)
#else
#define MXY_MALLOC_SIZE(p) ((size_t)0)
#endif

/* the block at p, now n bytes long as far as the compiler knows: it sized the
   block by what was asked of malloc, and _FORTIFY_SOURCE=3 (the default at -O2
   on Ubuntu) aborts a write into the slack MXY_MALLOC_SIZE reports past that.
   Out of line, so the compiler can't see it changes nothing */
#if defined(__GNUC__)
static __attribute__((noinline, unused, alloc_size(2))) void *mxy_str_extent(void *p, size_t n) {
    (void)n;
    return p;
}
#else
#define mxy_str_extent(p, n) (p)
#endif

/* *sp = *sp + parts[0] + ... + parts[n - 1]. When *sp is the only reference to
   a heap string (and no other thread can see it), its buffer grows in place, geometrically, so `s = s + x` in a
   loop is linear. Otherwise (shared, literal, null) it builds a new string as
   concat would. A part may be *sp itself. */
MXY_FN void mxy_str_appendv(mxy_str *sp, int64_t n, const mxy_str *parts) {
    mxy_str a = *sp;
    uintptr_t old = (uintptr_t)a;
    int64_t la = mxy_str_len(a), total = la;
    for (int64_t i = 0; i < n; i++) total += mxy_str_len(parts[i]);
    int reuse = a && mxy_rc_unique(&MXY_STRHDR(a)->rc);
    char *s;
    if (reuse) {
        if (total == la) return;
        mxy_strhdr *h = MXY_STRHDR(a);
        size_t need = sizeof(mxy_strhdr) + (size_t)total + 1;
#ifdef MXY_GATES
        size_t have = mxy_gate_in_span(h) ? mxy_gate_size(h) : MXY_MALLOC_SIZE(h);
#else
        size_t have = MXY_MALLOC_SIZE(h);
#endif
        if (have < need) h = (mxy_strhdr *)mxy_vrealloc(h, have ? need + need / 2 : need);
        else h = (mxy_strhdr *)mxy_str_extent(h, have);
        h->len = total;
        s = (char *)(h + 1);
    } else {
        s = mxy_str_alloc(total);
        if (la) memcpy(s, a, (size_t)la);
    }
    int64_t at = la;
    for (int64_t i = 0; i < n; i++) {
        /* a part that was *sp itself is now the front of s (and may have moved) */
        int self = (uintptr_t)parts[i] == old;
        int64_t lp = self ? la : mxy_str_len(parts[i]);
        if (lp) memcpy(s + at, self ? s : parts[i], (size_t)lp);
        at += lp;
    }
    s[total] = '\0';
    if (!reuse) mxy_str_release(a);
    *sp = s;
}

MXY_INLINE void mxy_str_append(mxy_str *sp, mxy_str b) { mxy_str_appendv(sp, 1, &b); }

/* parts[0] + ... + parts[n - 1] in one allocation */
MXY_FN mxy_str mxy_str_concatv(int64_t n, const mxy_str *parts) {
    mxy_str s = NULL;
    mxy_str_appendv(&s, n, parts);
    return s;
}

MXY_FN bool mxy_str_eq(mxy_str a, mxy_str b) {
    if (a == b) return true;
    if (!a || !b) return false;
    int64_t n = mxy_str_len(a);
    return n == mxy_str_len(b) && memcmp(a, b, (size_t)n) == 0;
}

MXY_FN int mxy_str_cmp(mxy_str a, mxy_str b) {
    int64_t la = mxy_str_len(a), lb = mxy_str_len(b);
    int64_t n = la < lb ? la : lb;
    int c = n ? memcmp(a, b, (size_t)n) : 0;
    if (c) return c < 0 ? -1 : 1;
    return (la > lb) - (la < lb);
}

MXY_FN char mxy_str_at(mxy_str s, int64_t i, const char *loc) {
    int64_t n = mxy_str_len(s);
    if (i < 0 || i >= n) mxy_panic(loc, "string index %lld out of range (length %lld)", (long long)i, (long long)n);
    return s[i];
}

MXY_FN mxy_str mxy_str_slice(mxy_str s, int64_t a, int64_t b, const char *loc) {
    int64_t n = mxy_str_len(s);
    if (a < 0 || b < a || b > n)
        mxy_panic(loc, "string slice [%lld, %lld) out of range (length %lld)", (long long)a, (long long)b, (long long)n);
    return mxy_str_fromn(s + a, b - a);
}

/* `for w in s.split(sep)` without building the list. Each piece is written
   into the previous piece's buffer when the loop body kept no reference to it
   (the buffer is still held only here) and it fits; cap is that buffer's room,
   known because the walk allocated it. The pieces are the ones mxy_str_split
   returns */
typedef struct {
    mxy_str s;
    mxy_str sep;
    int64_t at;
    int64_t cap;
    int done;
} mxy_split;

MXY_INLINE mxy_split mxy_split_of(mxy_str s, mxy_str sep) {
    mxy_split it = {s, sep, 0, 0, 0};
    return it;
}

MXY_FN void mxy_split_piece(mxy_split *it, mxy_str *cur, const char *p, int64_t n) {
    char *d = (char *)*cur;
    if (!d || n > it->cap || !mxy_rc_unique(&MXY_STRHDR(d)->rc)) {
        mxy_str_release(*cur);
        it->cap = n < 32 ? 32 : n;
        mxy_strhdr *h = (mxy_strhdr *)mxy_valloc(sizeof(mxy_strhdr) + (size_t)it->cap + 1);
        h->rc = 1;
        d = (char *)(h + 1);
        *cur = d;
    }
    if (n) memcpy(d, p, (size_t)n);
    d[n] = '\0';
    MXY_STRHDR(d)->len = n;
}

MXY_FN bool mxy_split_next(mxy_split *it, mxy_str *cur) {
    if (it->done) return false;
    int64_t n = mxy_str_len(it->s), m = mxy_str_len(it->sep);
    const char *s = it->s ? it->s : "";
    if (m == 0) {
        if (it->at >= n) {
            it->done = 1;
            return false;
        }
        mxy_split_piece(it, cur, s + it->at++, 1);
        return true;
    }
    int64_t end = -1;
    if (m == 1) {
        const char *p = it->at < n ? (const char *)memchr(s + it->at, it->sep[0], (size_t)(n - it->at)) : NULL;
        if (p) end = p - s;
    } else {
        for (int64_t i = it->at; i + m <= n; i++) {
            if (memcmp(s + i, it->sep, (size_t)m) == 0) {
                end = i;
                break;
            }
        }
    }
    if (end < 0) {
        it->done = 1;
        end = n;
    }
    mxy_split_piece(it, cur, s + it->at, end - it->at);
    it->at = end + m;
    return true;
}

MXY_FN int64_t mxy_str_find(mxy_str s, mxy_str sub) {
    if (!s || !sub) return sub && !*sub ? 0 : -1;
    const char *p = strstr(s, sub);
    return p ? (int64_t)(p - s) : -1;
}

MXY_FN bool mxy_str_contains(mxy_str s, mxy_str sub) { return mxy_str_find(s, sub) >= 0; }

MXY_FN bool mxy_str_starts_with(mxy_str s, mxy_str p) {
    int64_t n = mxy_str_len(p);
    return n <= mxy_str_len(s) && (n == 0 || memcmp(s, p, (size_t)n) == 0);
}

MXY_FN bool mxy_str_ends_with(mxy_str s, mxy_str p) {
    int64_t n = mxy_str_len(p), m = mxy_str_len(s);
    return n <= m && (n == 0 || memcmp(s + m - n, p, (size_t)n) == 0);
}

MXY_FN mxy_str mxy_str_upper(mxy_str s) {
    int64_t n = mxy_str_len(s);
    char *r = mxy_str_alloc(n);
    for (int64_t i = 0; i < n; i++) r[i] = (char)((s[i] >= 'a' && s[i] <= 'z') ? s[i] - 32 : s[i]);
    return r;
}

MXY_FN mxy_str mxy_str_lower(mxy_str s) {
    int64_t n = mxy_str_len(s);
    char *r = mxy_str_alloc(n);
    for (int64_t i = 0; i < n; i++) r[i] = (char)((s[i] >= 'A' && s[i] <= 'Z') ? s[i] + 32 : s[i]);
    return r;
}

MXY_INLINE int mxy_is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

MXY_FN mxy_str mxy_str_trim(mxy_str s) {
    int64_t a = 0, b = mxy_str_len(s);
    while (a < b && mxy_is_space(s[a])) a++;
    while (b > a && mxy_is_space(s[b - 1])) b--;
    return mxy_str_fromn(s ? s + a : "", b - a);
}

MXY_FN mxy_str mxy_str_replace(mxy_str s, mxy_str from, mxy_str to) {
    int64_t n = mxy_str_len(s), fl = mxy_str_len(from), tl = mxy_str_len(to);
    if (!fl) return mxy_str_retain(s ? s : mxy_str_fromn("", 0));
    mxy_buf b = {0};
    for (int64_t i = 0; i < n;) {
        if (i + fl <= n && memcmp(s + i, from, (size_t)fl) == 0) {
            mxy_buf_put(&b, to ? to : "", tl);
            i += fl;
        } else {
            mxy_buf_putc(&b, s[i++]);
        }
    }
    return mxy_str_from_buf(&b);
}

MXY_FN mxy_str mxy_str_repeat(mxy_str s, int64_t times) {
    int64_t n = mxy_str_len(s);
    if (times < 0) times = 0;
    char *r = mxy_str_alloc(n * times);
    for (int64_t i = 0; i < times; i++) memcpy(r + i * n, s, (size_t)n);
    return r;
}

MXY_FN bool mxy_str_parse_long(mxy_str s, long *out) {
    if (!s || !*s) return false;
    char *end;
    long v = strtol(s, &end, 10);
    while (*end && mxy_is_space(*end)) end++;
    if (*end) return false;
    *out = v;
    return true;
}

MXY_FN bool mxy_str_parse_double(mxy_str s, double *out) {
    if (!s || !*s) return false;
    char *end;
    double v = strtod(s, &end);
    while (*end && mxy_is_space(*end)) end++;
    if (*end) return false;
    *out = v;
    return true;
}
