/* moxy runtime: slices, views of lists, C arrays and other slices. A view of a list
   holds a reference to it (counted in the list's views as well as its rc), so the
   storage outlives the list variable; a view of a C array holds nothing. */
typedef struct mxy_slice {
    char *data;
    int64_t len;
    const mxy_vw *vw;  /* the element type */
    mxy_list *owner;   /* the list holding the elements, or NULL */
} mxy_slice;

/* a..b, a..=b, a.. (also a[..b] and a[..], with a = 0) */
enum { MXY_RANGE, MXY_RANGE_INCL, MXY_RANGE_OPEN };

/* the end of a range over n elements, or a panic naming the range */
MXY_FN int64_t mxy_range_end(int64_t a, int64_t b, int mode, int64_t n, const char *what, const char *loc) {
    int64_t end = mode == MXY_RANGE_OPEN ? n : mode == MXY_RANGE ? b : b == INT64_MAX ? -1 : b + 1;
    if (a >= 0 && a <= end && end <= n) return end;
    if (mode == MXY_RANGE_OPEN)
        mxy_panic(loc, "slice %lld.. out of range for %s of length %lld", (long long)a, what, (long long)n);
    mxy_panic(loc, "slice %lld..%s%lld out of range for %s of length %lld", (long long)a, mode == MXY_RANGE_INCL ? "=" : "",
              (long long)b, what, (long long)n);
}

MXY_INLINE void mxy_list_views_add(mxy_list *l, int64_t n) {
    if (mxy_rc_shared(&l->rc)) __atomic_fetch_add(&l->views, n, __ATOMIC_RELAXED);
    else l->views += n;
}

MXY_INLINE void mxy_list_view_retain(mxy_list *l) {
    mxy_list_views_add(l, 1);
    mxy_rc_inc(&l->rc);
}

MXY_INLINE mxy_slice mxy_slice_retain(mxy_slice s) {
    if (s.owner) mxy_list_view_retain(s.owner);
    return s;
}

MXY_INLINE void mxy_slice_release(mxy_slice s) {
    if (!s.owner) return;
    mxy_list_views_add(s.owner, -1);
    mxy_list_release(s.owner);
}

MXY_FN mxy_slice mxy_slice_view(mxy_list *l, const mxy_vw *vw, int64_t a, int64_t end) {
    if (!l) return (mxy_slice){NULL, 0, vw, NULL};
    mxy_list_view_retain(l);
    return (mxy_slice){MXY_AT(l, a), end - a, vw, l};
}

/* a view of the list in *lp. If other lists share its storage, or another
   thread can see it, it is copied first, so writes through the view reach *lp
   and nothing else */
MXY_FN mxy_slice mxy_slice_list(mxy_list **lp, const mxy_vw *vw, int64_t a, int64_t b, int mode, const char *loc) {
    mxy_list *l = *lp;
    int64_t end = mxy_range_end(a, b, mode, mxy_list_len(l), "list", loc);
    if (l && (mxy_rc_shared(&l->rc) || mxy_rc_load(&l->rc) - __atomic_load_n(&l->views, __ATOMIC_RELAXED) > 1)) {
        mxy_list *c = mxy_list_clone(l, l->vw, l->len);
        mxy_list_release(l);
        *lp = l = c;
    }
    return mxy_slice_view(l, vw, a, end);
}

/* a view the program only reads (comparisons): no copy */
MXY_FN mxy_slice mxy_slice_list_read(mxy_list *l, const mxy_vw *vw, int64_t a, int64_t b, int mode, const char *loc) {
    int64_t end = mxy_range_end(a, b, mode, mxy_list_len(l), "list", loc);
    return mxy_slice_view(l, vw, a, end);
}

MXY_FN mxy_slice mxy_slice_array(void *p, int64_t n, const mxy_vw *vw, int64_t a, int64_t b, int mode, const char *loc) {
    int64_t end = mxy_range_end(a, b, mode, n, "array", loc);
    return (mxy_slice){(char *)p + (size_t)a * vw->size, end - a, vw, NULL};
}

MXY_FN mxy_slice mxy_slice_sub(mxy_slice s, int64_t a, int64_t b, int mode, const char *loc) {
    int64_t end = mxy_range_end(a, b, mode, s.len, "slice", loc);
    if (s.owner) mxy_list_view_retain(s.owner);
    return (mxy_slice){s.data ? s.data + (size_t)a * s.vw->size : NULL, end - a, s.vw, s.owner};
}

