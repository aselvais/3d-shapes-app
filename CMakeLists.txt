cmake_minimum_required(VERSION 3.16)
project(shapes CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(OpenGL REQUIRED)
# Use an installed GLFW if there is one, otherwise fetch and build it.
find_package(glfw3 3.3 QUIET)
if(NOT glfw3_FOUND)
  include(FetchContent)
  set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(glfw)
endif()

add_executable(shapes main.cpp
  imgui/imgui.cpp imgui/imgui_draw.cpp imgui/imgui_tables.cpp imgui/imgui_widgets.cpp
  imgui/backends/imgui_impl_glfw.cpp imgui/backends/imgui_impl_opengl3.cpp)
target_include_directories(shapes PRIVATE imgui imgui/backends)
target_link_libraries(shapes PRIVATE glfw OpenGL::GL)
if(MSVC)
  target_compile_definitions(shapes PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  target_compile_options(shapes PRIVATE /utf-8)
endif()
if(UNIX AND NOT APPLE)
  target_link_libraries(shapes PRIVATE ${CMAKE_DL_LIBS})
endif()
