// =============================================================================
// KaleidoscopeOptimizer.cpp — LLVM Pass 优化器实现
// =============================================================================
//
// 使用 LLVM New Pass Manager (NPM) 架构。
//
// LLVM 15+ 开始默认使用 New PM:
//   - PassBuilder 作为统一的 Pass 创建入口
//   - FunctionPassManager 管理函数级 Pass
//   - ModulePassManager 管理模块级 Pass
//
// 本优化器定义了三个级别的优化管道：
//   1. 基础函数优化 (InstCombine + DCE)
//   2. 激进函数优化 (GVN + Reassociate + SimplifyCFG)
//   3. 模块级优化 (Inlining + GlobalDCE)
// =============================================================================

#include "KaleidoscopeOptimizer.h"

#include "llvm/IR/Function.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/PassManager.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Transforms/InstCombine/InstCombine.h"
#include "llvm/Transforms/Scalar/DCE.h"
#include "llvm/Transforms/Scalar/GVN.h"
#include "llvm/Transforms/Scalar/Reassociate.h"
#include "llvm/Transforms/Scalar/SimplifyCFG.h"
#include "llvm/Transforms/IPO/Inliner.h"
#include "llvm/Transforms/IPO/GlobalDCE.h"
#include "llvm/Analysis/AliasAnalysis.h"

#include <cstdio>

namespace Optimizer {

// ============================== 函数级优化 ===================================

/// optimizeFunction — 对单个函数执行优化 Pass
///
/// Pass 管道（按执行顺序）：
///   1. ReassociatePass    — 表达式重关联 (a+(b+c) → (a+b)+c)
///   2. InstCombinePass    — 常量折叠与代数化简 (2+3 → 5, 0+x → x)
///   3. GVNPass            — 全局值编号，消除公共子表达式
///   4. SimplifyCFGPass    — 简化控制流图（去除非可达基本块等）
///   5. DCEPass            — 死代码消除（删除无用的指令）
///
void optimizeFunction(llvm::Function *func) {
  if (!func || func->isDeclaration()) return;

  // 创建函数级 Pass 管理器
  llvm::FunctionPassManager fpm;

  // ---- 添加 Pass ----

  // 1. Reassociate: 重关联表达式以暴露更多优化机会
  fpm.addPass(llvm::ReassociatePass());

  // 2. InstCombine: 常量折叠 + 代数化简
  //    - 编译期常量计算: 2+3*4 → 14
  //    - 代数恒等式: x+0 → x, x*1 → x, 0-x → -x
  //    - 强度削弱: x*2 → x+x, 除法转乘法等
  fpm.addPass(llvm::InstCombinePass());

  // 3. GVN: 全局值编号，消除冗余计算
  //    相同的表达式只需要计算一次，后续复用结果
  //    a = x + y; b = x + y; → a = x + y; b = a;
  fpm.addPass(llvm::GVNPass());

  // 4. SimplifyCFG: 简化控制流图
  //    - 合并基本块
  //    - 消除不可达代码
  //    - 简化条件分支
  //    对 if/for 生成的 IR 特别有用
  fpm.addPass(llvm::SimplifyCFGPass());

  // 5. DCE: 死代码消除
  //    删除计算结果从未被使用的指令
  //    必须放在最后，因为前面的 Pass 可能制造新的死代码
  fpm.addPass(llvm::DCEPass());

  // ---- 构建分析管理器 ----
  llvm::ModuleAnalysisManager mam;
  llvm::FunctionAnalysisManager fam;
  llvm::LoopAnalysisManager lam;
  llvm::CGSCCAnalysisManager cgam;

  // 通过 PassBuilder 连接各个分析管理器
  llvm::PassBuilder pb;

  pb.registerModuleAnalyses(mam);
  pb.registerFunctionAnalyses(fam);
  pb.registerLoopAnalyses(lam);
  pb.registerCGSCCAnalyses(cgam);
  pb.crossRegisterProxies(lam, fam, cgam, mam);

  // ---- 执行 Pass ----
  fam.clear();
  fpm.run(*func, fam);

  fprintf(stderr, "[Optimizer] Function '%s' optimized\n",
          func->getName().data());
}

// ============================== 模块级优化 ===================================

/// optimizeModule — 对模块执行全局优化
///
/// 模块级 Pass：
///   1. GlobalDCEPass  — 删除未使用的全局变量和函数
///
/// 注意: ModuleInlinerWrapperPass 在 LLVM 21 的 JIT 场景中可能导致段错误，
/// 因此不在模块级内联，只做全局死代码消除。
///
void optimizeModule(llvm::Module *module) {
  if (!module) return;

  // 创建模块级 Pass 管理器
  llvm::ModulePassManager mpm;

  // 全局死代码消除: 删除未被使用的函数和全局变量
  mpm.addPass(llvm::GlobalDCEPass());

  // ---- 构建分析管理器 ----
  llvm::ModuleAnalysisManager mam;
  llvm::FunctionAnalysisManager fam;
  llvm::LoopAnalysisManager lam;
  llvm::CGSCCAnalysisManager cgam;

  llvm::PassBuilder pb;
  pb.registerModuleAnalyses(mam);
  pb.registerFunctionAnalyses(fam);
  pb.registerLoopAnalyses(lam);
  pb.registerCGSCCAnalyses(cgam);
  pb.crossRegisterProxies(lam, fam, cgam, mam);

  // ---- 执行 Pass ----
  mpm.run(*module, mam);

  fprintf(stderr, "[Optimizer] Module-level optimization complete\n");
}

}  // namespace Optimizer
