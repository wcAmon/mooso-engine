// OpenGL ES 3.0 / WebGL 2 的子集。原生連到 libGLESv2，wasm 由 platform/web/mooso.js 提供同名函式。
// 只宣告引擎用到的；要加新的函式，這裡和 mooso.js 的 GL 表各加一行。
#pragma once
#include "../core/base.h"

#ifdef __wasm__
#define GLAPI extern "C" __attribute__((import_module("gl")))
#else
#define GLAPI extern "C"
#endif

typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef float GLfloat;
typedef unsigned char GLboolean;
typedef unsigned int GLbitfield;
typedef long GLsizeiptr;
typedef long GLintptr;

enum : GLenum {
    GL_FALSE = 0, GL_TRUE = 1, GL_NONE = 0, GL_ZERO = 0, GL_ONE = 1,
    GL_POINTS = 0, GL_LINES = 1, GL_TRIANGLES = 4, GL_TRIANGLE_STRIP = 5,
    GL_DEPTH_BUFFER_BIT = 0x100, GL_STENCIL_BUFFER_BIT = 0x400, GL_COLOR_BUFFER_BIT = 0x4000,
    GL_NEVER = 0x200, GL_LESS = 0x201, GL_EQUAL = 0x202, GL_LEQUAL = 0x203, GL_GREATER = 0x204, GL_GEQUAL = 0x206, GL_ALWAYS = 0x207,
    GL_SRC_COLOR = 0x300, GL_ONE_MINUS_SRC_COLOR = 0x301, GL_SRC_ALPHA = 0x302, GL_ONE_MINUS_SRC_ALPHA = 0x303, GL_DST_ALPHA = 0x304, GL_DST_COLOR = 0x306,
    GL_CONSTANT_ALPHA = 0x8003, GL_ONE_MINUS_CONSTANT_ALPHA = 0x8004,
    GL_FUNC_ADD = 0x8006, GL_MIN = 0x8007, GL_MAX = 0x8008,
    GL_FRONT = 0x404, GL_BACK = 0x405, GL_CW = 0x900, GL_CCW = 0x901,
    GL_CULL_FACE = 0xB44, GL_DEPTH_TEST = 0xB71, GL_BLEND = 0xBE2, GL_SCISSOR_TEST = 0xC11, GL_POLYGON_OFFSET_FILL = 0x8037,
    GL_SAMPLE_ALPHA_TO_COVERAGE = 0x809E, GL_RASTERIZER_DISCARD = 0x8C89,
    GL_NO_ERROR = 0, GL_VENDOR = 0x1F00, GL_RENDERER = 0x1F01, GL_VERSION = 0x1F02, GL_EXTENSIONS = 0x1F03,
    GL_MAX_TEXTURE_SIZE = 0xD33, GL_MAX_SAMPLES = 0x8D57,
    GL_BYTE = 0x1400, GL_UNSIGNED_BYTE = 0x1401, GL_SHORT = 0x1402, GL_UNSIGNED_SHORT = 0x1403, GL_INT = 0x1404, GL_UNSIGNED_INT = 0x1405,
    GL_FLOAT = 0x1406, GL_HALF_FLOAT = 0x140B, GL_UNSIGNED_INT_24_8 = 0x84FA, GL_UNSIGNED_INT_2_10_10_10_REV = 0x8368,
    GL_DEPTH_COMPONENT = 0x1902, GL_RED = 0x1903, GL_RGB = 0x1907, GL_RGBA = 0x1908, GL_RG = 0x8227, GL_RED_INTEGER = 0x8D94, GL_RG_INTEGER = 0x8228, GL_RGBA_INTEGER = 0x8D99,
    GL_DEPTH_STENCIL = 0x84F9,
    GL_R8 = 0x8229, GL_RG8 = 0x822B, GL_RGB8 = 0x8051, GL_RGBA8 = 0x8058, GL_SRGB8_ALPHA8 = 0x8C43, GL_R16F = 0x822D, GL_RG16F = 0x822F, GL_RGBA16F = 0x881A,
    GL_R32F = 0x822E, GL_RG32F = 0x8230, GL_RGBA32F = 0x8814, GL_R11F_G11F_B10F = 0x8C3A, GL_RGB10_A2 = 0x8059,
    GL_R8UI = 0x8232, GL_R16UI = 0x8234, GL_RG16UI = 0x823A, GL_RGBA16UI = 0x8D76, GL_R32UI = 0x8236, GL_RGBA8UI = 0x8D7C,
    GL_DEPTH_COMPONENT16 = 0x81A5, GL_DEPTH_COMPONENT24 = 0x81A6, GL_DEPTH_COMPONENT32F = 0x8CAC, GL_DEPTH24_STENCIL8 = 0x88F0,
    GL_TEXTURE_2D = 0xDE1, GL_TEXTURE_3D = 0x806F, GL_TEXTURE_2D_ARRAY = 0x8C1A, GL_TEXTURE_CUBE_MAP = 0x8513, GL_TEXTURE_CUBE_MAP_POSITIVE_X = 0x8515,
    GL_TEXTURE_MAG_FILTER = 0x2800, GL_TEXTURE_MIN_FILTER = 0x2801, GL_TEXTURE_WRAP_S = 0x2802, GL_TEXTURE_WRAP_T = 0x2803, GL_TEXTURE_WRAP_R = 0x8072,
    GL_TEXTURE_COMPARE_MODE = 0x884C, GL_TEXTURE_COMPARE_FUNC = 0x884D, GL_COMPARE_REF_TO_TEXTURE = 0x884E, GL_TEXTURE_MAX_LEVEL = 0x813D, GL_TEXTURE_BASE_LEVEL = 0x813C,
    GL_NEAREST = 0x2600, GL_LINEAR = 0x2601, GL_NEAREST_MIPMAP_NEAREST = 0x2700, GL_LINEAR_MIPMAP_NEAREST = 0x2701, GL_LINEAR_MIPMAP_LINEAR = 0x2703,
    GL_REPEAT = 0x2901, GL_CLAMP_TO_EDGE = 0x812F, GL_MIRRORED_REPEAT = 0x8370,
    GL_TEXTURE0 = 0x84C0, GL_UNPACK_ALIGNMENT = 0xCF5, GL_PACK_ALIGNMENT = 0xD05,
    GL_ARRAY_BUFFER = 0x8892, GL_ELEMENT_ARRAY_BUFFER = 0x8893, GL_UNIFORM_BUFFER = 0x8A11, GL_STATIC_DRAW = 0x88E4, GL_DYNAMIC_DRAW = 0x88E8, GL_STREAM_DRAW = 0x88E0,
    GL_FRAGMENT_SHADER = 0x8B30, GL_VERTEX_SHADER = 0x8B31, GL_COMPILE_STATUS = 0x8B81, GL_LINK_STATUS = 0x8B82, GL_INFO_LOG_LENGTH = 0x8B84,
    GL_FRAMEBUFFER = 0x8D40, GL_READ_FRAMEBUFFER = 0x8CA8, GL_DRAW_FRAMEBUFFER = 0x8CA9, GL_RENDERBUFFER = 0x8D41,
    GL_COLOR_ATTACHMENT0 = 0x8CE0, GL_DEPTH_ATTACHMENT = 0x8D00, GL_DEPTH_STENCIL_ATTACHMENT = 0x821A, GL_FRAMEBUFFER_COMPLETE = 0x8CD5,
    GL_COLOR = 0x1800, GL_DEPTH = 0x1801, GL_INVALID_INDEX = 0xFFFFFFFFu,
};

