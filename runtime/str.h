/* moxy runtime: strings (immutable, reference counted, NUL terminated) */
#define MXY_STRHDR(s) ((mxy_strhdr *)(s) - 1)
#define MXY_LIT(name, text) static struct { mxy_strhdr h; char s[sizeof(text)]; } name __attribute__((unused)) = {{-1, (int64_t)sizeof(text) - 1}, text}
#if (defined(__APPLE__))
#define MXY_MALLOC_SIZE(p) malloc_size(p)
#endif
#if !(defined(__APPLE__))
#if (defined(__linux__))
#define MXY_MALLOC_SIZE(p) malloc_usable_size(p)
#endif
#if !(defined(__linux__))
#define MXY_MALLOC_SIZE(p) ((size_t)0)
#endif
#endif
#if (defined(__GNUC__))
#define MXY_EXTENT(t) __attribute__((noinline, alloc_size(2))) t
#endif
#if !(defined(__GNUC__))
#define mxy_str_extent(p, n) (p)
#endif
typedef struct mxy_strhdr mxy_strhdr;
typedef struct mxy_split mxy_split;
struct mxy_strhdr {
    int64_t rc;
    int64_t len;
};
struct mxy_split {
    const char *s;
    const char *sep;
    int64_t at;
    int64_t cap;
    int done;
};
typedef const char *mxy_str;
MXY_INLINE const char *mxy_cstr(const char *s) {
    return (s ? s : "");
}

MXY_FN char *mxy_str_alloc(int64_t len) {
    mxy_strhdr *h = ((mxy_strhdr *)mxy_valloc(((sizeof(mxy_strhdr) + ((size_t)len)) + 1)));
    (h->rc = 1);
    (h->len = len);
    char *s = ((char *)(h + 1));
    (s[len] = '\0');
    return s;
}

MXY_FN const char *mxy_str_fromn(const char *p, int64_t n) {
    char *s = mxy_str_alloc(n);
    if (n) memcpy(s, p, ((size_t)n));
    return s;
}

MXY_FN const char *mxy_str_from(const char *p) {
    if (!p) return NULL;
    return mxy_str_fromn(p, ((int64_t)strlen(p)));
}

MXY_FN const char *mxy_str_from_buf(mxy_buf *b) {
    const char *s = mxy_str_fromn((b->data ? b->data : ""), b->len);
    mxy_buf_drop(b);
    return s;
}

MXY_FN const char *mxy_str_from_fmt(mxy_buf *b) {
    if (b->len >= 0) return mxy_str_from_buf(b);
    (b->len = 0);
    mxy_buf_drop(b);
    return NULL;
}

MXY_INLINE const char *mxy_str_retain(const char *s) {
    if (s) mxy_rc_inc((&MXY_STRHDR(s)->rc));
    return s;
}

#if (defined(__GNUC__) && !defined(__clang__))
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wfree-nonheap-object"
#endif
MXY_INLINE void mxy_str_release(const char *s) {
    if (s && mxy_rc_dec((&MXY_STRHDR(s)->rc))) mxy_vfree(MXY_STRHDR(s));
}

#if (defined(__GNUC__) && !defined(__clang__))
#pragma GCC diagnostic pop
#endif
MXY_INLINE void mxy_str_share(const char *s) {
#ifdef MXY_CYCLES
    if (mxy_cyc_visit) return;
#endif
    if (s) mxy_rc_mark((&MXY_STRHDR(s)->rc));
}

MXY_INLINE int64_t mxy_str_len(const char *s) {
    return (s ? MXY_STRHDR(s)->len : 0);
}

MXY_FN const char *mxy_str_concat(const char *a, const char *b) {
    int64_t la = mxy_str_len(a);
    int64_t lb = mxy_str_len(b);
    char *s = mxy_str_alloc((la + lb));
    if (la) memcpy(s, a, ((size_t)la));
    if (lb) memcpy((s + la), b, ((size_t)lb));
    return s;
}

#if (defined(__APPLE__))
extern size_t malloc_size(const void *ptr);
#endif
#if !(defined(__APPLE__))
#if (defined(__linux__))
extern size_t malloc_usable_size(void *ptr);
#endif
#endif
#if (defined(__GNUC__))
MXY_FN MXY_EXTENT(void *) mxy_str_extent(void *p, size_t n) {
    ((void)n);
    return p;
}

