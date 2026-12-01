/* moxy runtime: the leak report (debug builds)

   Every `T{...}` that makes a ref object names its allocation site with
   MXY_SITE("file.mxy:line"). In debug builds that is a static counter of the
   objects made there that are still alive, and the object keeps a pointer to it
   after its fields so the count can drop when the object dies. When main
   returns, mxy_leaks prints every site with objects left. Release builds pass
   NULL and track nothing. MOXY_LEAKS=0 turns the report off. With --cycles
   the collector runs first (cycle.h), so only what it can't free is listed. */
typedef struct mxy_site {
    const char *at;
    const char *name; /* the type, set on the first allocation */
    int64_t live;
    struct mxy_site *next;
    int listed;
} mxy_site;

#if MXY_DEBUG
#define MXY_SITE(at) ({ static mxy_site mxy_site_ = {at, 0, 0, 0, 0}; &mxy_site_; })
#else
#define MXY_SITE(at) ((mxy_site *)0)
#endif

static mxy_site *mxy_sites __attribute__((unused));

/* set by the task pool (pool.h): waits a moment for tasks still finishing */
static void (*mxy_leaks_settle)(void) __attribute__((unused));

/* counts are atomic only in programs that start threads */
#ifdef MXY_THREADS
#define MXY_SITE_ADD(s, n) __atomic_fetch_add(&(s)->live, n, __ATOMIC_RELAXED)
#else
#define MXY_SITE_ADD(s, n) ((s)->live += (n))
#endif

MXY_FN void mxy_site_born(mxy_site *s, const char *name) {
    if (!s) return;
    MXY_SITE_ADD(s, 1);
    if (__atomic_load_n(&s->listed, __ATOMIC_ACQUIRE) || __atomic_exchange_n(&s->listed, 1, __ATOMIC_ACQ_REL)) return;
    s->name = name;
    s->next = __atomic_load_n(&mxy_sites, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&mxy_sites, &s->next, s, 1, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) {}
}

MXY_INLINE void mxy_site_died(mxy_site *s) {
    if (s) MXY_SITE_ADD(s, -1);
}

/* called by main's wrapper after main returns: drops the globals (so what they
   hold isn't reported), then lists the sites with objects still alive, in the
   order they first allocated */
MXY_FN void mxy_leaks(void (*drop_globals)(void)) {
#if MXY_DEBUG
    const char *env = getenv("MOXY_LEAKS");
    if (env && strcmp(env, "0") == 0) {
#ifdef MXY_CYCLES
        mxy_cyc_exit();
#endif
        return;
    }
    if (drop_globals) drop_globals();
#ifdef MXY_CYCLES
    mxy_cyc_exit(); /* garbage cycles aren't leaks; with the globals gone, more of them are garbage */
#endif
    int64_t n = 0, left = 0;
    for (mxy_site *s = __atomic_load_n(&mxy_sites, __ATOMIC_ACQUIRE); s; s = s->next) {
        n++;
        if (__atomic_load_n(&s->live, __ATOMIC_ACQUIRE) > 0) left++;
    }
    if (!left) return;
    /* a task can hold objects for an instant after what main waited on (a
       WaitGroup, a socket it closed) let it go: those aren't leaks */
    if (mxy_leaks_settle) mxy_leaks_settle();
    left = 0;
    mxy_site **all = (mxy_site **)mxy_alloc((size_t)n * sizeof(mxy_site *));
    int64_t i = n;
    for (mxy_site *s = __atomic_load_n(&mxy_sites, __ATOMIC_ACQUIRE); s; s = s->next) all[--i] = s;
    fflush(stdout);
    for (i = 0; i < n; i++) {
        int64_t live = __atomic_load_n(&all[i]->live, __ATOMIC_ACQUIRE);
        if (live <= 0) continue;
        left++;
        fprintf(stderr, "leak: %lld %s object%s still alive, allocated at %s\n", (long long)live,
                all[i]->name ? all[i]->name : "ref", live == 1 ? "" : "s", all[i]->at);
    }
    if (left) fputs("  = help: objects that hold each other strongly are never freed; make the back-pointer weak or unowned"
              " (MOXY_LEAKS=0 turns this report off)\n", stderr);
#ifdef MXY_THREADS
    int64_t caught = __atomic_load_n(&mxy_caught, __ATOMIC_RELAXED);
    if (left && caught)
        fprintf(stderr, "  = note: %lld panic%s caught in actor messages, spawn blocks or parallel loops; what their unwound"
                        " frames held was never released and may be listed here\n",
                (long long)caught, caught == 1 ? " was" : "s were");
#endif
    free(all);
#else
    (void)drop_globals;
#ifdef MXY_CYCLES
    mxy_cyc_exit();
#endif
#endif
}
