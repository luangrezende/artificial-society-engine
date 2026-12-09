#include "gl3.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

namespace ase::viewer::gl {

#define ASE_GL_DEFINE(ret, name, ...) ret(ASE_GLAPI* name)(__VA_ARGS__) = nullptr;
ASE_GL_FUNCTIONS(ASE_GL_DEFINE)
#undef ASE_GL_DEFINE

bool load(const char** missing) {
#define ASE_GL_LOAD(ret, name, ...)                                                       \
    name = reinterpret_cast<ret(ASE_GLAPI*)(__VA_ARGS__)>(glfwGetProcAddress("gl" #name)); \
    if (!name) {                                                                          \
        if (missing) *missing = "gl" #name;                                               \
        return false;                                                                     \
    }
    ASE_GL_FUNCTIONS(ASE_GL_LOAD)
#undef ASE_GL_LOAD
    return true;
}

}  // namespace ase::viewer::gl
