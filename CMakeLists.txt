# =============================================================================
# Kaleidoscope 编译器 — CMake 构建配置
# 使用 LLVM 21 静态库，通过 ORCv2 JIT 实现即时编译
# =============================================================================
cmake_minimum_required(VERSION 3.20)
project(KaleidoscopeCompiler LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---- LLVM 配置 ----
# 设置 VSINSTALLDIR 环境变量（LLVM CMake 导出文件用此定位 DIA SDK）
set(ENV{VSINSTALLDIR} "C:/Program Files/Microsoft Visual Studio/2022/Community")
find_package(LLVM REQUIRED CONFIG)
include_directories(${LLVM_INCLUDE_DIRS})
add_definitions(${LLVM_DEFINITIONS})

message(STATUS "LLVM version: ${LLVM_PACKAGE_VERSION}")
message(STATUS "LLVM include: ${LLVM_INCLUDE_DIRS}")

# ---- 源文件收集 ----
file(GLOB_RECURSE SOURCES "src/*.cpp")

# ---- 可执行目标 ----
add_executable(Kaleidoscope ${SOURCES})

# ---- 链接 LLVM 组件 ----
# 核心 + ORC JIT + Native 后端 + IR + 分析与优化 Pass
llvm_map_components_to_libnames(llvm_libs
  core
  orcjit
  native
  nativecodegen
  support
  passes
  irreader
  analysis
  executionengine
  mcjit
  transformutils
  scalaropts
  instcombine
  ipo
  targetparser
  codegentypes
  bitwriter
  linker
)

target_link_libraries(Kaleidoscope ${llvm_libs})

# ---- 链接器选项 ----
# MinGW + MSVC 静态库兼容：允许重复符号定义，忽略 .drectve 警告
target_link_options(Kaleidoscope PRIVATE
  -Wl,--allow-multiple-definition
  -Wl,--warn-unresolved-symbols
)

# ---- 编译器选项 ----
if(MSVC)
  # MSVC: UTF-8 源码 + 警告级别 /W3
  target_compile_options(Kaleidoscope PRIVATE /utf-8 /W3)
else()
  # GCC/Clang: 标准警告选项
  target_compile_options(Kaleidoscope PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
