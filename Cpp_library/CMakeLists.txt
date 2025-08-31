# # Cpp_OpenGL_Assimp/Cpp_library/CMakeLists.txt
# add_library(cpp_core)
# 
# target_sources(cpp_core PRIVATE
#   src/assimp_obj_viewer.cpp
#   third_party/glad/src/glad.c
# )
# 
# target_include_directories(cpp_core
#   PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
#   PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/glad/include
#           ${CMAKE_CURRENT_SOURCE_DIR}/third_party/glm
#           ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb
# )
# 
# 
# # GLFW (submodule)
# # Optional: force backends if you don't have Wayland dev packages installed
# # set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
# # set(GLFW_BUILD_X11 ON CACHE BOOL "" FORCE)
# add_subdirectory(third_party/glfw)
# target_link_libraries(cpp_core PRIVATE glfw)
# 





cmake_minimum_required(VERSION 3.16)

project(assimp_obj_viewer
  LANGUAGES C CXX
  VERSION 1.0
)

# --- C++ setup --------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Enable extra warnings (optional)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wno-unknown-pragmas)
endif()

# --- Paths ------------------------------------------------------------------
set(SRC_DIR "${CMAKE_SOURCE_DIR}/src")
set(THIRD_PARTY "${CMAKE_SOURCE_DIR}/third_party")

# --- Assimp (use system) ----------------------------------------------------
# Ubuntu: sudo apt-get install libassimp-dev
find_package(assimp QUIET)
if (TARGET assimp::assimp)
  set(ASSIMP_TARGET assimp::assimp)
elseif (ASSIMP_LIBRARIES)
  set(ASSIMP_TARGET ${ASSIMP_LIBRARIES})
  include_directories(${ASSIMP_INCLUDE_DIRS})
else()
  message(FATAL_ERROR "Assimp not found. Install libassimp-dev or provide a CMake package.")
endif()

# --- OpenGL -----------------------------------------------------------------
# Ubuntu: sudo apt-get install libgl1-mesa-dev
find_package(OpenGL REQUIRED)

# --- GLFW: try system, else use bundled third_party/glfw --------------------
# Ubuntu: sudo apt-get install libglfw3-dev
find_package(glfw3 QUIET)
if (TARGET glfw)
  set(GLFW_TARGET glfw)
elseif (TARGET GLFW::GLFW)
  set(GLFW_TARGET GLFW::GLFW)
else()
  message(STATUS "glfw3 not found via find_package; using bundled third_party/glfw")
  # Tidy up GLFW build
  set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_DOCS     OFF CACHE BOOL "" FORCE)
  set(GLFW_INSTALL        OFF CACHE BOOL "" FORCE)
  add_subdirectory(${THIRD_PARTY}/glfw)
  # GLFW adds target 'glfw'
  set(GLFW_TARGET glfw)
endif()

# --- GLAD (from third_party) -----------------------------------------------
# We build a small static lib for glad
add_library(glad STATIC
  ${THIRD_PARTY}/glad/src/glad.c
)
target_include_directories(glad PUBLIC
  ${THIRD_PARTY}/glad/include
)
# On Linux, glad often needs libdl
if (UNIX AND NOT APPLE)
  target_link_libraries(glad PUBLIC dl)
endif()

# --- Header-only deps: GLM, STB --------------------------------------------
set(GLM_INCLUDE_DIR ${THIRD_PARTY}/glm)
set(STB_INCLUDE_DIR ${THIRD_PARTY}/stb)

# --- Executable -------------------------------------------------------------
add_executable(${PROJECT_NAME}
  ${SRC_DIR}/assimp_obj_viewer.cpp
)

# So GLFW doesn't try to include GL headers itself (we use GLAD)
target_compile_definitions(${PROJECT_NAME} PRIVATE GLFW_INCLUDE_NONE)

target_include_directories(${PROJECT_NAME} PRIVATE
  ${THIRD_PARTY}/glad/include
  ${GLM_INCLUDE_DIR}
  ${STB_INCLUDE_DIR}
)

target_link_libraries(${PROJECT_NAME} PRIVATE
  glad
  ${GLFW_TARGET}
  ${ASSIMP_TARGET}
  OpenGL::GL
)

# --- Nice-to-have: put the binary in a bin/ folder --------------------------
set_target_properties(${PROJECT_NAME} PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# --- Helpful status messages ------------------------------------------------
message(STATUS "Assimp target: ${ASSIMP_TARGET}")
message(STATUS "GLFW target:   ${GLFW_TARGET}")
message(STATUS "OpenGL:        OpenGL::GL")
message(STATUS "GLAD:          glad (from third_party)")
