/* moxy runtime: dyn values. A dyn is a fat value: a reference-counted box holding a
   copy of the value, and a pointer to the static vtable of that value's impl. Every
   vtable starts with a mxy_vt head, which the box keeps too so it can drop its value. */
#define MXY_BOX_DATA(p) ((void *)((char *)(p) + sizeof(mxy_box)))
typedef struct mxy_vt mxy_vt;
typedef struct mxy_box mxy_box;
typedef struct mxy_dyn mxy_dyn;
struct mxy_vt {
    void (*drop)(void *);
    void (*fmt)(mxy_buf *, const void *);
    const char *name;
    size_t size;
    void (*share)(const void *);
    void (*keep)(void *, const void *, void *, const char *);
};
struct mxy_box {
    int64_t rc;
    const mxy_vt *vt;
};
struct mxy_dyn {
    mxy_box *p;
    const void *vt;
};
MXY_INLINE void *mxy_dyn_data(mxy_dyn d) {
    return MXY_BOX_DATA(d.p);
}

MXY_FN mxy_dyn mxy_dyn_box(const void *src, size_t size, const void *vt) {
    mxy_box *p = ((mxy_box *)mxy_vzalloc((sizeof(mxy_box) + (size ? size : 1))));
    (p->rc = 1);
    (p->vt = ((const mxy_vt *)vt));
    memcpy(MXY_BOX_DATA(p), src, size);
    mxy_dyn d = {p, vt};
    return d;
}

MXY_INLINE mxy_dyn mxy_dyn_retain(mxy_dyn d) {
    if (d.p) {
        mxy_rc_inc((&d.p->rc));
    }
    return d;
}

MXY_FN void mxy_dyn_finish(void *q) {
    mxy_box *p = ((mxy_box *)q);
    if (p->vt->drop) {
        (p->vt->drop)(MXY_BOX_DATA(p));
    }
    mxy_vfree(p);
}

MXY_INLINE void mxy_dyn_release(mxy_dyn d) {
    if (d.p && mxy_rc_dec((&d.p->rc))) {
        mxy_drop_deep(d.p, mxy_dyn_finish);
    }
}

MXY_FN void mxy_dyn_share_box(void *q) {
    mxy_box *p = ((mxy_box *)q);
    (p->vt->share)(MXY_BOX_DATA(p));
}

MXY_FN void mxy_dyn_share(mxy_dyn d) {
    if ((d.p && mxy_rc_mark((&d.p->rc))) && d.p->vt->share) {
        mxy_share_deep(d.p, mxy_dyn_share_box);
    }
}

MXY_FN mxy_dyn mxy_dyn_check(mxy_dyn d, const char *loc) {
    if (!d.p) {
        mxy_panic(loc, "call through an empty dyn value");
    }
    return d;
}

MXY_FN void mxy_copy_dyn(void *dst, const void *src) {
    ((*((mxy_dyn *)dst)) = mxy_dyn_retain((*((const mxy_dyn *)src))));
}

MXY_FN void mxy_drop_dyn(void *p) {
    mxy_dyn_release((*((mxy_dyn *)p)));
}

MXY_FN void mxy_fmtp_dyn(mxy_buf *b, const void *p, int nested) {
    ((void)nested);
    const mxy_dyn *d = ((const mxy_dyn *)p);
    if (!d->p) {
        mxy_buf_puts(b, "null");
    } else {
        (d->p->vt->fmt)(b, MXY_BOX_DATA(d->p));
    }
}

MXY_FN void mxy_share_dyn(const void *p) {
    mxy_dyn_share((*((const mxy_dyn *)p)));
}

static const mxy_vw mxy_vw_dyn __attribute__((unused)) = {sizeof(mxy_dyn), mxy_copy_dyn, mxy_drop_dyn, mxy_eq_ptr, mxy_hash_ptr, NULL, mxy_fmtp_dyn, "dyn", mxy_share_dyn};
