/* moxy runtime: closures. Captured values live after the header; `fn` takes
   the closure itself as its first argument. `share` marks the captured values
   shared (NULL without captures, or in programs that start no threads); `keep`
   copies the closure out of a gate (runtime/gate.h; only in programs with gates). */
typedef struct mxy_fn mxy_fn;
struct mxy_fn {
    int64_t rc;
    void *fn;
    void (*drop)(mxy_fn *);
    void (*share)(mxy_fn *);
    mxy_fn *(*keep)(mxy_fn *, void *, const char *);
};
MXY_INLINE mxy_fn *mxy_fn_retain(mxy_fn *f) {
    if (f) mxy_rc_inc((&f->rc));
    return f;
}

MXY_FN void mxy_fn_finish(void *p) {
    mxy_fn *f = ((mxy_fn *)p);
    if (f->drop) (f->drop)(f);
    mxy_vfree(f);
}

MXY_INLINE void mxy_fn_release(mxy_fn *f) {
    if (f && mxy_rc_dec((&f->rc))) mxy_drop_deep(f, mxy_fn_finish);
}

MXY_FN void mxy_fn_share_env(void *p) {
    mxy_fn *f = ((mxy_fn *)p);
    (f->share)(f);
}

MXY_FN void mxy_fn_share(mxy_fn *f) {
    if ((f && mxy_rc_mark((&f->rc))) && f->share) mxy_share_deep(f, mxy_fn_share_env);
}

MXY_FN MXY_NORETURN void mxy_fn_null(const char *loc) {
    mxy_panic(loc, "call of a null closure");
}

MXY_INLINE mxy_fn *mxy_fn_check(mxy_fn *f, const char *loc) {
    if (!f) mxy_fn_null(loc);
    return f;
}

MXY_FN void mxy_copy_fn(void *dst, const void *src) {
    ((*((mxy_fn **)dst)) = mxy_fn_retain((*((mxy_fn *const *)src))));
}

MXY_FN void mxy_drop_fn(void *p) {
    mxy_fn_release((*((mxy_fn **)p)));
}

MXY_FN void mxy_fmtp_fn(mxy_buf *b, const void *p, int nested) {
    ((void)p);
    ((void)nested);
    mxy_buf_puts(b, "<fn>");
}

MXY_FN void mxy_share_fn(const void *p) {
    mxy_fn_share((*((mxy_fn *const *)p)));
}

static const mxy_vw mxy_vw_fn __attribute__((unused)) = {sizeof(mxy_fn *), mxy_copy_fn, mxy_drop_fn, mxy_eq_ptr, mxy_hash_ptr, NULL, mxy_fmtp_fn, "fn", mxy_share_fn};
