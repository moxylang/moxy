/* moxy runtime: integer arithmetic. Generated code writes signed + - * / % on
   integers as MXY_ADD(a, b, "file.mxy:line:col") and so on. Debug builds
   (MXY_DEBUG, core.h) panic on signed overflow and on division by zero;
   release builds (and compilers without __builtin_add_overflow) get the
   plain C operator back.
   Unsigned results wrap, as in C, in every build. */
#if defined(__has_builtin)
#if __has_builtin(__builtin_add_overflow)
#define MXY_HAS_OVERFLOW 1
#endif
#elif defined(__GNUC__) && __GNUC__ >= 5
#define MXY_HAS_OVERFLOW 1
#endif

MXY_FN MXY_NORETURN void mxy_overflow(const char *where, const char *op) {
    mxy_panic(where, "integer overflow in '%s'", op);
}

MXY_FN MXY_NORETURN void mxy_divzero(const char *where, const char *op) {
    mxy_panic(where, "integer %s by zero", op[0] == '/' ? "division" : "remainder");
}

/* whether the integer type of x is signed. Neither this nor MXY_NEG compares
   with 0 by <, which gcc's -Wtype-limits calls always false for an unsigned
   type (char is one on arm64) */
#define MXY_SIGNED(x) ((__typeof__(x))-1 < (__typeof__(x))1)

/* whether x is below zero, for an x of any integer type */
#define MXY_NEG(x) ((x) <= 0 && (x) != 0)

/* x.wrapping_add(y): the result in T, modulo 2^bits, in every build */
#define MXY_WRAPPING(OP, T, a, b) ({ T mxy_r_; (void)__builtin_##OP##_overflow((T)(a), (T)(b), &mxy_r_); mxy_r_; })

/* x.checked_add(y): an optional OT holding the result in T, empty on overflow */
#define MXY_CHECKED(OP, OT, T, a, b) ({ OT mxy_o_; T mxy_r_; mxy_o_.some = !__builtin_##OP##_overflow((T)(a), (T)(b), &mxy_r_); mxy_o_.val = mxy_r_; mxy_o_; })

/* % on floating-point values, which C spells fmod; declared here so <math.h> isn't needed */
double fmod(double, double);
float fmodf(float, float);
long double fmodl(long double, long double);

/* the largest and smallest values of integer type T */
#define MXY_TMAX(T) ((T)(MXY_SIGNED((T)0) ? ((((T)1 << (sizeof(T) * 8 - 2)) - 1) * 2 + 1) : (T)-1))
#define MXY_TMIN(T) ((T)(MXY_SIGNED((T)0) ? -MXY_TMAX(T) - 1 : 0))

/* x.saturating_add(y): the result in T, clamped to T's range */
#define MXY_SATURATING(OP, T, a, b) ({                                                                   \
    T mxy_a_ = (T)(a), mxy_b_ = (T)(b), mxy_r_;                                                          \
    if (__builtin_##OP##_overflow(mxy_a_, mxy_b_, &mxy_r_))                                              \
        mxy_r_ = mxy_sat_high_##OP(MXY_SIGNED(mxy_r_), MXY_NEG(mxy_a_), MXY_NEG(mxy_b_)) ? MXY_TMAX(T)   \
                                                                                          : MXY_TMIN(T); \
    mxy_r_; })

/* which end an overflowing result saturates to */
MXY_INLINE int mxy_sat_high_add(int sig, int an, int bn) { (void)an; return !sig || !bn; }
MXY_INLINE int mxy_sat_high_sub(int sig, int an, int bn) { (void)an; return sig && bn; }
MXY_INLINE int mxy_sat_high_mul(int sig, int an, int bn) { return !sig || an == bn; }

