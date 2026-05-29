// =============================================================================
// main.cpp — Kaleidoscope 编译器入口与 REPL 环境
// =============================================================================
//
// 编译器的完整工作流程：
//
//   1. 初始化阶段
//      ├── InitializeNativeTarget()     — 注册本地 CPU 架构的后端（用于 JIT）
//      ├── InitializeNativeTargetAsmPrinter()
//      └── InitializeCodeGen()          — 创建 LLVM 上下文和 Module
//
//   2. REPL 主循环
//      ├── 打印提示符 "ready> "
//      ├── getNextToken()               — 读取第一个 token
//      ├── 根据 token 类型分派：
//      │   ├── TOK_DEF    → HandleDefinition()   — 函数定义
//      │   ├── TOK_EXTERN → HandleExtern()        — 外部声明
//      │   └── default    → HandleTopLevelExpression() — 顶层表达式
//      └── JIT 执行顶层表达式并打印结果
//
//   3. JIT 执行顶层表达式
//      ├── 将 Module 包装为 ThreadSafeModule
//      ├── LLJIT::addIRModule()          — 注册到 JIT
//      ├── LLJIT::lookup("__anon_expr")  — 查找编译后的函数指针
//      └── 调用函数指针获取执行结果
//
// =============================================================================

#include "KaleidoscopeLexer.h"
#include "KaleidoscopeParser.h"
#include "KaleidoscopeCodeGen.h"
#include "KaleidoscopeOptimizer.h"

#include "llvm/IR/Module.h"
#include "llvm/IR/Value.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/ExecutionEngine/Orc/LLJIT.h"
#include "llvm/ExecutionEngine/Orc/ThreadSafeModule.h"
#include "llvm/ExecutionEngine/Orc/ExecutionUtils.h"
#include "llvm/ExecutionEngine/JITEventListener.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/raw_ostream.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <memory>

// ============================== JIT 模块管理 ===================================

/// JIT 单例 — 整个 REPL 生命周期使用同一个 JIT 实例
static std::unique_ptr<llvm::orc::LLJIT> s_JIT;

/// 匿名表达式计数器 — 确保每个顶层表达式有唯一的函数名
static int s_AnonCounter = 0;

/// 生成唯一的顶层表达式名称
static std::string GetNextAnonName() {
  return "__anon_expr_" + std::to_string(s_AnonCounter++);
}

/// CreateNewModule — 创建新的 LLVM Module/Context/Builder
///
/// 每次将 Module 提交给 JIT 后，必须调用此函数重建编译环境。
///
static void CreateNewModule() {
  g_LLVMContext = std::make_unique<llvm::LLVMContext>();
  g_Module      = std::make_unique<llvm::Module>("Kaleidoscope JIT", *g_LLVMContext);
  g_Builder     = std::make_unique<llvm::IRBuilder<>>(*g_LLVMContext);
}

/// SubmitModuleToJIT — 将当前 g_Module 提交给 JIT 并重建编译环境
///
/// 每个函数定义/外部声明/顶层表达式应独占一个 Module。
/// 提交后 LLJIT 会跨模块自动链接符号，使后续模块可以调用前面定义的函数。
///
static void SubmitModuleToJIT() {
  if (!g_Module) return;
  auto tsm = llvm::orc::ThreadSafeModule(
      std::move(g_Module), std::move(g_LLVMContext));
  if (auto err = s_JIT->addIRModule(std::move(tsm))) {
    fprintf(stderr, "[JIT Error] Failed to add IR module: %s\n",
            llvm::toString(std::move(err)).c_str());
  }
  CreateNewModule();
}

/// InitializeJIT — 创建并初始化 LLJIT 实例
///
/// LLJIT 是 LLVM ORCv2 的推荐 JIT 类:
///   - 自动管理编译和链接
///   - 支持增量式添加模块
///   - 支持符号解析和重定位
///
static bool InitializeJIT() {
  auto jitResult = llvm::orc::LLJITBuilder().create();
  if (!jitResult) {
    fprintf(stderr, "[JIT Error] Failed to create LLJIT: %s\n",
            llvm::toString(jitResult.takeError()).c_str());
    return false;
  }
  s_JIT = std::move(*jitResult);

  // 注册当前进程的符号（使 extern 函数如 sin/cos 可被 JIT 解析）
  // Windows COFF 格式无符号前缀，因此使用 '\0'
  auto dlsg = llvm::orc::DynamicLibrarySearchGenerator::GetForCurrentProcess(
      '\0');
  if (dlsg) {
    s_JIT->getMainJITDylib().addGenerator(std::move(*dlsg));
    fprintf(stderr, "[JIT Info] Process symbols registered for JIT\n");
  }

  fprintf(stderr, "[JIT Info] LLJIT initialized successfully\n");
  return true;
}

