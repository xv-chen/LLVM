// =============================================================================
// KaleidoscopeCodeGen.h — LLVM IR 代码生成器
// =============================================================================
//
// 职责：
// 1. 管理 LLVM 全局状态（Context, Module, IRBuilder）
// 2. 实现 AST 各节点的 codegen() 虚函数
// 3. 维护符号表（NamedValues）将 Kaleidoscope 变量映射到 LLVM AllocaInst
// 4. 维护运算符优先级表（BinOpPrecedence）
//
// IR 生成策略：
//   - 使用 LLVM IRBuilder 自动处理指令插入位置
//   - 变量使用 AllocaInst（栈上分配），通过 load/store 访问
//   - if-else 使用 BasicBlock 分支 + PHINode
//   - for 循环使用 PHINode + BasicBlock 循环结构
// =============================================================================

#ifndef KALEIDOSCOPE_CODEGEN_H
#define KALEIDOSCOPE_CODEGEN_H

#include <map>
#include <memory>
#include <set>
#include <string>

// LLVM 前向声明（IRBuilder 是模板类，需要完整头文件）
#include "llvm/IR/IRBuilder.h"

namespace llvm {
  class LLVMContext;
  class Module;
  class Value;
  class Function;
  class AllocaInst;
}

// ============================== 全局 LLVM 状态 ===============================

/// g_LLVMContext — LLVM 核心上下文（类型表、常量表等）
extern std::unique_ptr<llvm::LLVMContext> g_LLVMContext;

/// g_Module — LLVM 模块（包含所有函数和全局变量）
extern std::unique_ptr<llvm::Module> g_Module;

/// g_Builder — IR 构建器（自动追踪当前插入点）
extern std::unique_ptr<llvm::IRBuilder<>> g_Builder;

/// g_NamedValues — 符号表：变量名 → LLVM AllocaInst*
/// 用于在 IR 生成阶段查找变量的栈地址
extern std::map<std::string, llvm::AllocaInst *> g_NamedValues;

/// s_BinOpPrecedence — 用户自定义二元运算符的优先级表
/// 解析器和代码生成器共享
extern std::map<char, int> s_BinOpPrecedence;

/// g_KnownFunctions — 所有已定义的函数名集合
/// 跨模块追踪函数定义，供解析器和代码生成器使用
extern std::set<std::string> g_KnownFunctions;

// ============================== 初始化与工具函数 =============================

/// InitializeCodeGen — 初始化 LLVM 上下文、模块和 IRBuilder
void InitializeCodeGen();

/// InitializeModuleAndPassManager — 创建新模块和 Pass 管理器
void InitializeModuleAndPassManager();

/// CreateEntryBlockAlloca — 在函数入口块创建 Alloca 指令
/// 用于实现 SSA 友好的变量分配（避免 PHI 节点的复杂管理）
llvm::AllocaInst *CreateEntryBlockAlloca(llvm::Function *func,
                                         const std::string &varName);

/// GetFunction — 获取或声明函数
/// 优先在当前模块中查找；找不到则在当前模块中声明外部函数，
/// JIT 会在链接时解析到已提交模块中的实际定义。
/// @param name      函数名
/// @param numParams 参数个数（声明时需要）
llvm::Function *GetFunction(const std::string &name, size_t numParams);

/// FunctionExists — 检查函数是否已被定义（跨模块）
/// 用于解析器判断一元/二元运算符是否已注册
bool FunctionExists(const std::string &name);

#endif // KALEIDOSCOPE_CODEGEN_H
