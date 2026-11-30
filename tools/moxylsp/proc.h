#ifndef PROC_H
#define PROC_H

/* run a shell command, return its combined output (caller frees); status gets the exit code */
char *proc_run(const char *cmd, int *status);
/* write content next to the document (so relative #include works), else in /tmp; caller frees the path */
char *proc_tmp(const char *uri, const char *content);
char *proc_read(const char *path);
/* single-quote a string for sh; caller frees */
char *proc_quote(const char *s);
const char *proc_base(const char *path);

#endif
