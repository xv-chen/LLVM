// =============================================================================
// KaleidoscopeOptimizer.h — LLVM Pass 优化器
// =============================================================================
//
// 基于 LLVM New Pass Manager，在 IR 生成后执行优化。
//
// 优化 Pass 流水线：
//
//   函数级 (FunctionPassManager):
//     - InstCombinePass      — 常量折叠与代数化简
//     - DCEPass              — 死代码消除
//     - GVNPass              — 全局值编号 (公共子表达式消除)
//     - ReassociatePass      — 表达式重关联
//     - SimplifyCFGPass      — 控制流图简化
//
//   模块级 (ModulePassManager):
//     - FunctionInliningPass — 函数内联 (小函数直接展开)
//     - GlobalDCEPass        — 删除未使用的全局变量和函数
//
// 用法:
//   Optimizer::optimizeFunction(func);   // 函数级优化
//   Optimizer::optimizeModule(module);   // 模块级优化
// =============================================================================

#ifndef KALEIDOSCOPE_OPTIMIZER_H
#define KALEIDOSCOPE_OPTIMIZER_H

namespace llvm {
  class Function;
  class Module;
}

/// Optimizer — 优化器命名空间
/// 封装 LLVM Pass 管道的创建和执行
namespace Optimizer {

  /// initFunctionPassManager — 初始化函数级 Pass 管理器
  /// @param func  需要优化的 LLVM Function
  void optimizeFunction(llvm::Function *func);

  /// optimizeModule — 执行模块级优化
  /// @param module  需要优化的 LLVM Module
  void optimizeModule(llvm::Module *module);

}  // namespace Optimizer

#endif // KALEIDOSCOPE_OPTIMIZER_H