#if !MXY_DEBUG || !defined(MXY_HAS_OVERFLOW)
#define MXY_ADD(a, b, loc) ((a) + (b))
#define MXY_SUB(a, b, loc) ((a) - (b))
#define MXY_MUL(a, b, loc) ((a) * (b))
#define MXY_DIV(a, b, loc) ((a) / (b))
#define MXY_MOD(a, b, loc) ((a) % (b))
#define MXY_SET(OP, SYM, lv, b, loc) ((lv) SYM (b))
#define MXY_PRE(OP, SYM, lv, loc) (SYM(lv))
#define MXY_POST(OP, SYM, lv, loc) ((lv)SYM)
#else
/* operands are promoted (+ 0) first: the builtins reject bool and enum operands */
#define MXY_ARITH_(OP, SYM, a, b, loc) ({                                                    \
    __auto_type mxy_a_ = (a) + 0;                                                           \
    __auto_type mxy_b_ = (b) + 0;                                                           \
    __typeof__(mxy_a_ SYM mxy_b_) mxy_r_;                                                   \
    if (__builtin_##OP##_overflow(mxy_a_, mxy_b_, &mxy_r_) && MXY_SIGNED(mxy_r_))           \
        mxy_overflow(loc, #SYM);                                                            \
    mxy_r_; })
#define MXY_ADD(a, b, loc) MXY_ARITH_(add, +, a, b, loc)
#define MXY_SUB(a, b, loc) MXY_ARITH_(sub, -, a, b, loc)
#define MXY_MUL(a, b, loc) MXY_ARITH_(mul, *, a, b, loc)
/* x / 0 and x % 0 panic; MIN / -1 overflows; MIN % -1 is 0 */
#define MXY_DIVIDE_(SYM, a, b, loc) ({                                                       \
    __auto_type mxy_a_ = (a) + 0;                                                           \
    __auto_type mxy_b_ = (b) + 0;                                                           \
    __typeof__(mxy_a_ SYM mxy_b_) mxy_r_;                                                   \
    if (mxy_b_ == 0) mxy_divzero(loc, #SYM);                                                \
    if (MXY_SIGNED(mxy_r_) && (__typeof__(mxy_r_))mxy_b_ == (__typeof__(mxy_r_))-1) {       \
        if (__builtin_sub_overflow((__typeof__(mxy_r_))0, mxy_a_, &mxy_r_)) {               \
            if (#SYM[0] == '/') mxy_overflow(loc, #SYM);                                    \
            mxy_r_ = 0;                                                                     \
        } else if (#SYM[0] == '%') {                                                        \
            mxy_r_ = 0;                                                                     \
        }                                                                                   \
    } else {                                                                                \
        mxy_r_ = mxy_a_ SYM mxy_b_;                                                         \
    }                                                                                       \
    mxy_r_; })
#define MXY_DIV(a, b, loc) MXY_DIVIDE_(/, a, b, loc)
#define MXY_MOD(a, b, loc) MXY_DIVIDE_(%, a, b, loc)
/* compound assignment (MXY_SET(ADD, +=, x, y, loc)) and ++/-- (MXY_POST(ADD, ++, i, loc)):
   the place is evaluated once, through a pointer */
#define MXY_SET(OP, SYM, lv, b, loc) ({                                                           \
    __typeof__(&(lv)) mxy_p_ = &(lv);                                                       \
    *mxy_p_ = MXY_##OP(*mxy_p_, b, loc); })
#define MXY_PRE(OP, SYM, lv, loc) ({                                                              \
    __typeof__(&(lv)) mxy_p_ = &(lv);                                                       \
    *mxy_p_ = MXY_##OP(*mxy_p_, 1, loc); })
#define MXY_POST(OP, SYM, lv, loc) ({                                                             \
    __typeof__(&(lv)) mxy_p_ = &(lv);                                                       \
    __typeof__(*mxy_p_) mxy_old_ = *mxy_p_;                                                 \
    *mxy_p_ = MXY_##OP(mxy_old_, 1, loc);                                                   \
    mxy_old_; })
#endif
