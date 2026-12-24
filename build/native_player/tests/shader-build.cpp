// shader-build.h with a made-up OpenGL driver, for test_shader_build.py:
//   shader-build LIBRARY CALLS [MISSING]
// It writes each program that reaches the driver to CALLS and lacks the
// function MISSING. A vertex shader with "refuse" does not link, and one with
// "slow" takes 20 ms.
#include "../shader-build.h"
#include <map>

namespace {
struct Program {
    std::vector<GLuint> shaders;
    std::map<GLuint, std::string> attributes;
    bool hint = false, linked = false;
    int asked = 0;
};
std::FILE *calls;
std::map<GLuint, std::string> shaders;
std::map<GLuint, Program> programs;
GLuint last = 0;

GLuint APIENTRY createShader(GLenum type) { shaders[++last] = type == GL_VERTEX_SHADER ? "V:" : "F:"; return last; }
void APIENTRY shaderSource(GLuint id, GLsizei count, const GLchar *const *texts, const GLint *lengths) {
    for (GLsizei i = 0; i < count; ++i) shaders.at(id).append(texts[i], lengths[i]);
}
void APIENTRY compileShader(GLuint id) { shaders.at(id) += ' '; }
void APIENTRY deleteShader(GLuint id) { shaders.erase(id); }
GLuint APIENTRY createProgram() { programs[++last]; return last; }
void APIENTRY attachShader(GLuint id, GLuint shader) { programs.at(id).shaders.push_back(shader); }
void APIENTRY bindAttribLocation(GLuint id, GLuint place, const GLchar *name) { programs.at(id).attributes[place] = name; }
void APIENTRY programParameteri(GLuint id, GLenum name, GLint value) {
    programs.at(id).hint = name == GL_PROGRAM_BINARY_RETRIEVABLE_HINT && value == GL_TRUE;
}
void APIENTRY linkProgram(GLuint id) {
    Program &program = programs.at(id);
    std::string line;
    for (GLuint shader : program.shaders) line += shaders.at(shader);
    if (line.find("slow") != std::string::npos) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    program.linked = line.find("refuse") == std::string::npos;
    for (const auto &[place, name] : program.attributes) line += std::to_string(place) + "=" + name + " ";
    std::fprintf(calls, "%s%s waiting=%zu\n", line.c_str(), program.hint ? "hint" : "no hint", programs.size());
}
void APIENTRY getProgramiv(GLuint id, GLenum what, GLint *value) {
    Program &program = programs.at(id);
    *value = what == GL_LINK_STATUS ? program.linked : ++program.asked > 2;
}
void APIENTRY deleteProgram(GLuint id) {
    if (programs.at(id).linked && programs.at(id).asked <= 2) std::fputs("deleted before it was done\n", calls);
    programs.erase(id);
}
const GLubyte *APIENTRY getString(GLenum what) {
    return reinterpret_cast<const GLubyte *>(what == GL_VENDOR ? "Vendor" : what == GL_RENDERER ? "Card" : what == GL_VERSION ? "4.5" : nullptr);
}
void APIENTRY finish() { std::fprintf(calls, "finish, %zu left\n", programs.size()); }
void APIENTRY maxThreads(GLuint count) { std::fprintf(calls, "threads %x\n", count); }
}  // namespace

int main(int count, char **args) {
    if (count < 3 || !(calls = std::fopen(args[2], "wb"))) return 9;
    std::setvbuf(calls, nullptr, _IONBF, 0);
    const std::map<std::string, void *> functions = {
#define HAS(name, function) {name, reinterpret_cast<void *>(function)}
        HAS("glCreateShader", createShader), HAS("glShaderSource", shaderSource), HAS("glCompileShader", compileShader),
        HAS("glDeleteShader", deleteShader), HAS("glCreateProgram", createProgram), HAS("glAttachShader", attachShader),
        HAS("glBindAttribLocation", bindAttribLocation), HAS("glProgramParameteri", programParameteri),
        HAS("glLinkProgram", linkProgram), HAS("glGetProgramiv", getProgramiv), HAS("glDeleteProgram", deleteProgram),
        HAS("glGetString", getString), HAS("glFinish", finish), HAS("glMaxShaderCompilerThreadsARB", maxThreads),
#undef HAS
    };
    return shader_build::run(std::fopen(args[1], "rb"), [&](const char *name) -> void * {
        const auto function = functions.find(name);
        return function == functions.end() || (count > 3 && function->first == args[3]) ? nullptr : function->second;
    });
}
