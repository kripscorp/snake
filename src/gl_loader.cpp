#include "gl_loader.hpp"

#include <SDL.h>
#include <iostream>

bool GLFunctions::load() {
    auto load_fn = [](const char* name) -> void* {
        void* fn = SDL_GL_GetProcAddress(name);
        if (!fn) {
            std::cerr << "Failed to load GL function: " << name << "\n";
        }
        return fn;
    };

    GenBuffers = reinterpret_cast<PFNGLGENBUFFERSPROC>(load_fn("glGenBuffers"));
    BindBuffer = reinterpret_cast<PFNGLBINDBUFFERPROC>(load_fn("glBindBuffer"));
    BufferData = reinterpret_cast<PFNGLBUFFERDATAPROC>(load_fn("glBufferData"));
    GenVertexArrays = reinterpret_cast<PFNGLGENVERTEXARRAYSPROC>(load_fn("glGenVertexArrays"));
    BindVertexArray = reinterpret_cast<PFNGLBINDVERTEXARRAYPROC>(load_fn("glBindVertexArray"));
    EnableVertexAttribArray = reinterpret_cast<PFNGLENABLEVERTEXATTRIBARRAYPROC>(load_fn("glEnableVertexAttribArray"));
    VertexAttribPointer = reinterpret_cast<PFNGLVERTEXATTRIBPOINTERPROC>(load_fn("glVertexAttribPointer"));
    CreateShader = reinterpret_cast<PFNGLCREATESHADERPROC>(load_fn("glCreateShader"));
    ShaderSource = reinterpret_cast<PFNGLSHADERSOURCEPROC>(load_fn("glShaderSource"));
    CompileShader = reinterpret_cast<PFNGLCOMPILESHADERPROC>(load_fn("glCompileShader"));
    GetShaderiv = reinterpret_cast<PFNGLGETSHADERIVPROC>(load_fn("glGetShaderiv"));
    GetShaderInfoLog = reinterpret_cast<PFNGLGETSHADERINFOLOGPROC>(load_fn("glGetShaderInfoLog"));
    CreateProgram = reinterpret_cast<PFNGLCREATEPROGRAMPROC>(load_fn("glCreateProgram"));
    AttachShader = reinterpret_cast<PFNGLATTACHSHADERPROC>(load_fn("glAttachShader"));
    LinkProgram = reinterpret_cast<PFNGLLINKPROGRAMPROC>(load_fn("glLinkProgram"));
    GetProgramiv = reinterpret_cast<PFNGLGETPROGRAMIVPROC>(load_fn("glGetProgramiv"));
    GetProgramInfoLog = reinterpret_cast<PFNGLGETPROGRAMINFOLOGPROC>(load_fn("glGetProgramInfoLog"));
    UseProgram = reinterpret_cast<PFNGLUSEPROGRAMPROC>(load_fn("glUseProgram"));
    DeleteShader = reinterpret_cast<PFNGLDELETESHADERPROC>(load_fn("glDeleteShader"));
    DeleteProgram = reinterpret_cast<PFNGLDELETEPROGRAMPROC>(load_fn("glDeleteProgram"));
    DeleteBuffers = reinterpret_cast<PFNGLDELETEBUFFERSPROC>(load_fn("glDeleteBuffers"));
    DeleteVertexArrays = reinterpret_cast<PFNGLDELETEVERTEXARRAYSPROC>(load_fn("glDeleteVertexArrays"));
    GetUniformLocation = reinterpret_cast<PFNGLGETUNIFORMLOCATIONPROC>(load_fn("glGetUniformLocation"));
    UniformMatrix4fv = reinterpret_cast<PFNGLUNIFORMMATRIX4FVPROC>(load_fn("glUniformMatrix4fv"));

    return GenBuffers && BindBuffer && BufferData && GenVertexArrays &&
           BindVertexArray && EnableVertexAttribArray && VertexAttribPointer &&
           CreateShader && ShaderSource && CompileShader && GetShaderiv &&
           GetShaderInfoLog && CreateProgram && AttachShader && LinkProgram &&
           GetProgramiv && GetProgramInfoLog && UseProgram && DeleteShader &&
           DeleteProgram && DeleteBuffers && DeleteVertexArrays &&
           GetUniformLocation && UniformMatrix4fv;
}