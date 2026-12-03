/* a C type with a function pointer field, for fieldcall.mxy */
typedef struct {
    int (*apply)(int);
    int base;
} ops;
