/* moxy runtime: copying values out of gates (runtime/arena.h). Only programs
   that use `gate { ... }` compile this.

   keep(v, to): v is owned, and so is the result, which lives in `to` (a gate,
   or NULL for the heap) or somewhere older. A value whose own memory is old
   enough is returned as it is: by the gate rule, everything it holds is at
   least as old. Otherwise it is copied into `to`, what it holds is kept the
   same way, and the original is released.

   A ref struct has identity, so it can't be copied: one that would outlive
   its gate is a panic here. The compiler rejects the cases it can see; this
   catches the ones that go through code it compiled without knowing about the
   gate (a callee storing into an object it was handed, a global, a closure).
   `weak` and `unowned` references to a gate's objects are held to the same
   rule. */
#ifdef MXY_GATES
typedef void (*mxy_keepf)(void *p, mxy_gate *to, const char *loc); /* keeps the value at p in place */

MXY_FN MXY_NORETURN void mxy_gate_escape(const char *what, const void *p, const char *loc) {
    mxy_gate *g = mxy_gate_of(p);
    mxy_panic(loc, "%s made inside the gate at %s would outlive it here; it can't be copied out. Make it before the gate opens",
              what, g && g->loc ? g->loc : "?");
}

MXY_FN mxy_str mxy_str_keep_out(mxy_str s, mxy_gate *to) {
    mxy_gate *was = mxy_gate_to(to);
    mxy_str c = mxy_str_fromn(s, mxy_str_len(s));
    mxy_gate_back(was);
    mxy_str_release(s);
    return c;
}

MXY_INLINE mxy_str mxy_str_keep(mxy_str s, mxy_gate *to, const char *loc) {
    (void)loc;
    /* a literal is immortal: older than any gate, and nothing to release */
    return !s || MXY_STRHDR(s)->rc < 0 || mxy_gate_holds(s, to) ? s : mxy_str_keep_out(s, to);
}

MXY_FN void mxy_keepp_str(void *p, mxy_gate *to, const char *loc) { *(mxy_str *)p = mxy_str_keep(*(mxy_str *)p, to, loc); }

MXY_FN mxy_list *mxy_list_keep_out(mxy_list *l, mxy_gate *to, mxy_keepf keep, const char *loc) {
    mxy_gate *was = mxy_gate_to(to);
    mxy_list *c = mxy_list_new(l->vw, l->len);
    for (int64_t i = 0; i < l->len; i++) {
        mxy_vw_copy(l->vw, MXY_AT(c, i), MXY_AT(l, i));
        if (keep) keep(MXY_AT(c, i), to, loc);
    }
    c->len = l->len;
    mxy_gate_back(was);
    mxy_list_release(l);
    return c;
}

/* keep: how to keep one element, or NULL when its elements are plain values */
MXY_INLINE mxy_list *mxy_list_keep(mxy_list *l, mxy_gate *to, mxy_keepf keep, const char *loc) {
    return !l || mxy_gate_holds(l, to) ? l : mxy_list_keep_out(l, to, keep, loc);
}

MXY_FN mxy_map *mxy_map_keep_out(mxy_map *m, mxy_gate *to, mxy_keepf kkeep, mxy_keepf vkeep, const char *loc) {
    mxy_gate *was = mxy_gate_to(to);
    mxy_map *c = mxy_map_clone(m);
    for (int64_t s = 0; s < c->count; s++) {
        if (!MXY_ENTRY(c, s)->live) continue;
        if (kkeep) kkeep(MXY_KEY(c, s), to, loc);
        if (vkeep) vkeep(MXY_VAL(c, s), to, loc);
    }
    mxy_gate_back(was);
    mxy_map_release(m);
    return c;
}

MXY_INLINE mxy_map *mxy_map_keep(mxy_map *m, mxy_gate *to, mxy_keepf kkeep, mxy_keepf vkeep, const char *loc) {
    return !m || mxy_gate_holds(m, to) ? m : mxy_map_keep_out(m, to, kkeep, vkeep, loc);
}

/* a view of a gate's list leaving it: the elements it sees, copied into a list of their own */
MXY_FN mxy_slice mxy_slice_keep_out(mxy_slice s, mxy_gate *to, mxy_keepf keep, const char *loc) {
    mxy_gate *was = mxy_gate_to(to);
    mxy_list *l = mxy_list_new(s.vw, s.len);
    for (int64_t i = 0; i < s.len; i++) {
        mxy_vw_copy(s.vw, MXY_AT(l, i), s.data + (size_t)i * s.vw->size);
        if (keep) keep(MXY_AT(l, i), to, loc);
    }
    l->len = s.len;
    mxy_gate_back(was);
    mxy_slice r = mxy_slice_view(l, s.vw, 0, s.len);
    mxy_list_release(l);
    mxy_slice_release(s);
    return r;
}