/// ExecuteTopLevelExpression — JIT 编译并执行顶层表达式
///
/// 流程：
///   1. 将当前 Module 包装为 ThreadSafeModule（线程安全所有权转移）
///   2. 通过 LLJIT::addIRModule 注册到 JIT 引擎
///   3. 通过 LLJIT::lookup 查找 "__anon_expr" 函数符号
///   4. 将符号地址转为函数指针并调用
///   5. 创建新的 Module 准备下一轮编译
///
static void ExecuteTopLevelExpression(const std::string &anonName) {
  if (!g_Module) {
    fprintf(stderr, "[Error] No module to execute\n");
    return;
  }

  // 1. 提交 Module 给 JIT（g_Module 被消费，内部会重建新 Module）
  SubmitModuleToJIT();

  // 2. 在 JIT 中查找编译后的函数符号
  auto symResult = s_JIT->lookup(anonName);
  if (!symResult) {
    fprintf(stderr, "[JIT Error] Failed to lookup '%s': %s\n", anonName.c_str(),
            llvm::toString(symResult.takeError()).c_str());
    return;
  }

  // 3. 将符号地址转为函数指针并执行
  // 注意: LLVM 21 中 lookup() 直接返回 Expected<ExecutorAddr>
  auto fp = symResult->toPtr<double (*)()>();
  double result = fp();

  // 4. 打印结果
  fprintf(stderr, "[JIT Result] Evaluated to: %f\n", result);
}

// ============================== REPL 主循环 ==================================

/// PrintPrompt — 打印 REPL 提示符
static void PrintPrompt() {
  fprintf(stderr, "ready> ");
  fflush(stderr);
}

/// MainLoop — REPL 主循环
///
/// 每次迭代：
///   1. 调用 getNextToken() 读取第一个 token
///   2. 根据 token 类型分派处理
///   3. 循环直到遇到 TOK_EOF
///
static void MainLoop() {
  while (true) {
    PrintPrompt();

    switch (g_CurrentToken) {
      case TOK_EOF:
        // 用户输入结束
        fprintf(stderr, "\n[Info] Bye!\n");
        return;

      case ';':
        // 分号: 跳过，继续下一行
        getNextToken();
        break;

      case TOK_DEF:
        HandleDefinition();
        // 将函数定义提交给 JIT，使其对后续表达式可见
        SubmitModuleToJIT();
        getNextToken();
        break;

      case TOK_EXTERN:
        HandleExtern();
        // 将外部声明提交给 JIT，使符号对后续表达式可见
        SubmitModuleToJIT();
        getNextToken();
        break;

      default:
        // 顶层表达式: 解析 + JIT 执行
        // 使用唯一名称避免重复定义冲突
        {
          std::string anonName = GetNextAnonName();
          HandleTopLevelExpression(anonName);

          // 如果不是 EOF，JIT 执行
          if (g_CurrentToken != TOK_EOF) {
            ExecuteTopLevelExpression(anonName);
          }
        }
        getNextToken();
        break;
    }
  }
}

// ============================== 程序入口 ======================================

/// main — Kaleidoscope 编译器入口
///
/// 初始化顺序：
///   1. 注册本地目标平台（用于 JIT 生成机器码）
///   2. InitializeCodeGen() — 创建 LLVM 核心对象
///   3. InitializeJIT()     — 创建 ORC JIT 引擎
///   4. getNextToken()      — 预读第一个 token
///   5. MainLoop()          — 进入 REPL
///
int main() {
  fprintf(stderr, "=== Kaleidoscope Compiler with LLVM JIT ===\n");
  fprintf(stderr, "Type 'def foo(x, y) x + y;' to define a function.\n");
  fprintf(stderr, "Type 'extern sin(x);' to declare an external function.\n");
  fprintf(stderr, "Type any expression like '1 + 2;' to evaluate it.\n");
  fprintf(stderr, "Press Ctrl+D (EOF) to exit.\n\n");

  // 1. 初始化本地目标平台
  llvm::InitializeNativeTarget();
  llvm::InitializeNativeTargetAsmPrinter();
  llvm::InitializeNativeTargetAsmParser();

  fprintf(stderr, "[Init] Native target initialized\n");

  // 2. 初始化 LLVM CodeGen
  InitializeCodeGen();
  fprintf(stderr, "[Init] LLVM module and IR builder created\n");

  // 3. 初始化 JIT
  if (!InitializeJIT()) {
    fprintf(stderr, "[Fatal] JIT initialization failed. Exiting.\n");
    return 1;
  }

  // 4. 预读第一个 token
  getNextToken();

  // 5. 进入 REPL
  MainLoop();

  return 0;
}