MXY_FN mxy_str mxy_str_range(mxy_str s, int64_t a, int64_t b, int mode, const char *loc) {
    int64_t end = mxy_range_end(a, b, mode, mxy_str_len(s), "string", loc);
    return mxy_str_slice(s, a, end, loc);
}

MXY_FN MXY_NORETURN void mxy_slice_oob(int64_t i, int64_t n, const char *loc) {
    mxy_panic(loc, "index %lld out of range for slice of length %lld", (long long)i, (long long)n);
}

MXY_INLINE void *mxy_slice_at(mxy_slice s, int64_t i, const char *loc) {
    if (i < 0 || i >= s.len) mxy_slice_oob(i, s.len, loc);
    return s.data + (size_t)i * s.vw->size;
}

MXY_FN mxy_list *mxy_slice_to_list(mxy_slice s) {
    if (!s.len) return NULL;
    mxy_list *l = mxy_list_new(s.vw, s.len);
    for (int64_t i = 0; i < s.len; i++) mxy_vw_copy(s.vw, MXY_AT(l, i), s.data + (size_t)i * s.vw->size);
    l->len = s.len;
    return l;
}

MXY_FN int64_t mxy_slice_index_of(mxy_slice s, const void *x) {
    for (int64_t i = 0; i < s.len; i++)
        if (mxy_vw_eq(s.vw, s.data + (size_t)i * s.vw->size, x)) return i;
    return -1;
}

/* sorts the viewed elements where they are */
MXY_FN void mxy_slice_sort(mxy_slice s, const char *loc) {
    if (s.len < 2) return;
    if (!s.vw->cmp) mxy_panic(loc, "values of type %s cannot be sorted", s.vw->name);
    char *tmp = (char *)mxy_alloc((size_t)s.len * s.vw->size);
    mxy_merge_sort(s.data, tmp, s.len, s.vw);
    free(tmp);
}

MXY_FN bool mxy_slice_eq(mxy_slice a, mxy_slice b) {
    if (a.len != b.len) return false;
    for (int64_t i = 0; i < a.len; i++)
        if (!mxy_vw_eq(a.vw, a.data + (size_t)i * a.vw->size, b.data + (size_t)i * b.vw->size)) return false;
    return true;
}

MXY_FN void mxy_slice_fmt(mxy_buf *b, mxy_slice s) {
    mxy_buf_putc(b, '[');
    for (int64_t i = 0; i < s.len; i++) {
        if (i) mxy_buf_puts(b, ", ");
        mxy_vw_fmt(s.vw, b, s.data + (size_t)i * s.vw->size, 1);
    }
    mxy_buf_putc(b, ']');
}

MXY_FN void mxy_copy_slice(void *dst, const void *src) { *(mxy_slice *)dst = mxy_slice_retain(*(const mxy_slice *)src); }
MXY_FN void mxy_drop_slice(void *p) { mxy_slice_release(*(mxy_slice *)p); }
MXY_FN bool mxy_eq_slice(const void *a, const void *b) { return mxy_slice_eq(*(const mxy_slice *)a, *(const mxy_slice *)b); }
MXY_FN uint64_t mxy_hash_slice(const void *p) {
    mxy_slice s = *(const mxy_slice *)p;
    uint64_t h = 7;
    for (int64_t i = 0; i < s.len; i++) h = h * 31 + mxy_vw_hash(s.vw, s.data + (size_t)i * s.vw->size);
    return h;
}
MXY_FN void mxy_fmtp_slice(mxy_buf *b, const void *p, int nested) {
    (void)nested;
    mxy_slice_fmt(b, *(const mxy_slice *)p);
}
/* a view of a list shares the list; a view of a C array, the elements it sees */
MXY_FN void mxy_slice_share(mxy_slice s) {
    if (s.owner) mxy_list_share(s.owner);
#ifdef MXY_CYCLES
    else if (mxy_cyc_visit) return; /* the view holds no references of its own */
#endif
    else if (s.vw->share)
        for (int64_t i = 0; i < s.len; i++) s.vw->share(s.data + (size_t)i * s.vw->size);
}
MXY_FN void mxy_share_slice(const void *p) { mxy_slice_share(*(const mxy_slice *)p); }
static const mxy_vw mxy_vw_slice __attribute__((unused)) = {sizeof(mxy_slice), mxy_copy_slice, mxy_drop_slice, mxy_eq_slice, mxy_hash_slice, NULL, mxy_fmtp_slice, "slice", mxy_share_slice};
