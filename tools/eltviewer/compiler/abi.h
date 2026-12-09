#ifndef ELT_VIEWER_COMPILER_ABI_H
#define ELT_VIEWER_COMPILER_ABI_H

#include <stddef.h>
#include <stdint.h>

#define ELT_COMPILER_ABI 1

typedef uint64_t elt_compiler;

typedef struct {
        char *data;
        size_t length;
} elt_compiler_buffer;

enum elt_compiler_status { ELT_COMPILER_OK, ELT_COMPILER_ERROR, ELT_COMPILER_EMPTY };

enum elt_compiler_result { ELT_COMPILER_BUNDLE, ELT_COMPILER_DIAGNOSTIC };

#ifndef ELT_COMPILER_TYPES_ONLY
#ifdef __cplusplus
extern "C" {
#endif
    uint32_t elt_compiler_abi(void);
    // Absolute UTF-8 paths with byte lengths. Out buffers must be empty; free them in the library.
    int elt_compiler_create(char *, size_t, char *, size_t, elt_compiler *, elt_compiler_buffer *);
    int elt_compiler_watch(elt_compiler, elt_compiler_buffer *);
    int elt_compiler_rebuild(elt_compiler);
    int elt_compiler_take(elt_compiler, int *, elt_compiler_buffer *);
    void elt_compiler_destroy(elt_compiler);
    void elt_compiler_free(elt_compiler_buffer *);
#ifdef __cplusplus
}
#endif
#endif
#endif
