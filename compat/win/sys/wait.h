/* goose includes <sys/wait.h> to decode system()'s status. On Windows,
   system() returns the command's exit code itself. */
#ifndef MOXY_COMPAT_SYS_WAIT_H
#define MOXY_COMPAT_SYS_WAIT_H
#define WIFEXITED(status) 1
#define WEXITSTATUS(status) (status)
#define WIFSIGNALED(status) 0
#define WTERMSIG(status) 0
#endif
