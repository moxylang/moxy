/* moxy runtime: a piece for tests/runtime/run.sh */
#define MXY_PIECE_HALF(x) ((x) / 2)
#if !defined(MXY_PIECE_WIDE)
#define MXY_PIECE_WIDE 0
#endif
#if !defined(MXY_PIECE_WIDE)
#define MXY_PIECE_NARROW 1
#endif
typedef struct mxy_piece mxy_piece;
struct mxy_piece {
    int64_t rc;
    const char *name;
};
static int mxy_pieces __attribute__((unused));
static MXY_TLS mxy_piece *mxy_piece_cur __attribute__((unused));
MXY_FN MXY_NORETURN void mxy_piece_fail(const char *loc);
MXY_INLINE int64_t mxy_piece_count(mxy_piece *p) {
    return (p->rc + 1);
}

MXY_FN mxy_piece *mxy_piece_new(void) {
    mxy_piece *p = ((mxy_piece *)calloc(1, sizeof(mxy_piece)));
    if (!p) mxy_piece_fail("out of memory");
    (p->name = "piece");
    (mxy_pieces++);
    return p;
}

#if defined(MXY_THREADS)
MXY_FN void mxy_piece_set(mxy_piece *p) {
    (mxy_piece_cur = p);
}

MXY_FN void mxy_piece_clear(void) {
    (mxy_piece_cur = NULL);
}

#endif
static const mxy_piece mxy_piece_none __attribute__((unused)) = {(-1), "none"};
MXY_FN MXY_NORETURN void mxy_piece_fail(const char *loc) {
    fputs(loc, stderr);
    abort();
}

