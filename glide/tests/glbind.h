/* Tablica funkcji Glide z biblioteki wczytanej przez LoadLibrary (glapi.inc robi Makefile z glide2x.def). */
#ifndef GLBIND_H
#define GLBIND_H
#include <windows.h>
#include "../glide2.h"

typedef struct {
#define F(name, bytes) __typeof__(name) *name;
#include "glapi.inc"
#undef F
} glapi_t;
extern glapi_t gl;

typedef void le_module;
le_module *glbind_load(const char *path, int *missing, char *err, size_t errlen);
#endif
