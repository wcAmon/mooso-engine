// 由 tools/gen_gl_dyn.py 從 engine/gfx/gl.h 產生，不要手改。
// 每個 GL 函式是一個小跳板，第一次要畫圖時才從 libGLESv2 找到真正的位址。
#include <dlfcn.h>

#include <initializer_list>

#include "../../engine/gfx/gl.h"
#include "egl.h"

namespace {
void* g_lib = nullptr;
void (*p_glActiveTexture)(GLenum) = nullptr;
void (*p_glAttachShader)(GLuint, GLuint) = nullptr;
void (*p_glBindAttribLocation)(GLuint, GLuint, const char*) = nullptr;
void (*p_glBindBuffer)(GLenum, GLuint) = nullptr;
void (*p_glBindBufferBase)(GLenum, GLuint, GLuint) = nullptr;
void (*p_glBindFramebuffer)(GLenum, GLuint) = nullptr;
void (*p_glBindRenderbuffer)(GLenum, GLuint) = nullptr;
void (*p_glBindTexture)(GLenum, GLuint) = nullptr;
void (*p_glBindVertexArray)(GLuint) = nullptr;
void (*p_glBlendColor)(GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
void (*p_glBlendEquation)(GLenum) = nullptr;
void (*p_glBlendFunc)(GLenum, GLenum) = nullptr;
void (*p_glBlendFuncSeparate)(GLenum, GLenum, GLenum, GLenum) = nullptr;
void (*p_glBlitFramebuffer)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum) = nullptr;
void (*p_glBufferData)(GLenum, GLsizeiptr, const void*, GLenum) = nullptr;
void (*p_glBufferSubData)(GLenum, GLintptr, GLsizeiptr, const void*) = nullptr;
GLenum (*p_glCheckFramebufferStatus)(GLenum) = nullptr;
void (*p_glClear)(GLbitfield) = nullptr;
void (*p_glClearBufferfv)(GLenum, GLint, const GLfloat*) = nullptr;
void (*p_glClearColor)(GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
void (*p_glClearDepthf)(GLfloat) = nullptr;
void (*p_glColorMask)(GLboolean, GLboolean, GLboolean, GLboolean) = nullptr;
void (*p_glCompileShader)(GLuint) = nullptr;
GLuint (*p_glCreateProgram)(void) = nullptr;
GLuint (*p_glCreateShader)(GLenum) = nullptr;
void (*p_glCullFace)(GLenum) = nullptr;
void (*p_glDeleteBuffers)(GLsizei, const GLuint*) = nullptr;
void (*p_glDeleteFramebuffers)(GLsizei, const GLuint*) = nullptr;
void (*p_glDeleteProgram)(GLuint) = nullptr;
void (*p_glDeleteRenderbuffers)(GLsizei, const GLuint*) = nullptr;
void (*p_glDeleteShader)(GLuint) = nullptr;
void (*p_glDeleteTextures)(GLsizei, const GLuint*) = nullptr;
void (*p_glDeleteVertexArrays)(GLsizei, const GLuint*) = nullptr;
void (*p_glDepthFunc)(GLenum) = nullptr;
void (*p_glDepthMask)(GLboolean) = nullptr;
void (*p_glDisable)(GLenum) = nullptr;
void (*p_glDrawArrays)(GLenum, GLint, GLsizei) = nullptr;
void (*p_glDrawArraysInstanced)(GLenum, GLint, GLsizei, GLsizei) = nullptr;
void (*p_glDrawBuffers)(GLsizei, const GLenum*) = nullptr;
void (*p_glDrawElements)(GLenum, GLsizei, GLenum, const void*) = nullptr;
void (*p_glDrawElementsInstanced)(GLenum, GLsizei, GLenum, const void*, GLsizei) = nullptr;
void (*p_glEnable)(GLenum) = nullptr;
void (*p_glEnableVertexAttribArray)(GLuint) = nullptr;
void (*p_glFinish)(void) = nullptr;
void (*p_glFlush)(void) = nullptr;
void (*p_glFramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint) = nullptr;
void (*p_glFramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint) = nullptr;
void (*p_glFramebufferTextureLayer)(GLenum, GLenum, GLuint, GLint, GLint) = nullptr;
void (*p_glFrontFace)(GLenum) = nullptr;
void (*p_glGenBuffers)(GLsizei, GLuint*) = nullptr;
void (*p_glGenFramebuffers)(GLsizei, GLuint*) = nullptr;
void (*p_glGenRenderbuffers)(GLsizei, GLuint*) = nullptr;
void (*p_glGenTextures)(GLsizei, GLuint*) = nullptr;
void (*p_glGenVertexArrays)(GLsizei, GLuint*) = nullptr;
void (*p_glGenerateMipmap)(GLenum) = nullptr;
GLenum (*p_glGetError)(void) = nullptr;
void (*p_glGetIntegerv)(GLenum, GLint*) = nullptr;
void (*p_glGetProgramInfoLog)(GLuint, GLsizei, GLsizei*, char*) = nullptr;
void (*p_glGetProgramiv)(GLuint, GLenum, GLint*) = nullptr;
void (*p_glGetShaderInfoLog)(GLuint, GLsizei, GLsizei*, char*) = nullptr;
void (*p_glGetShaderiv)(GLuint, GLenum, GLint*) = nullptr;
GLuint (*p_glGetUniformBlockIndex)(GLuint, const char*) = nullptr;
GLint (*p_glGetUniformLocation)(GLuint, const char*) = nullptr;
void (*p_glInvalidateFramebuffer)(GLenum, GLsizei, const GLenum*) = nullptr;
void (*p_glLinkProgram)(GLuint) = nullptr;
void (*p_glPixelStorei)(GLenum, GLint) = nullptr;
void (*p_glPolygonOffset)(GLfloat, GLfloat) = nullptr;
void (*p_glReadBuffer)(GLenum) = nullptr;
void (*p_glReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*) = nullptr;
void (*p_glRenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei) = nullptr;
void (*p_glRenderbufferStorageMultisample)(GLenum, GLsizei, GLenum, GLsizei, GLsizei) = nullptr;
void (*p_glScissor)(GLint, GLint, GLsizei, GLsizei) = nullptr;
void (*p_glShaderSource)(GLuint, GLsizei, const char* const*, const GLint*) = nullptr;
void (*p_glTexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*) = nullptr;
void (*p_glTexImage3D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*) = nullptr;
void (*p_glTexParameterf)(GLenum, GLenum, GLfloat) = nullptr;
void (*p_glTexParameteri)(GLenum, GLenum, GLint) = nullptr;
void (*p_glTexStorage2D)(GLenum, GLsizei, GLenum, GLsizei, GLsizei) = nullptr;
void (*p_glTexStorage3D)(GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLsizei) = nullptr;
void (*p_glTexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*) = nullptr;
void (*p_glTexSubImage3D)(GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void*) = nullptr;
void (*p_glUniform1f)(GLint, GLfloat) = nullptr;
void (*p_glUniform1i)(GLint, GLint) = nullptr;
void (*p_glUniform2f)(GLint, GLfloat, GLfloat) = nullptr;
void (*p_glUniform3f)(GLint, GLfloat, GLfloat, GLfloat) = nullptr;
void (*p_glUniform4f)(GLint, GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
void (*p_glUniform1fv)(GLint, GLsizei, const GLfloat*) = nullptr;
void (*p_glUniform3fv)(GLint, GLsizei, const GLfloat*) = nullptr;
void (*p_glUniform4fv)(GLint, GLsizei, const GLfloat*) = nullptr;
void (*p_glUniformMatrix4fv)(GLint, GLsizei, GLboolean, const GLfloat*) = nullptr;
void (*p_glUniformBlockBinding)(GLuint, GLuint, GLuint) = nullptr;
void (*p_glUseProgram)(GLuint) = nullptr;
void (*p_glVertexAttribDivisor)(GLuint, GLuint) = nullptr;
void (*p_glVertexAttribIPointer)(GLuint, GLint, GLenum, GLsizei, const void*) = nullptr;
void (*p_glVertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*) = nullptr;
void (*p_glViewport)(GLint, GLint, GLsizei, GLsizei) = nullptr;
}  // namespace

extern "C" {
void glActiveTexture(GLenum a0) { p_glActiveTexture(a0); }
void glAttachShader(GLuint a0, GLuint a1) { p_glAttachShader(a0, a1); }
void glBindAttribLocation(GLuint a0, GLuint a1, const char* a2) { p_glBindAttribLocation(a0, a1, a2); }
void glBindBuffer(GLenum a0, GLuint a1) { p_glBindBuffer(a0, a1); }
void glBindBufferBase(GLenum a0, GLuint a1, GLuint a2) { p_glBindBufferBase(a0, a1, a2); }
void glBindFramebuffer(GLenum a0, GLuint a1) { p_glBindFramebuffer(a0, a1); }
void glBindRenderbuffer(GLenum a0, GLuint a1) { p_glBindRenderbuffer(a0, a1); }
void glBindTexture(GLenum a0, GLuint a1) { p_glBindTexture(a0, a1); }
void glBindVertexArray(GLuint a0) { p_glBindVertexArray(a0); }
void glBlendColor(GLfloat a0, GLfloat a1, GLfloat a2, GLfloat a3) { p_glBlendColor(a0, a1, a2, a3); }
void glBlendEquation(GLenum a0) { p_glBlendEquation(a0); }
void glBlendFunc(GLenum a0, GLenum a1) { p_glBlendFunc(a0, a1); }
void glBlendFuncSeparate(GLenum a0, GLenum a1, GLenum a2, GLenum a3) { p_glBlendFuncSeparate(a0, a1, a2, a3); }
void glBlitFramebuffer(GLint a0, GLint a1, GLint a2, GLint a3, GLint a4, GLint a5, GLint a6, GLint a7, GLbitfield a8, GLenum a9) { p_glBlitFramebuffer(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9); }
void glBufferData(GLenum a0, GLsizeiptr a1, const void* a2, GLenum a3) { p_glBufferData(a0, a1, a2, a3); }
void glBufferSubData(GLenum a0, GLintptr a1, GLsizeiptr a2, const void* a3) { p_glBufferSubData(a0, a1, a2, a3); }
GLenum glCheckFramebufferStatus(GLenum a0) { return p_glCheckFramebufferStatus(a0); }
void glClear(GLbitfield a0) { p_glClear(a0); }
void glClearBufferfv(GLenum a0, GLint a1, const GLfloat* a2) { p_glClearBufferfv(a0, a1, a2); }
void glClearColor(GLfloat a0, GLfloat a1, GLfloat a2, GLfloat a3) { p_glClearColor(a0, a1, a2, a3); }
void glClearDepthf(GLfloat a0) { p_glClearDepthf(a0); }
void glColorMask(GLboolean a0, GLboolean a1, GLboolean a2, GLboolean a3) { p_glColorMask(a0, a1, a2, a3); }
void glCompileShader(GLuint a0) { p_glCompileShader(a0); }
GLuint glCreateProgram(void) { return p_glCreateProgram(); }
GLuint glCreateShader(GLenum a0) { return p_glCreateShader(a0); }
void glCullFace(GLenum a0) { p_glCullFace(a0); }
void glDeleteBuffers(GLsizei a0, const GLuint* a1) { p_glDeleteBuffers(a0, a1); }
void glDeleteFramebuffers(GLsizei a0, const GLuint* a1) { p_glDeleteFramebuffers(a0, a1); }
void glDeleteProgram(GLuint a0) { p_glDeleteProgram(a0); }
void glDeleteRenderbuffers(GLsizei a0, const GLuint* a1) { p_glDeleteRenderbuffers(a0, a1); }
void glDeleteShader(GLuint a0) { p_glDeleteShader(a0); }
void glDeleteTextures(GLsizei a0, const GLuint* a1) { p_glDeleteTextures(a0, a1); }
void glDeleteVertexArrays(GLsizei a0, const GLuint* a1) { p_glDeleteVertexArrays(a0, a1); }
void glDepthFunc(GLenum a0) { p_glDepthFunc(a0); }
void glDepthMask(GLboolean a0) { p_glDepthMask(a0); }
void glDisable(GLenum a0) { p_glDisable(a0); }
void glDrawArrays(GLenum a0, GLint a1, GLsizei a2) { p_glDrawArrays(a0, a1, a2); }
void glDrawArraysInstanced(GLenum a0, GLint a1, GLsizei a2, GLsizei a3) { p_glDrawArraysInstanced(a0, a1, a2, a3); }
void glDrawBuffers(GLsizei a0, const GLenum* a1) { p_glDrawBuffers(a0, a1); }
void glDrawElements(GLenum a0, GLsizei a1, GLenum a2, const void* a3) { p_glDrawElements(a0, a1, a2, a3); }
void glDrawElementsInstanced(GLenum a0, GLsizei a1, GLenum a2, const void* a3, GLsizei a4) { p_glDrawElementsInstanced(a0, a1, a2, a3, a4); }
void glEnable(GLenum a0) { p_glEnable(a0); }
void glEnableVertexAttribArray(GLuint a0) { p_glEnableVertexAttribArray(a0); }
void glFinish(void) { p_glFinish(); }
void glFlush(void) { p_glFlush(); }
void glFramebufferRenderbuffer(GLenum a0, GLenum a1, GLenum a2, GLuint a3) { p_glFramebufferRenderbuffer(a0, a1, a2, a3); }
void glFramebufferTexture2D(GLenum a0, GLenum a1, GLenum a2, GLuint a3, GLint a4) { p_glFramebufferTexture2D(a0, a1, a2, a3, a4); }
void glFramebufferTextureLayer(GLenum a0, GLenum a1, GLuint a2, GLint a3, GLint a4) { p_glFramebufferTextureLayer(a0, a1, a2, a3, a4); }
void glFrontFace(GLenum a0) { p_glFrontFace(a0); }
void glGenBuffers(GLsizei a0, GLuint* a1) { p_glGenBuffers(a0, a1); }
void glGenFramebuffers(GLsizei a0, GLuint* a1) { p_glGenFramebuffers(a0, a1); }
void glGenRenderbuffers(GLsizei a0, GLuint* a1) { p_glGenRenderbuffers(a0, a1); }
void glGenTextures(GLsizei a0, GLuint* a1) { p_glGenTextures(a0, a1); }
void glGenVertexArrays(GLsizei a0, GLuint* a1) { p_glGenVertexArrays(a0, a1); }
void glGenerateMipmap(GLenum a0) { p_glGenerateMipmap(a0); }
GLenum glGetError(void) { return p_glGetError(); }
void glGetIntegerv(GLenum a0, GLint* a1) { p_glGetIntegerv(a0, a1); }
void glGetProgramInfoLog(GLuint a0, GLsizei a1, GLsizei* a2, char* a3) { p_glGetProgramInfoLog(a0, a1, a2, a3); }
void glGetProgramiv(GLuint a0, GLenum a1, GLint* a2) { p_glGetProgramiv(a0, a1, a2); }
void glGetShaderInfoLog(GLuint a0, GLsizei a1, GLsizei* a2, char* a3) { p_glGetShaderInfoLog(a0, a1, a2, a3); }
void glGetShaderiv(GLuint a0, GLenum a1, GLint* a2) { p_glGetShaderiv(a0, a1, a2); }
GLuint glGetUniformBlockIndex(GLuint a0, const char* a1) { return p_glGetUniformBlockIndex(a0, a1); }
GLint glGetUniformLocation(GLuint a0, const char* a1) { return p_glGetUniformLocation(a0, a1); }
void glInvalidateFramebuffer(GLenum a0, GLsizei a1, const GLenum* a2) { p_glInvalidateFramebuffer(a0, a1, a2); }
void glLinkProgram(GLuint a0) { p_glLinkProgram(a0); }
void glPixelStorei(GLenum a0, GLint a1) { p_glPixelStorei(a0, a1); }
void glPolygonOffset(GLfloat a0, GLfloat a1) { p_glPolygonOffset(a0, a1); }
void glReadBuffer(GLenum a0) { p_glReadBuffer(a0); }
void glReadPixels(GLint a0, GLint a1, GLsizei a2, GLsizei a3, GLenum a4, GLenum a5, void* a6) { p_glReadPixels(a0, a1, a2, a3, a4, a5, a6); }
void glRenderbufferStorage(GLenum a0, GLenum a1, GLsizei a2, GLsizei a3) { p_glRenderbufferStorage(a0, a1, a2, a3); }
void glRenderbufferStorageMultisample(GLenum a0, GLsizei a1, GLenum a2, GLsizei a3, GLsizei a4) { p_glRenderbufferStorageMultisample(a0, a1, a2, a3, a4); }
void glScissor(GLint a0, GLint a1, GLsizei a2, GLsizei a3) { p_glScissor(a0, a1, a2, a3); }
void glShaderSource(GLuint a0, GLsizei a1, const char* const* a2, const GLint* a3) { p_glShaderSource(a0, a1, a2, a3); }
void glTexImage2D(GLenum a0, GLint a1, GLint a2, GLsizei a3, GLsizei a4, GLint a5, GLenum a6, GLenum a7, const void* a8) { p_glTexImage2D(a0, a1, a2, a3, a4, a5, a6, a7, a8); }
void glTexImage3D(GLenum a0, GLint a1, GLint a2, GLsizei a3, GLsizei a4, GLsizei a5, GLint a6, GLenum a7, GLenum a8, const void* a9) { p_glTexImage3D(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9); }
void glTexParameterf(GLenum a0, GLenum a1, GLfloat a2) { p_glTexParameterf(a0, a1, a2); }
void glTexParameteri(GLenum a0, GLenum a1, GLint a2) { p_glTexParameteri(a0, a1, a2); }
void glTexStorage2D(GLenum a0, GLsizei a1, GLenum a2, GLsizei a3, GLsizei a4) { p_glTexStorage2D(a0, a1, a2, a3, a4); }
void glTexStorage3D(GLenum a0, GLsizei a1, GLenum a2, GLsizei a3, GLsizei a4, GLsizei a5) { p_glTexStorage3D(a0, a1, a2, a3, a4, a5); }
void glTexSubImage2D(GLenum a0, GLint a1, GLint a2, GLint a3, GLsizei a4, GLsizei a5, GLenum a6, GLenum a7, const void* a8) { p_glTexSubImage2D(a0, a1, a2, a3, a4, a5, a6, a7, a8); }
void glTexSubImage3D(GLenum a0, GLint a1, GLint a2, GLint a3, GLint a4, GLsizei a5, GLsizei a6, GLsizei a7, GLenum a8, GLenum a9, const void* a10) { p_glTexSubImage3D(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10); }
void glUniform1f(GLint a0, GLfloat a1) { p_glUniform1f(a0, a1); }
void glUniform1i(GLint a0, GLint a1) { p_glUniform1i(a0, a1); }
void glUniform2f(GLint a0, GLfloat a1, GLfloat a2) { p_glUniform2f(a0, a1, a2); }
void glUniform3f(GLint a0, GLfloat a1, GLfloat a2, GLfloat a3) { p_glUniform3f(a0, a1, a2, a3); }
void glUniform4f(GLint a0, GLfloat a1, GLfloat a2, GLfloat a3, GLfloat a4) { p_glUniform4f(a0, a1, a2, a3, a4); }
void glUniform1fv(GLint a0, GLsizei a1, const GLfloat* a2) { p_glUniform1fv(a0, a1, a2); }
void glUniform3fv(GLint a0, GLsizei a1, const GLfloat* a2) { p_glUniform3fv(a0, a1, a2); }
void glUniform4fv(GLint a0, GLsizei a1, const GLfloat* a2) { p_glUniform4fv(a0, a1, a2); }
void glUniformMatrix4fv(GLint a0, GLsizei a1, GLboolean a2, const GLfloat* a3) { p_glUniformMatrix4fv(a0, a1, a2, a3); }
void glUniformBlockBinding(GLuint a0, GLuint a1, GLuint a2) { p_glUniformBlockBinding(a0, a1, a2); }
void glUseProgram(GLuint a0) { p_glUseProgram(a0); }
void glVertexAttribDivisor(GLuint a0, GLuint a1) { p_glVertexAttribDivisor(a0, a1); }
void glVertexAttribIPointer(GLuint a0, GLint a1, GLenum a2, GLsizei a3, const void* a4) { p_glVertexAttribIPointer(a0, a1, a2, a3, a4); }
void glVertexAttribPointer(GLuint a0, GLint a1, GLenum a2, GLboolean a3, GLsizei a4, const void* a5) { p_glVertexAttribPointer(a0, a1, a2, a3, a4, a5); }
void glViewport(GLint a0, GLint a1, GLsizei a2, GLsizei a3) { p_glViewport(a0, a1, a2, a3); }
}

namespace mo {
void* glDynSym(const char* name) { return g_lib ? dlsym(g_lib, name) : nullptr; }
bool glDynLoad(const char** missing) {
    if (g_lib) return true;
    for (const char* n : {"libGLESv2.so.2", "libGLESv2.so"}) { g_lib = dlopen(n, RTLD_NOW | RTLD_GLOBAL); if (g_lib) break; }
    if (!g_lib) { if (missing) *missing = "libGLESv2.so.2"; return false; }
    p_glActiveTexture = (void (*)(GLenum))dlsym(g_lib, "glActiveTexture"); if (!p_glActiveTexture) { if (missing) *missing = "glActiveTexture"; return false; }
    p_glAttachShader = (void (*)(GLuint, GLuint))dlsym(g_lib, "glAttachShader"); if (!p_glAttachShader) { if (missing) *missing = "glAttachShader"; return false; }
    p_glBindAttribLocation = (void (*)(GLuint, GLuint, const char*))dlsym(g_lib, "glBindAttribLocation"); if (!p_glBindAttribLocation) { if (missing) *missing = "glBindAttribLocation"; return false; }
    p_glBindBuffer = (void (*)(GLenum, GLuint))dlsym(g_lib, "glBindBuffer"); if (!p_glBindBuffer) { if (missing) *missing = "glBindBuffer"; return false; }
    p_glBindBufferBase = (void (*)(GLenum, GLuint, GLuint))dlsym(g_lib, "glBindBufferBase"); if (!p_glBindBufferBase) { if (missing) *missing = "glBindBufferBase"; return false; }
    p_glBindFramebuffer = (void (*)(GLenum, GLuint))dlsym(g_lib, "glBindFramebuffer"); if (!p_glBindFramebuffer) { if (missing) *missing = "glBindFramebuffer"; return false; }
    p_glBindRenderbuffer = (void (*)(GLenum, GLuint))dlsym(g_lib, "glBindRenderbuffer"); if (!p_glBindRenderbuffer) { if (missing) *missing = "glBindRenderbuffer"; return false; }
    p_glBindTexture = (void (*)(GLenum, GLuint))dlsym(g_lib, "glBindTexture"); if (!p_glBindTexture) { if (missing) *missing = "glBindTexture"; return false; }
    p_glBindVertexArray = (void (*)(GLuint))dlsym(g_lib, "glBindVertexArray"); if (!p_glBindVertexArray) { if (missing) *missing = "glBindVertexArray"; return false; }
    p_glBlendColor = (void (*)(GLfloat, GLfloat, GLfloat, GLfloat))dlsym(g_lib, "glBlendColor"); if (!p_glBlendColor) { if (missing) *missing = "glBlendColor"; return false; }
    p_glBlendEquation = (void (*)(GLenum))dlsym(g_lib, "glBlendEquation"); if (!p_glBlendEquation) { if (missing) *missing = "glBlendEquation"; return false; }
    p_glBlendFunc = (void (*)(GLenum, GLenum))dlsym(g_lib, "glBlendFunc"); if (!p_glBlendFunc) { if (missing) *missing = "glBlendFunc"; return false; }
    p_glBlendFuncSeparate = (void (*)(GLenum, GLenum, GLenum, GLenum))dlsym(g_lib, "glBlendFuncSeparate"); if (!p_glBlendFuncSeparate) { if (missing) *missing = "glBlendFuncSeparate"; return false; }
    p_glBlitFramebuffer = (void (*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))dlsym(g_lib, "glBlitFramebuffer"); if (!p_glBlitFramebuffer) { if (missing) *missing = "glBlitFramebuffer"; return false; }
    p_glBufferData = (void (*)(GLenum, GLsizeiptr, const void*, GLenum))dlsym(g_lib, "glBufferData"); if (!p_glBufferData) { if (missing) *missing = "glBufferData"; return false; }
    p_glBufferSubData = (void (*)(GLenum, GLintptr, GLsizeiptr, const void*))dlsym(g_lib, "glBufferSubData"); if (!p_glBufferSubData) { if (missing) *missing = "glBufferSubData"; return false; }
    p_glCheckFramebufferStatus = (GLenum (*)(GLenum))dlsym(g_lib, "glCheckFramebufferStatus"); if (!p_glCheckFramebufferStatus) { if (missing) *missing = "glCheckFramebufferStatus"; return false; }
    p_glClear = (void (*)(GLbitfield))dlsym(g_lib, "glClear"); if (!p_glClear) { if (missing) *missing = "glClear"; return false; }
    p_glClearBufferfv = (void (*)(GLenum, GLint, const GLfloat*))dlsym(g_lib, "glClearBufferfv"); if (!p_glClearBufferfv) { if (missing) *missing = "glClearBufferfv"; return false; }
    p_glClearColor = (void (*)(GLfloat, GLfloat, GLfloat, GLfloat))dlsym(g_lib, "glClearColor"); if (!p_glClearColor) { if (missing) *missing = "glClearColor"; return false; }
    p_glClearDepthf = (void (*)(GLfloat))dlsym(g_lib, "glClearDepthf"); if (!p_glClearDepthf) { if (missing) *missing = "glClearDepthf"; return false; }
    p_glColorMask = (void (*)(GLboolean, GLboolean, GLboolean, GLboolean))dlsym(g_lib, "glColorMask"); if (!p_glColorMask) { if (missing) *missing = "glColorMask"; return false; }
    p_glCompileShader = (void (*)(GLuint))dlsym(g_lib, "glCompileShader"); if (!p_glCompileShader) { if (missing) *missing = "glCompileShader"; return false; }
    p_glCreateProgram = (GLuint (*)(void))dlsym(g_lib, "glCreateProgram"); if (!p_glCreateProgram) { if (missing) *missing = "glCreateProgram"; return false; }
    p_glCreateShader = (GLuint (*)(GLenum))dlsym(g_lib, "glCreateShader"); if (!p_glCreateShader) { if (missing) *missing = "glCreateShader"; return false; }
    p_glCullFace = (void (*)(GLenum))dlsym(g_lib, "glCullFace"); if (!p_glCullFace) { if (missing) *missing = "glCullFace"; return false; }
    p_glDeleteBuffers = (void (*)(GLsizei, const GLuint*))dlsym(g_lib, "glDeleteBuffers"); if (!p_glDeleteBuffers) { if (missing) *missing = "glDeleteBuffers"; return false; }
    p_glDeleteFramebuffers = (void (*)(GLsizei, const GLuint*))dlsym(g_lib, "glDeleteFramebuffers"); if (!p_glDeleteFramebuffers) { if (missing) *missing = "glDeleteFramebuffers"; return false; }
    p_glDeleteProgram = (void (*)(GLuint))dlsym(g_lib, "glDeleteProgram"); if (!p_glDeleteProgram) { if (missing) *missing = "glDeleteProgram"; return false; }
    p_glDeleteRenderbuffers = (void (*)(GLsizei, const GLuint*))dlsym(g_lib, "glDeleteRenderbuffers"); if (!p_glDeleteRenderbuffers) { if (missing) *missing = "glDeleteRenderbuffers"; return false; }
    p_glDeleteShader = (void (*)(GLuint))dlsym(g_lib, "glDeleteShader"); if (!p_glDeleteShader) { if (missing) *missing = "glDeleteShader"; return false; }
    p_glDeleteTextures = (void (*)(GLsizei, const GLuint*))dlsym(g_lib, "glDeleteTextures"); if (!p_glDeleteTextures) { if (missing) *missing = "glDeleteTextures"; return false; }
    p_glDeleteVertexArrays = (void (*)(GLsizei, const GLuint*))dlsym(g_lib, "glDeleteVertexArrays"); if (!p_glDeleteVertexArrays) { if (missing) *missing = "glDeleteVertexArrays"; return false; }
    p_glDepthFunc = (void (*)(GLenum))dlsym(g_lib, "glDepthFunc"); if (!p_glDepthFunc) { if (missing) *missing = "glDepthFunc"; return false; }
    p_glDepthMask = (void (*)(GLboolean))dlsym(g_lib, "glDepthMask"); if (!p_glDepthMask) { if (missing) *missing = "glDepthMask"; return false; }
    p_glDisable = (void (*)(GLenum))dlsym(g_lib, "glDisable"); if (!p_glDisable) { if (missing) *missing = "glDisable"; return false; }
    p_glDrawArrays = (void (*)(GLenum, GLint, GLsizei))dlsym(g_lib, "glDrawArrays"); if (!p_glDrawArrays) { if (missing) *missing = "glDrawArrays"; return false; }
    p_glDrawArraysInstanced = (void (*)(GLenum, GLint, GLsizei, GLsizei))dlsym(g_lib, "glDrawArraysInstanced"); if (!p_glDrawArraysInstanced) { if (missing) *missing = "glDrawArraysInstanced"; return false; }
    p_glDrawBuffers = (void (*)(GLsizei, const GLenum*))dlsym(g_lib, "glDrawBuffers"); if (!p_glDrawBuffers) { if (missing) *missing = "glDrawBuffers"; return false; }
    p_glDrawElements = (void (*)(GLenum, GLsizei, GLenum, const void*))dlsym(g_lib, "glDrawElements"); if (!p_glDrawElements) { if (missing) *missing = "glDrawElements"; return false; }
    p_glDrawElementsInstanced = (void (*)(GLenum, GLsizei, GLenum, const void*, GLsizei))dlsym(g_lib, "glDrawElementsInstanced"); if (!p_glDrawElementsInstanced) { if (missing) *missing = "glDrawElementsInstanced"; return false; }
    p_glEnable = (void (*)(GLenum))dlsym(g_lib, "glEnable"); if (!p_glEnable) { if (missing) *missing = "glEnable"; return false; }
    p_glEnableVertexAttribArray = (void (*)(GLuint))dlsym(g_lib, "glEnableVertexAttribArray"); if (!p_glEnableVertexAttribArray) { if (missing) *missing = "glEnableVertexAttribArray"; return false; }
    p_glFinish = (void (*)(void))dlsym(g_lib, "glFinish"); if (!p_glFinish) { if (missing) *missing = "glFinish"; return false; }
    p_glFlush = (void (*)(void))dlsym(g_lib, "glFlush"); if (!p_glFlush) { if (missing) *missing = "glFlush"; return false; }
    p_glFramebufferRenderbuffer = (void (*)(GLenum, GLenum, GLenum, GLuint))dlsym(g_lib, "glFramebufferRenderbuffer"); if (!p_glFramebufferRenderbuffer) { if (missing) *missing = "glFramebufferRenderbuffer"; return false; }
    p_glFramebufferTexture2D = (void (*)(GLenum, GLenum, GLenum, GLuint, GLint))dlsym(g_lib, "glFramebufferTexture2D"); if (!p_glFramebufferTexture2D) { if (missing) *missing = "glFramebufferTexture2D"; return false; }
    p_glFramebufferTextureLayer = (void (*)(GLenum, GLenum, GLuint, GLint, GLint))dlsym(g_lib, "glFramebufferTextureLayer"); if (!p_glFramebufferTextureLayer) { if (missing) *missing = "glFramebufferTextureLayer"; return false; }
    p_glFrontFace = (void (*)(GLenum))dlsym(g_lib, "glFrontFace"); if (!p_glFrontFace) { if (missing) *missing = "glFrontFace"; return false; }
    p_glGenBuffers = (void (*)(GLsizei, GLuint*))dlsym(g_lib, "glGenBuffers"); if (!p_glGenBuffers) { if (missing) *missing = "glGenBuffers"; return false; }
    p_glGenFramebuffers = (void (*)(GLsizei, GLuint*))dlsym(g_lib, "glGenFramebuffers"); if (!p_glGenFramebuffers) { if (missing) *missing = "glGenFramebuffers"; return false; }
    p_glGenRenderbuffers = (void (*)(GLsizei, GLuint*))dlsym(g_lib, "glGenRenderbuffers"); if (!p_glGenRenderbuffers) { if (missing) *missing = "glGenRenderbuffers"; return false; }
    p_glGenTextures = (void (*)(GLsizei, GLuint*))dlsym(g_lib, "glGenTextures"); if (!p_glGenTextures) { if (missing) *missing = "glGenTextures"; return false; }
    p_glGenVertexArrays = (void (*)(GLsizei, GLuint*))dlsym(g_lib, "glGenVertexArrays"); if (!p_glGenVertexArrays) { if (missing) *missing = "glGenVertexArrays"; return false; }
    p_glGenerateMipmap = (void (*)(GLenum))dlsym(g_lib, "glGenerateMipmap"); if (!p_glGenerateMipmap) { if (missing) *missing = "glGenerateMipmap"; return false; }
    p_glGetError = (GLenum (*)(void))dlsym(g_lib, "glGetError"); if (!p_glGetError) { if (missing) *missing = "glGetError"; return false; }
    p_glGetIntegerv = (void (*)(GLenum, GLint*))dlsym(g_lib, "glGetIntegerv"); if (!p_glGetIntegerv) { if (missing) *missing = "glGetIntegerv"; return false; }
    p_glGetProgramInfoLog = (void (*)(GLuint, GLsizei, GLsizei*, char*))dlsym(g_lib, "glGetProgramInfoLog"); if (!p_glGetProgramInfoLog) { if (missing) *missing = "glGetProgramInfoLog"; return false; }
    p_glGetProgramiv = (void (*)(GLuint, GLenum, GLint*))dlsym(g_lib, "glGetProgramiv"); if (!p_glGetProgramiv) { if (missing) *missing = "glGetProgramiv"; return false; }
    p_glGetShaderInfoLog = (void (*)(GLuint, GLsizei, GLsizei*, char*))dlsym(g_lib, "glGetShaderInfoLog"); if (!p_glGetShaderInfoLog) { if (missing) *missing = "glGetShaderInfoLog"; return false; }
    p_glGetShaderiv = (void (*)(GLuint, GLenum, GLint*))dlsym(g_lib, "glGetShaderiv"); if (!p_glGetShaderiv) { if (missing) *missing = "glGetShaderiv"; return false; }
    p_glGetUniformBlockIndex = (GLuint (*)(GLuint, const char*))dlsym(g_lib, "glGetUniformBlockIndex"); if (!p_glGetUniformBlockIndex) { if (missing) *missing = "glGetUniformBlockIndex"; return false; }
    p_glGetUniformLocation = (GLint (*)(GLuint, const char*))dlsym(g_lib, "glGetUniformLocation"); if (!p_glGetUniformLocation) { if (missing) *missing = "glGetUniformLocation"; return false; }
    p_glInvalidateFramebuffer = (void (*)(GLenum, GLsizei, const GLenum*))dlsym(g_lib, "glInvalidateFramebuffer"); if (!p_glInvalidateFramebuffer) { if (missing) *missing = "glInvalidateFramebuffer"; return false; }
    p_glLinkProgram = (void (*)(GLuint))dlsym(g_lib, "glLinkProgram"); if (!p_glLinkProgram) { if (missing) *missing = "glLinkProgram"; return false; }
    p_glPixelStorei = (void (*)(GLenum, GLint))dlsym(g_lib, "glPixelStorei"); if (!p_glPixelStorei) { if (missing) *missing = "glPixelStorei"; return false; }
    p_glPolygonOffset = (void (*)(GLfloat, GLfloat))dlsym(g_lib, "glPolygonOffset"); if (!p_glPolygonOffset) { if (missing) *missing = "glPolygonOffset"; return false; }
    p_glReadBuffer = (void (*)(GLenum))dlsym(g_lib, "glReadBuffer"); if (!p_glReadBuffer) { if (missing) *missing = "glReadBuffer"; return false; }
    p_glReadPixels = (void (*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*))dlsym(g_lib, "glReadPixels"); if (!p_glReadPixels) { if (missing) *missing = "glReadPixels"; return false; }
    p_glRenderbufferStorage = (void (*)(GLenum, GLenum, GLsizei, GLsizei))dlsym(g_lib, "glRenderbufferStorage"); if (!p_glRenderbufferStorage) { if (missing) *missing = "glRenderbufferStorage"; return false; }
    p_glRenderbufferStorageMultisample = (void (*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei))dlsym(g_lib, "glRenderbufferStorageMultisample"); if (!p_glRenderbufferStorageMultisample) { if (missing) *missing = "glRenderbufferStorageMultisample"; return false; }
    p_glScissor = (void (*)(GLint, GLint, GLsizei, GLsizei))dlsym(g_lib, "glScissor"); if (!p_glScissor) { if (missing) *missing = "glScissor"; return false; }
    p_glShaderSource = (void (*)(GLuint, GLsizei, const char* const*, const GLint*))dlsym(g_lib, "glShaderSource"); if (!p_glShaderSource) { if (missing) *missing = "glShaderSource"; return false; }
    p_glTexImage2D = (void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*))dlsym(g_lib, "glTexImage2D"); if (!p_glTexImage2D) { if (missing) *missing = "glTexImage2D"; return false; }
    p_glTexImage3D = (void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*))dlsym(g_lib, "glTexImage3D"); if (!p_glTexImage3D) { if (missing) *missing = "glTexImage3D"; return false; }
    p_glTexParameterf = (void (*)(GLenum, GLenum, GLfloat))dlsym(g_lib, "glTexParameterf"); if (!p_glTexParameterf) { if (missing) *missing = "glTexParameterf"; return false; }
    p_glTexParameteri = (void (*)(GLenum, GLenum, GLint))dlsym(g_lib, "glTexParameteri"); if (!p_glTexParameteri) { if (missing) *missing = "glTexParameteri"; return false; }
    p_glTexStorage2D = (void (*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei))dlsym(g_lib, "glTexStorage2D"); if (!p_glTexStorage2D) { if (missing) *missing = "glTexStorage2D"; return false; }
    p_glTexStorage3D = (void (*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLsizei))dlsym(g_lib, "glTexStorage3D"); if (!p_glTexStorage3D) { if (missing) *missing = "glTexStorage3D"; return false; }
    p_glTexSubImage2D = (void (*)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*))dlsym(g_lib, "glTexSubImage2D"); if (!p_glTexSubImage2D) { if (missing) *missing = "glTexSubImage2D"; return false; }
    p_glTexSubImage3D = (void (*)(GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void*))dlsym(g_lib, "glTexSubImage3D"); if (!p_glTexSubImage3D) { if (missing) *missing = "glTexSubImage3D"; return false; }
    p_glUniform1f = (void (*)(GLint, GLfloat))dlsym(g_lib, "glUniform1f"); if (!p_glUniform1f) { if (missing) *missing = "glUniform1f"; return false; }
    p_glUniform1i = (void (*)(GLint, GLint))dlsym(g_lib, "glUniform1i"); if (!p_glUniform1i) { if (missing) *missing = "glUniform1i"; return false; }
    p_glUniform2f = (void (*)(GLint, GLfloat, GLfloat))dlsym(g_lib, "glUniform2f"); if (!p_glUniform2f) { if (missing) *missing = "glUniform2f"; return false; }
    p_glUniform3f = (void (*)(GLint, GLfloat, GLfloat, GLfloat))dlsym(g_lib, "glUniform3f"); if (!p_glUniform3f) { if (missing) *missing = "glUniform3f"; return false; }
    p_glUniform4f = (void (*)(GLint, GLfloat, GLfloat, GLfloat, GLfloat))dlsym(g_lib, "glUniform4f"); if (!p_glUniform4f) { if (missing) *missing = "glUniform4f"; return false; }
    p_glUniform1fv = (void (*)(GLint, GLsizei, const GLfloat*))dlsym(g_lib, "glUniform1fv"); if (!p_glUniform1fv) { if (missing) *missing = "glUniform1fv"; return false; }
    p_glUniform3fv = (void (*)(GLint, GLsizei, const GLfloat*))dlsym(g_lib, "glUniform3fv"); if (!p_glUniform3fv) { if (missing) *missing = "glUniform3fv"; return false; }
    p_glUniform4fv = (void (*)(GLint, GLsizei, const GLfloat*))dlsym(g_lib, "glUniform4fv"); if (!p_glUniform4fv) { if (missing) *missing = "glUniform4fv"; return false; }
    p_glUniformMatrix4fv = (void (*)(GLint, GLsizei, GLboolean, const GLfloat*))dlsym(g_lib, "glUniformMatrix4fv"); if (!p_glUniformMatrix4fv) { if (missing) *missing = "glUniformMatrix4fv"; return false; }
    p_glUniformBlockBinding = (void (*)(GLuint, GLuint, GLuint))dlsym(g_lib, "glUniformBlockBinding"); if (!p_glUniformBlockBinding) { if (missing) *missing = "glUniformBlockBinding"; return false; }
    p_glUseProgram = (void (*)(GLuint))dlsym(g_lib, "glUseProgram"); if (!p_glUseProgram) { if (missing) *missing = "glUseProgram"; return false; }
    p_glVertexAttribDivisor = (void (*)(GLuint, GLuint))dlsym(g_lib, "glVertexAttribDivisor"); if (!p_glVertexAttribDivisor) { if (missing) *missing = "glVertexAttribDivisor"; return false; }
    p_glVertexAttribIPointer = (void (*)(GLuint, GLint, GLenum, GLsizei, const void*))dlsym(g_lib, "glVertexAttribIPointer"); if (!p_glVertexAttribIPointer) { if (missing) *missing = "glVertexAttribIPointer"; return false; }
    p_glVertexAttribPointer = (void (*)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*))dlsym(g_lib, "glVertexAttribPointer"); if (!p_glVertexAttribPointer) { if (missing) *missing = "glVertexAttribPointer"; return false; }
    p_glViewport = (void (*)(GLint, GLint, GLsizei, GLsizei))dlsym(g_lib, "glViewport"); if (!p_glViewport) { if (missing) *missing = "glViewport"; return false; }
    return true;
}
}  // namespace mo
