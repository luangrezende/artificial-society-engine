#pragma once

// The OpenGL 3.3 entry points the 3D map uses, loaded through GLFW so no loader library is needed.

#include <cstddef>
#include <cstdint>

#ifdef _WIN32
#define ASE_GLAPI __stdcall
#else
#define ASE_GLAPI
#endif

namespace ase::viewer::gl {

using GLenum = unsigned int;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLboolean = unsigned char;
using GLbitfield = unsigned int;
using GLfloat = float;
using GLchar = char;
using GLsizeiptr = std::ptrdiff_t;
using GLintptr = std::ptrdiff_t;

inline constexpr GLenum TRIANGLES = 0x0004;
inline constexpr GLenum LINES = 0x0001;
inline constexpr GLenum DEPTH_TEST = 0x0B71;
inline constexpr GLenum CULL_FACE = 0x0B44;
inline constexpr GLenum BLEND = 0x0BE2;
inline constexpr GLenum SCISSOR_TEST = 0x0C11;
inline constexpr GLenum POLYGON_OFFSET_FILL = 0x8037;
inline constexpr GLenum LEQUAL = 0x0203;
inline constexpr GLenum LESS = 0x0201;
inline constexpr GLenum FLOAT = 0x1406;
inline constexpr GLenum UNSIGNED_BYTE = 0x1401;
inline constexpr GLenum RGBA = 0x1908;
inline constexpr GLenum RGBA8 = 0x8058;
inline constexpr GLenum DEPTH_COMPONENT = 0x1902;
inline constexpr GLenum DEPTH_COMPONENT24 = 0x81A6;
inline constexpr GLenum DEPTH24_STENCIL8 = 0x88F0;
inline constexpr GLenum TEXTURE_2D = 0x0DE1;
inline constexpr GLenum TEXTURE0 = 0x84C0;
inline constexpr GLenum TEXTURE_MIN_FILTER = 0x2801;
inline constexpr GLenum TEXTURE_MAG_FILTER = 0x2800;
inline constexpr GLenum TEXTURE_WRAP_S = 0x2802;
inline constexpr GLenum TEXTURE_WRAP_T = 0x2803;
inline constexpr GLenum TEXTURE_COMPARE_MODE = 0x884C;
inline constexpr GLenum TEXTURE_COMPARE_FUNC = 0x884D;
inline constexpr GLenum COMPARE_REF_TO_TEXTURE = 0x884E;
inline constexpr GLenum LINEAR = 0x2601;
inline constexpr GLenum NEAREST = 0x2600;
inline constexpr GLenum CLAMP_TO_EDGE = 0x812F;
inline constexpr GLenum CLAMP_TO_BORDER = 0x812D;
inline constexpr GLenum TEXTURE_BORDER_COLOR = 0x1004;
inline constexpr GLenum ARRAY_BUFFER = 0x8892;
inline constexpr GLenum STATIC_DRAW = 0x88E4;
inline constexpr GLenum DYNAMIC_DRAW = 0x88E8;
inline constexpr GLenum FRAMEBUFFER = 0x8D40;
inline constexpr GLenum READ_FRAMEBUFFER = 0x8CA8;
inline constexpr GLenum DRAW_FRAMEBUFFER = 0x8CA9;
inline constexpr GLenum RENDERBUFFER = 0x8D41;
inline constexpr GLenum COLOR_ATTACHMENT0 = 0x8CE0;
inline constexpr GLenum DEPTH_ATTACHMENT = 0x8D00;
inline constexpr GLenum DEPTH_STENCIL_ATTACHMENT = 0x821A;
inline constexpr GLenum FRAMEBUFFER_COMPLETE = 0x8CD5;
inline constexpr GLenum FRAMEBUFFER_BINDING = 0x8CA6;
inline constexpr GLenum VIEWPORT = 0x0BA2;
inline constexpr GLenum MAX_SAMPLES = 0x8D57;
inline constexpr GLenum NONE = 0;
inline constexpr GLenum VERTEX_SHADER = 0x8B31;
inline constexpr GLenum FRAGMENT_SHADER = 0x8B30;
inline constexpr GLenum COMPILE_STATUS = 0x8B81;
inline constexpr GLenum LINK_STATUS = 0x8B82;
inline constexpr GLenum MAJOR_VERSION = 0x821B;
inline constexpr GLenum MINOR_VERSION = 0x821C;
inline constexpr GLenum SRC_ALPHA = 0x0302;
inline constexpr GLenum ONE_MINUS_SRC_ALPHA = 0x0303;
inline constexpr GLbitfield COLOR_BUFFER_BIT = 0x4000;
inline constexpr GLbitfield DEPTH_BUFFER_BIT = 0x0100;
inline constexpr GLenum RGBA16F = 0x881A;
inline constexpr GLenum HALF_FLOAT = 0x140B;
inline constexpr GLenum R8 = 0x8229;
inline constexpr GLenum R32F = 0x822E;
inline constexpr GLenum RED = 0x1903;
inline constexpr GLenum DEPTH_STENCIL = 0x84F9;
inline constexpr GLenum UNSIGNED_INT_24_8 = 0x84FA;
inline constexpr GLenum REPEAT = 0x2901;
inline constexpr GLenum UNPACK_ALIGNMENT = 0x0CF5;

#define ASE_GL_FUNCTIONS(X)                                                                                         \
    X(void, Viewport, GLint, GLint, GLsizei, GLsizei)                                                              \
    X(void, Scissor, GLint, GLint, GLsizei, GLsizei)                                                               \
    X(void, ClearColor, GLfloat, GLfloat, GLfloat, GLfloat)                                                        \
    X(void, Clear, GLbitfield)                                                                                     \
    X(void, Enable, GLenum)                                                                                        \
    X(void, Disable, GLenum)                                                                                       \
    X(GLboolean, IsEnabled, GLenum)                                                                                \
    X(void, DepthFunc, GLenum)                                                                                     \
    X(void, DepthMask, GLboolean)                                                                                  \
    X(void, BlendFunc, GLenum, GLenum)                                                                             \
    X(void, PolygonOffset, GLfloat, GLfloat)                                                                       \
    X(void, GetIntegerv, GLenum, GLint*)                                                                           \
    X(void, DrawBuffer, GLenum)                                                                                    \
    X(void, ReadBuffer, GLenum)                                                                                    \
    X(void, GenTextures, GLsizei, GLuint*)                                                                         \
    X(void, DeleteTextures, GLsizei, const GLuint*)                                                                \
    X(void, BindTexture, GLenum, GLuint)                                                                           \
    X(void, TexImage2D, GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)                \
    X(void, TexParameteri, GLenum, GLenum, GLint)                                                                  \
    X(void, TexParameterfv, GLenum, GLenum, const GLfloat*)                                                        \
    X(void, ActiveTexture, GLenum)                                                                                 \
    X(void, DrawArrays, GLenum, GLint, GLsizei)                                                                    \
    X(void, DrawArraysInstanced, GLenum, GLint, GLsizei, GLsizei)                                                  \
    X(void, GenVertexArrays, GLsizei, GLuint*)                                                                     \
    X(void, DeleteVertexArrays, GLsizei, const GLuint*)                                                            \
    X(void, BindVertexArray, GLuint)                                                                               \
    X(void, GenBuffers, GLsizei, GLuint*)                                                                          \
    X(void, DeleteBuffers, GLsizei, const GLuint*)                                                                 \
    X(void, BindBuffer, GLenum, GLuint)                                                                            \
    X(void, BufferData, GLenum, GLsizeiptr, const void*, GLenum)                                                   \
    X(void, VertexAttribPointer, GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)                           \
    X(void, EnableVertexAttribArray, GLuint)                                                                       \
    X(void, VertexAttribDivisor, GLuint, GLuint)                                                                   \
    X(GLuint, CreateShader, GLenum)                                                                                \
    X(void, DeleteShader, GLuint)                                                                                  \
    X(void, ShaderSource, GLuint, GLsizei, const GLchar* const*, const GLint*)                                     \
    X(void, CompileShader, GLuint)                                                                                 \
    X(void, GetShaderiv, GLuint, GLenum, GLint*)                                                                   \
    X(void, GetShaderInfoLog, GLuint, GLsizei, GLsizei*, GLchar*)                                                  \
    X(GLuint, CreateProgram)                                                                                       \
    X(void, DeleteProgram, GLuint)                                                                                 \
    X(void, AttachShader, GLuint, GLuint)                                                                          \
    X(void, LinkProgram, GLuint)                                                                                   \
    X(void, GetProgramiv, GLuint, GLenum, GLint*)                                                                  \
    X(void, GetProgramInfoLog, GLuint, GLsizei, GLsizei*, GLchar*)                                                 \
    X(void, UseProgram, GLuint)                                                                                    \
    X(GLint, GetUniformLocation, GLuint, const GLchar*)                                                            \
    X(void, Uniform1i, GLint, GLint)                                                                               \
    X(void, Uniform1f, GLint, GLfloat)                                                                             \
    X(void, Uniform3fv, GLint, GLsizei, const GLfloat*)                                                            \
    X(void, Uniform2f, GLint, GLfloat, GLfloat)                                                                    \
    X(void, Uniform4fv, GLint, GLsizei, const GLfloat*)                                                            \
    X(void, PixelStorei, GLenum, GLint)                                                                            \
    X(void, UniformMatrix4fv, GLint, GLsizei, GLboolean, const GLfloat*)                                           \
    X(void, GenFramebuffers, GLsizei, GLuint*)                                                                     \
    X(void, DeleteFramebuffers, GLsizei, const GLuint*)                                                            \
    X(void, BindFramebuffer, GLenum, GLuint)                                                                       \
    X(void, FramebufferTexture2D, GLenum, GLenum, GLenum, GLuint, GLint)                                           \
    X(GLenum, CheckFramebufferStatus, GLenum)                                                                      \
    X(void, GenRenderbuffers, GLsizei, GLuint*)                                                                    \
    X(void, DeleteRenderbuffers, GLsizei, const GLuint*)                                                           \
    X(void, BindRenderbuffer, GLenum, GLuint)                                                                      \
    X(void, RenderbufferStorageMultisample, GLenum, GLsizei, GLenum, GLsizei, GLsizei)                             \
    X(void, FramebufferRenderbuffer, GLenum, GLenum, GLenum, GLuint)                                               \
    X(void, BlitFramebuffer, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum)

#define ASE_GL_DECLARE(ret, name, ...) extern ret(ASE_GLAPI* name)(__VA_ARGS__);
ASE_GL_FUNCTIONS(ASE_GL_DECLARE)
#undef ASE_GL_DECLARE

// Loads every entry point from the current context. Returns false and the first missing name otherwise.
bool load(const char** missing);

}  // namespace ase::viewer::gl