MXY_INLINE mxy_slice mxy_slice_keep(mxy_slice s, mxy_gate *to, mxy_keepf keep, const char *loc) {
    if (!s.owner || mxy_gate_holds(s.owner, to)) {
        if (!s.data || mxy_gate_fits(s.data, to)) return s;
    }
    return mxy_slice_keep_out(s, to, keep, loc);
}

MXY_FN MXY_NORETURN void mxy_obj_escape(const void *o, const char *loc) {
    char what[160];
    snprintf(what, sizeof what, "a ref struct %s", ((const mxy_obj *)o)->type->name ? ((const mxy_obj *)o)->type->name : "");
    mxy_gate_escape(what, o, loc);
}

/* strong, weak and unowned references alike */
MXY_INLINE void *mxy_obj_keep(void *o, mxy_gate *to, const char *loc) {
    if (o && !(((mxy_obj *)o)->count & MXY_OBJ_IMMORTAL) && !mxy_gate_holds(o, to)) mxy_obj_escape(o, loc);
    return o;
}

MXY_FN void mxy_keepp_obj(void *p, mxy_gate *to, const char *loc) { mxy_obj_keep(*(void **)p, to, loc); }

MXY_FN mxy_fn *mxy_fn_keep_out(mxy_fn *f, mxy_gate *to, const char *loc) {
    if (!f->keep) mxy_gate_escape("a closure", f, loc);
    return f->keep(f, to, loc);
}

MXY_INLINE mxy_fn *mxy_fn_keep(mxy_fn *f, mxy_gate *to, const char *loc) {
    return !f || f->rc < 0 || mxy_gate_holds(f, to) ? f : mxy_fn_keep_out(f, to, loc);
}

MXY_FN void mxy_keepp_fn(void *p, mxy_gate *to, const char *loc) { *(mxy_fn **)p = mxy_fn_keep(*(mxy_fn **)p, to, loc); }

MXY_FN mxy_dyn mxy_dyn_keep_out(mxy_dyn d, mxy_gate *to, const char *loc) {
    const mxy_vt *vt = d.p->vt;
    if (!vt->keep) mxy_gate_escape("a dyn value", d.p, loc);
    mxy_gate *was = mxy_gate_to(to);
    mxy_box *p = (mxy_box *)mxy_vzalloc(sizeof(mxy_box) + (vt->size ? vt->size : 1));
    mxy_gate_back(was);
    p->rc = 1;
    p->vt = vt;
    vt->keep(MXY_BOX_DATA(p), MXY_BOX_DATA(d.p), to, loc);
    mxy_dyn r = {p, d.vt};
    mxy_dyn_release(d);
    return r;
}

MXY_INLINE mxy_dyn mxy_dyn_keep(mxy_dyn d, mxy_gate *to, const char *loc) {
    return !d.p || mxy_gate_holds(d.p, to) ? d : mxy_dyn_keep_out(d, to, loc);
}

MXY_FN void mxy_keepp_dyn(void *p, mxy_gate *to, const char *loc) { *(mxy_dyn *)p = mxy_dyn_keep(*(mxy_dyn *)p, to, loc); }

/* where an element stored into the list or map c ends up: c itself when it is
   changed in place, a new one in the allocation target when it is copied
   first; whichever of the two is older */
MXY_INLINE mxy_gate *mxy_gate_for(const void *c) {
    mxy_gate *g = c ? mxy_gate_of(c) : mxy_gate_target;
    return mxy_gate_depth(g) < mxy_gate_depth(mxy_gate_target) ? g : mxy_gate_target;
}

/* `x = T{...}` reusing the object x holds (mxy_obj_reuse) only when it sits
   where a new one would go (a shared ref struct, or any object under
   --gate-stress, always goes on the heap): a heap object reused inside a gate
   would hold the gate's values */
MXY_INLINE void *mxy_gate_reuse(void *slot, const mxy_type *t, mxy_site *site) {
    void *o;
    memcpy(&o, slot, sizeof o);
#ifdef MXY_GATE_STRESS
    mxy_gate *want = NULL;
#else
    mxy_gate *want = t->sendable ? NULL : mxy_gate_target;
#endif
    if (o && mxy_gate_of(o) != want) return NULL;
    return mxy_obj_reuse(slot, t, site);
}

MXY_INLINE mxy_list *mxy_gate_refill(mxy_list **slot, const mxy_vw *vw, int64_t n, const void *elems) {
    if (*slot && mxy_gate_of(*slot) != mxy_gate_target) return mxy_list_from(vw, n, elems);
    return mxy_list_refill(slot, vw, n, elems);
}
#endif
