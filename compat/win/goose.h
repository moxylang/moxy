/* goose (libs/goose) on Windows: the POSIX calls it makes, mapped onto the C
   runtime. `make windows` force-includes this into every goose source so the
   submodule builds unchanged. */
#include <direct.h>
#include <io.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 260
#endif

/* MinGW's mkdir takes no mode */
#define mkdir(path, mode) _mkdir(path)

/* no realpath; _fullpath resolves the same way minus symlinks */
#define realpath(path, out) _fullpath((out), (path), PATH_MAX)

/* goose's commands run through cmd.exe here, which has no /dev/null: send
   what they discard to NUL instead. <process.h> also declares system, so it
   comes first, before the names are taken over */
#include <process.h>
#include <stdio.h>
#include <string.h>

static inline const char *goose_win_command(const char *cmd, char *buf, size_t size) {
    const char *dev = "/dev/null";
    size_t n = 0;
    while (*cmd && n + 4 < size) {
        if (strncmp(cmd, dev, 9) == 0) {
            memcpy(buf + n, "NUL", 3);
            n += 3;
            cmd += 9;
        } else {
            buf[n++] = *cmd++;
        }
    }
    buf[n] = '\0';
    return *cmd ? NULL : buf;
}

static inline FILE *goose_win_popen(const char *cmd, const char *mode) {
    char buf[4096];
    const char *c = goose_win_command(cmd, buf, sizeof buf);
    return _popen(c ? c : cmd, mode);
}

static inline int goose_win_system(const char *cmd) {
    char buf[4096];
    const char *c = cmd ? goose_win_command(cmd, buf, sizeof buf) : NULL;
    return system(c ? c : cmd);
}

/* MinGW's <stdio.h> already maps them onto _popen and _pclose */
#undef popen
#undef pclose
#define popen goose_win_popen
#define pclose _pclose
#define system goose_win_system