GLAPI void glActiveTexture(GLenum);
GLAPI void glAttachShader(GLuint, GLuint);
GLAPI void glBindAttribLocation(GLuint, GLuint, const char*);
GLAPI void glBindBuffer(GLenum, GLuint);
GLAPI void glBindBufferBase(GLenum, GLuint, GLuint);
GLAPI void glBindFramebuffer(GLenum, GLuint);
GLAPI void glBindRenderbuffer(GLenum, GLuint);
GLAPI void glBindTexture(GLenum, GLuint);
GLAPI void glBindVertexArray(GLuint);
GLAPI void glBlendColor(GLfloat, GLfloat, GLfloat, GLfloat);
GLAPI void glBlendEquation(GLenum);
GLAPI void glBlendFunc(GLenum, GLenum);
GLAPI void glBlendFuncSeparate(GLenum, GLenum, GLenum, GLenum);
GLAPI void glBlitFramebuffer(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
GLAPI void glBufferData(GLenum, GLsizeiptr, const void*, GLenum);
GLAPI void glBufferSubData(GLenum, GLintptr, GLsizeiptr, const void*);
GLAPI GLenum glCheckFramebufferStatus(GLenum);
GLAPI void glClear(GLbitfield);
GLAPI void glClearBufferfv(GLenum, GLint, const GLfloat*);
GLAPI void glClearColor(GLfloat, GLfloat, GLfloat, GLfloat);
GLAPI void glClearDepthf(GLfloat);
GLAPI void glColorMask(GLboolean, GLboolean, GLboolean, GLboolean);
GLAPI void glCompileShader(GLuint);
GLAPI GLuint glCreateProgram(void);
GLAPI GLuint glCreateShader(GLenum);
GLAPI void glCullFace(GLenum);
GLAPI void glDeleteBuffers(GLsizei, const GLuint*);
GLAPI void glDeleteFramebuffers(GLsizei, const GLuint*);
GLAPI void glDeleteProgram(GLuint);
GLAPI void glDeleteRenderbuffers(GLsizei, const GLuint*);
GLAPI void glDeleteShader(GLuint);
GLAPI void glDeleteTextures(GLsizei, const GLuint*);
GLAPI void glDeleteVertexArrays(GLsizei, const GLuint*);
GLAPI void glDepthFunc(GLenum);
GLAPI void glDepthMask(GLboolean);
GLAPI void glDisable(GLenum);
GLAPI void glDrawArrays(GLenum, GLint, GLsizei);
GLAPI void glDrawArraysInstanced(GLenum, GLint, GLsizei, GLsizei);
GLAPI void glDrawBuffers(GLsizei, const GLenum*);
GLAPI void glDrawElements(GLenum, GLsizei, GLenum, const void*);
GLAPI void glDrawElementsInstanced(GLenum, GLsizei, GLenum, const void*, GLsizei);
GLAPI void glEnable(GLenum);
GLAPI void glEnableVertexAttribArray(GLuint);
GLAPI void glFinish(void);
GLAPI void glFlush(void);
GLAPI void glFramebufferRenderbuffer(GLenum, GLenum, GLenum, GLuint);
GLAPI void glFramebufferTexture2D(GLenum, GLenum, GLenum, GLuint, GLint);
GLAPI void glFramebufferTextureLayer(GLenum, GLenum, GLuint, GLint, GLint);
GLAPI void glFrontFace(GLenum);
GLAPI void glGenBuffers(GLsizei, GLuint*);
GLAPI void glGenFramebuffers(GLsizei, GLuint*);
GLAPI void glGenRenderbuffers(GLsizei, GLuint*);
GLAPI void glGenTextures(GLsizei, GLuint*);
GLAPI void glGenVertexArrays(GLsizei, GLuint*);
GLAPI void glGenerateMipmap(GLenum);
GLAPI GLenum glGetError(void);
GLAPI void glGetIntegerv(GLenum, GLint*);
GLAPI void glGetProgramInfoLog(GLuint, GLsizei, GLsizei*, char*);
GLAPI void glGetProgramiv(GLuint, GLenum, GLint*);
GLAPI void glGetShaderInfoLog(GLuint, GLsizei, GLsizei*, char*);
GLAPI void glGetShaderiv(GLuint, GLenum, GLint*);
GLAPI GLuint glGetUniformBlockIndex(GLuint, const char*);
GLAPI GLint glGetUniformLocation(GLuint, const char*);
GLAPI void glInvalidateFramebuffer(GLenum, GLsizei, const GLenum*);
GLAPI void glLinkProgram(GLuint);
GLAPI void glPixelStorei(GLenum, GLint);
GLAPI void glPolygonOffset(GLfloat, GLfloat);
GLAPI void glReadBuffer(GLenum);
GLAPI void glReadPixels(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*);
GLAPI void glRenderbufferStorage(GLenum, GLenum, GLsizei, GLsizei);
GLAPI void glRenderbufferStorageMultisample(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
GLAPI void glScissor(GLint, GLint, GLsizei, GLsizei);
GLAPI void glShaderSource(GLuint, GLsizei, const char* const*, const GLint*);
GLAPI void glTexImage2D(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
GLAPI void glTexImage3D(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
GLAPI void glTexParameterf(GLenum, GLenum, GLfloat);
GLAPI void glTexParameteri(GLenum, GLenum, GLint);
GLAPI void glTexStorage2D(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
GLAPI void glTexStorage3D(GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLsizei);
GLAPI void glTexSubImage2D(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*);
GLAPI void glTexSubImage3D(GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void*);
GLAPI void glUniform1f(GLint, GLfloat);
GLAPI void glUniform1i(GLint, GLint);
GLAPI void glUniform2f(GLint, GLfloat, GLfloat);
GLAPI void glUniform3f(GLint, GLfloat, GLfloat, GLfloat);
GLAPI void glUniform4f(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
GLAPI void glUniform1fv(GLint, GLsizei, const GLfloat*);
GLAPI void glUniform3fv(GLint, GLsizei, const GLfloat*);
GLAPI void glUniform4fv(GLint, GLsizei, const GLfloat*);
GLAPI void glUniformMatrix4fv(GLint, GLsizei, GLboolean, const GLfloat*);
GLAPI void glUniformBlockBinding(GLuint, GLuint, GLuint);
GLAPI void glUseProgram(GLuint);
GLAPI void glVertexAttribDivisor(GLuint, GLuint);
GLAPI void glVertexAttribIPointer(GLuint, GLint, GLenum, GLsizei, const void*);
GLAPI void glVertexAttribPointer(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);
GLAPI void glViewport(GLint, GLint, GLsizei, GLsizei);

namespace mo {
// 平台能力：原生查 GL_EXTENSIONS，網頁由 mooso.js 開啟擴充後回報
struct GlCaps {
    bool floatTargets = false;     // 可以畫進 RGBA16F
    bool floatLinear = false;      // 32 位元浮點貼圖可以線性過濾
    bool software = false;         // 軟體繪圖（SwiftShader、llvmpipe）
    int maxSamples = 4, maxTex = 4096;
    char renderer[128] = {0};
};
const GlCaps& glCaps();            // 第一次呼叫時查
}  // namespace mo
