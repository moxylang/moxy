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
