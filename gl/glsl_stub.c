/*
 * Zaślepki kompilatora GLSL Mesy (docs/07-opengl.md): rdzeń budujemy bez slang, bo
 * Quake 3 i sterowniki klasy TNT2 nie używają GLSL. Kompilacja i łączenie shaderów
 * kończą się błędem z komunikatem w logu, reszta OpenGL działa normalnie.
 */
#include "main/glheader.h"
#include "main/mtypes.h"
#include "main/imports.h"
#include "shader/slang/slang_compile.h"
#include "shader/slang/slang_link.h"

GLboolean _slang_compile(GLcontext *ctx, struct gl_shader *shader)
{
    (void)ctx;
    shader->CompileStatus = GL_FALSE;
    if (!shader->InfoLog)
        shader->InfoLog = _mesa_strdup("GLSL nie jest obslugiwany przez ten sterownik");
    return GL_FALSE;
}

void _slang_link(GLcontext *ctx, GLhandleARB h, struct gl_shader_program *shProg)
{
    (void)ctx;
    (void)h;
    shProg->LinkStatus = GL_FALSE;
    if (!shProg->InfoLog)
        shProg->InfoLog = _mesa_strdup("GLSL nie jest obslugiwany przez ten sterownik");
}
