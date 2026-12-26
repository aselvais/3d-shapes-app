// OpenGL 3.3 core declarations for every platform.
//   macOS   : the system framework exports everything.
//   Linux   : Mesa/GLVND export the prototypes.
//   Windows : opengl32.dll stops at GL 1.1, so the rest is loaded at runtime
//             by loadGL(), called once after the context is current.
// Only the entry points main.cpp uses are listed; add a line to GL_FUNCS if
// you need another one.
#pragma once

#if defined(__APPLE__)
  #define GL_SILENCE_DEPRECATION
  #include <OpenGL/gl3.h>
  #define GLFW_INCLUDE_NONE
  #include <GLFW/glfw3.h>
  static bool loadGL(){ return true; }
#elif !defined(_WIN32)
  #define GL_GLEXT_PROTOTYPES
  #include <GL/gl.h>
  #include <GL/glext.h>
  #include <GLFW/glfw3.h>
  static bool loadGL(){ return true; }
#else
  #include <GLFW/glfw3.h> // pulls in the GL 1.1 <GL/gl.h>
  #include <cstddef>
  #include <cstdio>

  typedef char GLchar;
  typedef ptrdiff_t GLsizeiptr;

  #define GL_CLAMP_TO_EDGE        0x812F
  #define GL_TEXTURE0             0x84C0
  #define GL_ARRAY_BUFFER         0x8892
  #define GL_ELEMENT_ARRAY_BUFFER 0x8893
  #define GL_STATIC_DRAW          0x88E4
  #define GL_FRAGMENT_SHADER      0x8B30
  #define GL_VERTEX_SHADER        0x8B31
  #define GL_COMPILE_STATUS       0x8B81
  #define GL_LINK_STATUS          0x8B82
  #define GL_DEPTH_COMPONENT24    0x81A6
  #define GL_READ_FRAMEBUFFER     0x8CA8
  #define GL_DRAW_FRAMEBUFFER     0x8CA9
  #define GL_FRAMEBUFFER_COMPLETE 0x8CD5
  #define GL_COLOR_ATTACHMENT0    0x8CE0
  #define GL_DEPTH_ATTACHMENT     0x8D00
  #define GL_FRAMEBUFFER          0x8D40

  #define GL_FUNCS(X) \
    X(void,   glActiveTexture,           (GLenum)) \
    X(void,   glAttachShader,            (GLuint, GLuint)) \
    X(void,   glBindBuffer,              (GLenum, GLuint)) \
    X(void,   glBindFramebuffer,         (GLenum, GLuint)) \
    X(void,   glBindVertexArray,         (GLuint)) \
    X(void,   glBlitFramebuffer,         (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum)) \
    X(void,   glBufferData,              (GLenum, GLsizeiptr, const void*, GLenum)) \
    X(GLenum, glCheckFramebufferStatus,  (GLenum)) \
    X(void,   glCompileShader,           (GLuint)) \
    X(GLuint, glCreateProgram,           (void)) \
    X(GLuint, glCreateShader,            (GLenum)) \
    X(void,   glDeleteShader,            (GLuint)) \
    X(void,   glEnableVertexAttribArray, (GLuint)) \
    X(void,   glFramebufferTexture2D,    (GLenum, GLenum, GLenum, GLuint, GLint)) \
    X(void,   glGenBuffers,              (GLsizei, GLuint*)) \
    X(void,   glGenFramebuffers,         (GLsizei, GLuint*)) \
    X(void,   glGenVertexArrays,         (GLsizei, GLuint*)) \
    X(void,   glGenerateMipmap,          (GLenum)) \
    X(void,   glGetProgramInfoLog,       (GLuint, GLsizei, GLsizei*, GLchar*)) \
    X(void,   glGetProgramiv,            (GLuint, GLenum, GLint*)) \
    X(void,   glGetShaderInfoLog,        (GLuint, GLsizei, GLsizei*, GLchar*)) \
    X(void,   glGetShaderiv,             (GLuint, GLenum, GLint*)) \
    X(GLint,  glGetUniformLocation,      (GLuint, const GLchar*)) \
    X(void,   glLinkProgram,             (GLuint)) \
    X(void,   glShaderSource,            (GLuint, GLsizei, const GLchar* const*, const GLint*)) \
    X(void,   glUniform1f,               (GLint, GLfloat)) \
    X(void,   glUniform1i,               (GLint, GLint)) \
    X(void,   glUniform2f,               (GLint, GLfloat, GLfloat)) \
    X(void,   glUniform3f,               (GLint, GLfloat, GLfloat, GLfloat)) \
    X(void,   glUniformMatrix4fv,        (GLint, GLsizei, GLboolean, const GLfloat*)) \
    X(void,   glUseProgram,              (GLuint)) \
    X(void,   glVertexAttribPointer,     (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*))

  #define X(ret, name, args) static ret (__stdcall* name) args = nullptr;
  GL_FUNCS(X)
  #undef X

  static bool loadGL(){
      bool ok = true;
      #define X(ret, name, args) \
          name = reinterpret_cast<ret (__stdcall*) args>(glfwGetProcAddress(#name)); \
          if(!name){ std::fprintf(stderr, "Missing OpenGL function: %s\n", #name); ok = false; }
      GL_FUNCS(X)
      #undef X
      return ok;
  }
#endif
