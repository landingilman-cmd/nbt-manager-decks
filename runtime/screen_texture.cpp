#include "screen_texture.hpp"

#include <stdio.h>

namespace decks {
namespace {
const char* const vertex_source =
    "attribute vec4 a_quad;\n"
    "varying vec2 v_uv;\n"
    "void main(){ gl_Position=vec4(a_quad.xy,0.0,1.0); v_uv=a_quad.zw; }\n";
const char* const fragment_source =
    "precision mediump float;\n"
    "uniform sampler2D image; varying vec2 v_uv;\n"
    "void main(){ gl_FragColor = vec4(texture2D(image,v_uv).rgb, 1.0); }\n";

GLuint compile(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    if (!shader) return 0;
    glShaderSource(shader, 1, &source, 0);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char error[256] = {};
        glGetShaderInfoLog(shader, sizeof(error), 0, error);
        fprintf(stderr, "Display shader compilation failed: %s\n", error);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}
} // namespace

ScreenTexture::~ScreenTexture() {
    if (quad_) glDeleteBuffers(1, &quad_);
    if (texture_) glDeleteTextures(1, &texture_);
    if (program_) glDeleteProgram(program_);
}

bool ScreenTexture::init() {
    GLint max_size = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_size);
    if (max_size < Width) return false;
    GLuint vertex = compile(GL_VERTEX_SHADER, vertex_source);
    GLuint fragment = compile(GL_FRAGMENT_SHADER, fragment_source);
    if (!vertex || !fragment) {
        if (vertex) glDeleteShader(vertex);
        if (fragment) glDeleteShader(fragment);
        return false;
    }
    program_ = glCreateProgram();
    glAttachShader(program_, vertex);
    glAttachShader(program_, fragment);
    glBindAttribLocation(program_, 0, "a_quad");
    glLinkProgram(program_);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    GLint ok = GL_FALSE;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) return false;
    glUseProgram(program_);
    glUniform1i(glGetUniformLocation(program_, "image"), 0);
    // Screen coordinates start at bottom left, the ported artwork at top left.
    static const GLfloat vertices[] = {
        -1,-1, 0,1,   1,-1, 1,1,   -1,1, 0,0,   1,1, 1,0
    };
    glGenBuffers(1, &quad_);
    glBindBuffer(GL_ARRAY_BUFFER, quad_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glGenTextures(1, &texture_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, Width, Height, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    return texture_ && quad_ && glGetError() == GL_NO_ERROR;
}

void ScreenTexture::upload(const uint32_t* rgba) {
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, Width, Height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
}

void ScreenTexture::present(int window_width, int window_height) {
    if (window_width <= 0 || window_height <= 0) return;
    const int width = window_width * Height > window_height * Width
        ? window_height * Width / Height : window_width;
    const int height = window_width * Height > window_height * Width
        ? window_height : window_width * Height / Width;
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glViewport(0, 0, window_width, window_height);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport((window_width - width) / 2, (window_height - height) / 2, width, height);
    glUseProgram(program_);
    glBindBuffer(GL_ARRAY_BUFFER, quad_);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(GLfloat) * 4, 0);
    glEnableVertexAttribArray(0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
} // namespace decks
