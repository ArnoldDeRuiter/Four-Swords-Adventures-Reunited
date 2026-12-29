#include "device-tv.h"
#include "../gcn-recomp/runtime/gx/gl.h"
#include "../gcn-recomp/runtime/platform.h"
#include <cstdio>
#include "gbas.h"

static const int WAITING = 3; // So many copies may be on their way out of the graphics chip's memory
static struct Copy {
    GLuint buffer;
    GLsync done;
    int grid;
} copies[WAITING];
static int next = 0;

static GLuint compile(GLenum kind, const char *text) {
    const GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &text, nullptr);
    glCompileShader(s);
    GLint good = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &good);
    if (!good) fprintf(stderr, "The shader for the devices' TV picture doesn't compile\n");
    return s;
}

static void handOver() { // Whatever arrived, without waiting for it
    for (int i = 0; i < WAITING; i++) {
        Copy &c = copies[(next + i) % WAITING];
        if (!c.done) continue;
        const GLenum state = glClientWaitSync(c.done, 0, 0);
        if (state != GL_ALREADY_SIGNALED && state != GL_CONDITION_SATISFIED) return;
        glDeleteSync(c.done);
        c.done = nullptr;
        const int size = TvForDevices::WIDTH * TvForDevices::HEIGHT * 4 * c.grid * c.grid;
        glBindBuffer(GL_PIXEL_PACK_BUFFER, c.buffer);
        if (const void *dots = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, size, GL_MAP_READ_BIT)) {
            devices.tv.picture((const uint8_t *)dots, c.grid);
            glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
        }
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    }
}

void showOnDevices(unsigned texture, const float rect[4]) {
    static GLuint program = 0, corners = 0, target = 0, small = 0;
    static GLint where = 0, step = 0;
    static uint32_t pictures = 0;
    const int grid = devices.tv.wanted();
    if (program) handOver();
    if (!grid || (pictures++ % 2 && !devices.tv.wantsAll()) || copies[next].done) return;
    const int width = TvForDevices::WIDTH * grid, height = TvForDevices::HEIGHT * grid;
    if (!program) {
        program = glCreateProgram();
        // The picture's top goes to the first line in memory
        glAttachShader(program, compile(GL_VERTEX_SHADER,
            "#version 330 core\nuniform vec4 part; out vec2 at;\n"
            "void main() { vec2 c = vec2(gl_VertexID & 1, gl_VertexID >> 1); at = mix(part.xy, part.zw, c); gl_Position = vec4(c * 2.0 - 1.0, 0.0, 1.0); }"));
        glAttachShader(program, compile(GL_FRAGMENT_SHADER,
            "#version 330 core\nuniform sampler2D picture; uniform vec2 off; in vec2 at; out vec4 color;\n"
            "void main() { color = (texture(picture, at + off) + texture(picture, at - off) + texture(picture, at + vec2(off.x, -off.y)) + texture(picture, at - vec2(off.x, -off.y))) * 0.25; }"));
        glLinkProgram(program);
        where = glGetUniformLocation(program, "part");
        step = glGetUniformLocation(program, "off");
        glGenVertexArrays(1, &corners);
        glGenTextures(1, &small);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, small);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, TvForDevices::WIDTH * 2, TvForDevices::HEIGHT * 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glGenFramebuffers(1, &target);
        glBindFramebuffer(GL_FRAMEBUFFER, target);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, small, 0);
        for (Copy &c : copies) {
            glGenBuffers(1, &c.buffer);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, c.buffer);
            glBufferData(GL_PIXEL_PACK_BUFFER, TvForDevices::WIDTH * TvForDevices::HEIGHT * 16, nullptr, GL_STREAM_READ);
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, width, height);
    glUseProgram(program);
    glBindVertexArray(corners);
    glActiveTexture(GL_TEXTURE0);
    glBindSampler(0, 0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glUniform4f(where, rect[0], 1 - rect[3], rect[2], 1 - rect[1]); // The rectangle counts from the top, and the texture from the bottom
    glUniform2f(step, (rect[2] - rect[0]) / width / 4, (rect[3] - rect[1]) / height / 4);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    Copy &c = copies[next];
    glBindBuffer(GL_PIXEL_PACK_BUFFER, c.buffer);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    c.done = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    c.grid = grid;
    glFlush();
    next = (next + 1) % WAITING;
}
