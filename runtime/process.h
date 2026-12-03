/* moxy runtime: process arguments and assertion support */
#if (defined(_WIN32) || defined(__wasi__))
#define MXY_IN_LOCK()
#define MXY_IN_UNLOCK()
#define MXY_IN_GETC() fgetc(stdin)
#endif
#if !(defined(_WIN32) || defined(__wasi__))
#define MXY_IN_LOCK() flockfile(stdin)
#define MXY_IN_UNLOCK() funlockfile(stdin)
#define MXY_IN_GETC() getc_unlocked(stdin)
#endif
static int mxy_argc __attribute__((unused));
static char **mxy_argv __attribute__((unused));
MXY_FN mxy_list *mxy_args(void) {
    mxy_list *l = mxy_list_new((&mxy_vw_str), mxy_argc);
    for (int i = 0; i < mxy_argc; (i++)) {
        mxy_str s = mxy_str_from(mxy_argv[i]);
        mxy_list_push((&l), (&mxy_vw_str), (&s), 1);
    }
    return l;
}

MXY_FN MXY_NORETURN void mxy_assert_fail(const char *loc, const char *expr, mxy_buf *values, mxy_str msg) {
#ifdef MXY_THREADS
    if (mxy_catching) {
        char t[1024];
        snprintf(t, sizeof(t), "assertion failed: %s%s%.*s%s%s", expr, ((values && values->data) ? " " : ""), ((values && values->data) ? ((int)values->len) : 0), ((values && values->data) ? values->data : ""), (msg ? "\n  message: " : ""), (msg ? msg : ""));
        if (values) {
            free(values->data);
            (values->data = NULL);
        }
        mxy_catch_panic(loc, t);
    }
#endif
    fflush(stdout);
    fprintf(stderr, "assertion failed: %s", expr);
    if (values && values->data) fprintf(stderr, " %.*s", ((int)values->len), values->data);
    fputc('\n', stderr);
    if (msg) fprintf(stderr, "  message: %s\n", msg);
    fprintf(stderr, "  at %s\n", loc);
    if (values) free(values->data);
    exit(1);
}

MXY_FN mxy_str mxy_read_line(void) {
    mxy_buf b = {0};
    char run[256];
    int n = 0;
    int c;
    int any = 0;
    MXY_IN_LOCK();
    while ((c = MXY_IN_GETC()) != EOF) {
        (any = 1);
        if (c == '\n') break;
        (run[(n++)] = ((char)c));
        if (n == ((int)sizeof(run))) {
            mxy_buf_put((&b), run, n);
            (n = 0);
        }
    }
    MXY_IN_UNLOCK();
    if (n) mxy_buf_put((&b), run, n);
    if (!any) {
        free(b.data);
        return NULL;
    }
    if (b.len && (b.data[(b.len - 1)] == '\r')) (b.data[(--b.len)] = '\0');
    return mxy_str_from_buf((&b));
}

MXY_FN mxy_str mxy_read_file(mxy_str path, int *ok) {
    FILE *f = (path ? fopen(path, "rb") : NULL);
    if (!f) {
        ((*ok) = 0);
        return NULL;
    }
    mxy_buf b = {0};
    char chunk[8192];
    size_t n;
    while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0) {
        mxy_buf_put((&b), chunk, ((int64_t)n));
    }
    fclose(f);
    ((*ok) = 1);
    return mxy_str_from_buf((&b));
}

MXY_FN bool mxy_write_file(mxy_str path, mxy_str data, const char *mode) {
    FILE *f = (path ? fopen(path, mode) : NULL);
    if (!f) return false;
    size_t n = ((size_t)mxy_str_len(data));
    bool ok = (fwrite((data ? data : ""), 1, n, f) == n);
    return ((fclose(f) == 0) && ok);
}

MXY_FN int mxy_run_command(const char *cmd) {
#ifdef _WIN32
    const char *shell = getenv("COMSPEC");
    if ((!shell) || (!(*shell))) (shell = "cmd.exe");
    mxy_buf line = {0};
    mxy_buf_printf((&line), "\"%s\"", (cmd ? cmd : ""));
    fflush(stdout);
    fflush(stderr);
    intptr_t rc = _spawnl(0, shell, "cmd.exe", "/d", "/s", "/c", line.data, ((char *)NULL));
    free(line.data);
    return ((rc < 0) ? (-1) : ((int)rc));
#else
    int status = system(cmd);
    if (status == (-1)) return (-1);
    return ((status >> 8) & 255);
#endif
}