#endif
MXY_FN void mxy_str_appendv(const char **sp, int64_t n, const char *const *parts) {
    const char *a = (*sp);
    uintptr_t old = ((uintptr_t)a);
    int64_t la = mxy_str_len(a);
    int64_t total = la;
    for (int64_t i = 0; i < n; (i++)) (total += mxy_str_len(parts[i]));
    int reuse = (a && mxy_rc_unique((&MXY_STRHDR(a)->rc)));
    char *s;
    if (reuse) {
        if (total == la) return;
        mxy_strhdr *h = MXY_STRHDR(a);
        size_t need = ((sizeof(mxy_strhdr) + ((size_t)total)) + 1);
#ifdef MXY_GATES
        size_t have = (mxy_gate_in_span(h) ? mxy_gate_size(h) : MXY_MALLOC_SIZE(h));
#else
        size_t have = MXY_MALLOC_SIZE(h);
#endif
        if (have < need) (h = ((mxy_strhdr *)mxy_vrealloc(h, (have ? (need + (need / 2)) : need))));
        else
            (h = ((mxy_strhdr *)mxy_str_extent(h, have)));
        (h->len = total);
        (s = ((char *)(h + 1)));
    } else {
        (s = mxy_str_alloc(total));
        if (la) memcpy(s, a, ((size_t)la));
    }
    int64_t at = la;
    for (int64_t i = 0; i < n; (i++)) {
        int self = (((uintptr_t)parts[i]) == old);
        int64_t lp = (self ? la : mxy_str_len(parts[i]));
        if (lp) memcpy((s + at), (self ? s : parts[i]), ((size_t)lp));
        (at += lp);
    }
    (s[total] = '\0');
    if (!reuse) mxy_str_release(a);
    ((*sp) = s);
}

MXY_INLINE void mxy_str_append(const char **sp, const char *b) {
    mxy_str_appendv(sp, 1, (&b));
}

MXY_FN const char *mxy_str_concatv(int64_t n, const char *const *parts) {
    const char *s = NULL;
    mxy_str_appendv((&s), n, parts);
    return s;
}

MXY_FN bool mxy_str_eq(const char *a, const char *b) {
    if (a == b) return true;
    if ((!a) || (!b)) return false;
    int64_t n = mxy_str_len(a);
    return ((n == mxy_str_len(b)) && (memcmp(a, b, ((size_t)n)) == 0));
}

MXY_FN int mxy_str_cmp(const char *a, const char *b) {
    int64_t la = mxy_str_len(a);
    int64_t lb = mxy_str_len(b);
    int64_t n = ((la < lb) ? la : lb);
    int c = (n ? memcmp(a, b, ((size_t)n)) : 0);
    if (c) return ((c < 0) ? (-1) : 1);
    return ((la > lb) - (la < lb));
}

MXY_FN MXY_FAIL(void) mxy_str_oob(int64_t i, int64_t n, const char *loc) {
    mxy_panic(loc, "string index %lld out of range (length %lld)", ((long long)i), ((long long)n));
}

MXY_INLINE char mxy_str_at(const char *s, int64_t i, const char *loc) {
    int64_t n = mxy_str_len(s);
    if (__builtin_expect((((uint64_t)i) >= ((uint64_t)n)), 0)) mxy_str_oob(i, n, loc);
    return s[i];
}

MXY_FN const char *mxy_str_slice(const char *s, int64_t a, int64_t b, const char *loc) {
    int64_t n = mxy_str_len(s);
    if (((a < 0) || (b < a)) || (b > n))
        mxy_panic(loc, "string slice [%lld, %lld) out of range (length %lld)", ((long long)a), ((long long)b), ((long long)n));
    return mxy_str_fromn((s + a), (b - a));
}

MXY_INLINE mxy_split mxy_split_of(const char *s, const char *sep) {
    mxy_split it = {s, sep, 0, 0, 0};
    return it;
}

MXY_FN void mxy_split_piece(mxy_split *it, const char **cur, const char *p, int64_t n) {
    char *d = ((char *)(*cur));
    if (((!d) || (n > it->cap)) || (!mxy_rc_unique((&MXY_STRHDR(d)->rc)))) {
        mxy_str_release((*cur));
        (it->cap = ((n < 32) ? 32 : n));
        mxy_strhdr *h = ((mxy_strhdr *)mxy_valloc(((sizeof(mxy_strhdr) + ((size_t)it->cap)) + 1)));
        (h->rc = 1);
        (d = ((char *)(h + 1)));
        ((*cur) = d);
    }
    if (n) memcpy(d, p, ((size_t)n));
    (d[n] = '\0');
    (MXY_STRHDR(d)->len = n);
}

