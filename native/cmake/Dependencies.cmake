# Third-party libraries, downloaded with git at configure time and pinned to
# exact release tags so every build uses the same code.
#
# FetchContent builds each library as part of our own build, so there is
# nothing to install by hand, and the same steps work on Windows, macOS and Linux.

include(FetchContent)

# Show download progress: the first configure clones a few repositories.
set(FETCHCONTENT_QUIET OFF)

# ---------------------------------------------------------------- GLFW: window, context, input
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
# X11 works on every Linux desktop (Wayland desktops run X11 apps through XWayland).
# Native Wayland needs extra dev packages, so it is opt-in.
set(GLFW_BUILD_WAYLAND ${XE_GLFW_WAYLAND} CACHE BOOL "" FORCE)
FetchContent_Declare(glfw
  GIT_REPOSITORY https://github.com/glfw/glfw.git
  GIT_TAG        3.4
  GIT_SHALLOW    TRUE
)

# ---------------------------------------------------------------- GLM: math
set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glm
  GIT_REPOSITORY https://github.com/g-truc/glm.git
  GIT_TAG        1.0.1
  GIT_SHALLOW    TRUE
)

# ---------------------------------------------------------------- stb: image loading and writing
# Single-file, public-domain libraries. stb has no release tags, so we pin a
# commit. It also has no CMake file: we only download it and make our own
# INTERFACE target that adds the include folder. The implementation is
# compiled once, in render/StbImpl.cpp.
FetchContent_Declare(stb
  GIT_REPOSITORY https://github.com/nothings/stb.git
  GIT_TAG        db69a229ae5d89caff1d96b1af0c2a0fe0041c2b  # 2026-10-19: stb_image 2.30, stb_image_write 1.16
)

# ---------------------------------------------------------------- nlohmann/json: scene and .meta files
# Header-only. Chosen for readable code: j["position"] = {1, 2, 3} reads like
# the JSON it writes. (Slower than some parsers, which doesn't matter for
# files this size.)
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(nlohmann_json
  GIT_REPOSITORY https://github.com/nlohmann/json.git
  GIT_TAG        v3.11.3
  GIT_SHALLOW    TRUE
)

# ---------------------------------------------------------------- cgltf: glTF model files
# One header, like stb, with no CMake file; compiled once in assets/CgltfImpl.cpp.
FetchContent_Declare(cgltf
  GIT_REPOSITORY https://github.com/jkuhlmann/cgltf.git
  GIT_TAG        v1.14
  GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(glfw glm stb nlohmann_json cgltf)

add_library(stb INTERFACE)
# SYSTEM: warnings inside stb's headers are not ours to fix.
target_include_directories(stb SYSTEM INTERFACE ${stb_SOURCE_DIR})
add_library(cgltf INTERFACE)
target_include_directories(cgltf SYSTEM INTERFACE ${cgltf_SOURCE_DIR})

if(XE_BUILD_EDITOR)
# ---------------------------------------------------------------- Dear ImGui: the editor's UI
# The "docking" branch adds dockable, rearrangeable panels. ImGui has no CMake
# file, so we build the core files and the two backends we need (GLFW for
# input, OpenGL 3 for drawing) into our own static library.
FetchContent_Declare(imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG        v1.91.5-docking
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(imgui)
add_library(imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_demo.cpp     # ImGui::ShowDemoWindow, the best ImGui reference there is
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui PUBLIC glfw)
# The editor loads a nicer font than ImGui's built-in pixel font, from here.
set(XE_IMGUI_FONT_DIR ${imgui_SOURCE_DIR}/misc/fonts CACHE INTERNAL "")
endif()

# ---------------------------------------------------------------- Lua: the scripting language
# Lua's own repository has no CMake file, so FetchContent only downloads it
# and we compile the C sources into a library ourselves (everything except
# the stand-alone lua / luac programs and the test harness).
FetchContent_Declare(lua
  GIT_REPOSITORY https://github.com/lua/lua.git
  GIT_TAG        v5.4.7
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(lua)
set(XE_LUA_SOURCES lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser
    lstate lstring ltable ltm lundump lvm lzio lauxlib lbaselib lcorolib ldblib liolib lmathlib
    loadlib loslib lstrlib ltablib lutf8lib linit)
list(TRANSFORM XE_LUA_SOURCES PREPEND ${lua_SOURCE_DIR}/)
list(TRANSFORM XE_LUA_SOURCES APPEND .c)
add_library(lua STATIC ${XE_LUA_SOURCES})
set_target_properties(lua PROPERTIES LINKER_LANGUAGE C)
target_include_directories(lua SYSTEM PUBLIC ${lua_SOURCE_DIR})
if(UNIX AND NOT APPLE)
  target_compile_definitions(lua PRIVATE LUA_USE_LINUX)   # POSIX features, dlopen for C modules
  target_link_libraries(lua PRIVATE ${CMAKE_DL_LIBS} m)
elseif(APPLE)
  target_compile_definitions(lua PRIVATE LUA_USE_MACOSX)
endif()

# ---------------------------------------------------------------- sol2: C++ <-> Lua bindings
# Header-only. Its CMake file is skipped (SOURCE_SUBDIR points at a folder
# without one): we only need the include folder, and its CMake would go
# looking for a Lua of its own.
FetchContent_Declare(sol2
  GIT_REPOSITORY https://github.com/ThePhD/sol2.git
  GIT_TAG        v3.5.0
  GIT_SHALLOW    TRUE
  SOURCE_SUBDIR  xe-no-cmake
)
FetchContent_MakeAvailable(sol2)
add_library(sol2 INTERFACE)
target_include_directories(sol2 SYSTEM INTERFACE ${sol2_SOURCE_DIR}/include)
target_link_libraries(sol2 INTERFACE lua)
# Every check on: a script passing the wrong type gets a Lua error with a
# message, never undefined behavior. Costs a little speed; worth it here.
target_compile_definitions(sol2 INTERFACE SOL_ALL_SAFETIES_ON=1)

# ---------------------------------------------------------------- doctest: unit tests
if(XE_BUILD_TESTS)
  set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
  FetchContent_Declare(doctest
    GIT_REPOSITORY https://github.com/doctest/doctest.git
    GIT_TAG        v2.4.11
    GIT_SHALLOW    TRUE
  )
  # doctest 2.4.11 says cmake_minimum_required(VERSION 3.0). CMake 4 removed
  # compatibility with anything older than 3.5 and stops with an error; this
  # variable (understood by CMake 3.27+, ignored by older ones) tells it to
  # treat that line as 3.5. Set only around doctest, then restored.
  set(XE_SAVED_POLICY_MINIMUM "${CMAKE_POLICY_VERSION_MINIMUM}")
  set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
  FetchContent_MakeAvailable(doctest)
  set(CMAKE_POLICY_VERSION_MINIMUM "${XE_SAVED_POLICY_MINIMUM}")
endif()