MXY_FN bool mxy_split_next(mxy_split *it, const char **cur) {
    if (it->done) return false;
    int64_t n = mxy_str_len(it->s);
    int64_t m = mxy_str_len(it->sep);
    const char *s = (it->s ? it->s : "");
    if (m == 0) {
        if (it->at >= n) {
            (it->done = 1);
            return false;
        }
        mxy_split_piece(it, cur, (s + (it->at++)), 1);
        return true;
    }
    int64_t end = (-1);
    if (m == 1) {
        const char *p = ((it->at < n) ? ((const char *)memchr((s + it->at), it->sep[0], ((size_t)(n - it->at)))) : NULL);
        if (p) (end = (p - s));
    } else {
        for (int64_t i = it->at; (i + m) <= n; (i++)) {
            if (memcmp((s + i), it->sep, ((size_t)m)) == 0) {
                (end = i);
                break;
            }
        }
    }
    if (end < 0) {
        (it->done = 1);
        (end = n);
    }
    mxy_split_piece(it, cur, (s + it->at), (end - it->at));
    (it->at = (end + m));
    return true;
}

MXY_FN int64_t mxy_str_find(const char *s, const char *sub) {
    if ((!s) || (!sub)) return ((sub && (!(*sub))) ? 0 : (-1));
    const char *p = strstr(s, sub);
    return (p ? ((int64_t)(p - s)) : (-1));
}

MXY_FN bool mxy_str_contains(const char *s, const char *sub) {
    return (mxy_str_find(s, sub) >= 0);
}

MXY_FN bool mxy_str_starts_with(const char *s, const char *p) {
    int64_t n = mxy_str_len(p);
    return ((n <= mxy_str_len(s)) && ((n == 0) || (memcmp(s, p, ((size_t)n)) == 0)));
}

MXY_FN bool mxy_str_ends_with(const char *s, const char *p) {
    int64_t n = mxy_str_len(p);
    int64_t m = mxy_str_len(s);
    return ((n <= m) && ((n == 0) || (memcmp(((s + m) - n), p, ((size_t)n)) == 0)));
}

MXY_FN const char *mxy_str_upper(const char *s) {
    int64_t n = mxy_str_len(s);
    char *r = mxy_str_alloc(n);
    for (int64_t i = 0; i < n; (i++)) (r[i] = ((char)(((s[i] >= 'a') && (s[i] <= 'z')) ? (s[i] - 32) : s[i])));
    return r;
}

MXY_FN const char *mxy_str_lower(const char *s) {
    int64_t n = mxy_str_len(s);
    char *r = mxy_str_alloc(n);
    for (int64_t i = 0; i < n; (i++)) (r[i] = ((char)(((s[i] >= 'A') && (s[i] <= 'Z')) ? (s[i] + 32) : s[i])));
    return r;
}

MXY_INLINE int mxy_is_space(char c) {
    return ((((((c == ' ') || (c == '\t')) || (c == '\n')) || (c == '\r')) || (c == '\f')) || (c == '\v'));
}

MXY_FN const char *mxy_str_trim(const char *s) {
    int64_t a = 0;
    int64_t b = mxy_str_len(s);
    while ((a < b) && mxy_is_space(s[a])) {
        (a++);
    }
    while ((b > a) && mxy_is_space(s[(b - 1)])) {
        (b--);
    }
    return mxy_str_fromn((s ? (s + a) : ""), (b - a));
}

MXY_FN const char *mxy_str_replace(const char *s, const char *from, const char *to) {
    int64_t n = mxy_str_len(s);
    int64_t fl = mxy_str_len(from);
    int64_t tl = mxy_str_len(to);
    if (!fl) return mxy_str_retain((s ? s : mxy_str_fromn("", 0)));
    mxy_buf b = {0};
    for (int64_t i = 0; i < n; ) {
        if (((i + fl) <= n) && (memcmp((s + i), from, ((size_t)fl)) == 0)) {
            mxy_buf_put((&b), (to ? to : ""), tl);
            (i += fl);
        } else {
            mxy_buf_putc((&b), s[(i++)]);
        }
    }
    return mxy_str_from_buf((&b));
}

MXY_FN const char *mxy_str_repeat(const char *s, int64_t times) {
    int64_t n = mxy_str_len(s);
    if (times < 0) (times = 0);
    char *r = mxy_str_alloc((n * times));
    for (int64_t i = 0; i < times; (i++)) memcpy((r + (i * n)), s, ((size_t)n));
    return r;
}

MXY_FN bool mxy_str_parse_long(const char *s, long *out) {
    if ((!s) || (!(*s))) return false;
    char *end;
    long v = strtol(s, (&end), 10);
    while ((*end) && mxy_is_space((*end))) {
        (end++);
    }
    if (*end) return false;
    ((*out) = v);
    return true;
}

MXY_FN bool mxy_str_parse_double(const char *s, double *out) {
    if ((!s) || (!(*s))) return false;
    char *end;
    double v = strtod(s, (&end));
    while ((*end) && mxy_is_space((*end))) {
        (end++);
    }
    if (*end) return false;
    ((*out) = v);
    return true;
}

