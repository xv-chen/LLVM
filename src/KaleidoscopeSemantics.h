// =============================================================================
// KaleidoscopeSemantics.h — 语义分析器
// =============================================================================
//
// 功能：在 AST 生成后、LLVM IR 生成前执行语义检查。
//
// 核心组件：
//   1. SymbolTable — 支持嵌套作用域的符号表
//   2. SemanticAnalyzer — 执行语义检查的访问器
//
// 语义检查规则：
//   - 变量必须先声明再使用（通过语法分析保证）
//   - 函数返回值类型：整个表达式值作为返回值（Kaleidoscope 中一切皆表达式）
//   - 类型系统：统一为 double 类型
//   - 函数参数数量必须匹配
//   - 嵌套作用域管理（if/for 创建新作用域）
// =============================================================================

#ifndef KALEIDOSCOPE_SEMANTICS_H
#define KALEIDOSCOPE_SEMANTICS_H

#include <memory>
#include <string>
#include <vector>
#include <stack>
#include <set>
#include <functional>

// 前向声明 AST 节点
class ExprAST;
class NumberExprAST;
class VariableExprAST;
class BinaryExprAST;
class UnaryExprAST;
class CallExprAST;
class IfExprAST;
class ForExprAST;
class VarExprAST;
class PrototypeAST;
class FunctionAST;

// ============================== 符号表 =======================================

/// SymbolTable — 支持嵌套作用域的符号表
///
/// 作用域管理：
///   enterScope()  — 进入新作用域（例如 if 或 for 块）
///   exitScope()   — 退出当前作用域
///   declare()     — 在当前作用域声明新变量
///   lookup()      — 从内到外逐层查找变量
///
class SymbolTable {
  // 每一层作用域用一个 set<string> 存储变量名
  std::stack<std::set<std::string>> m_Scopes;

public:
  SymbolTable();

  /// enterScope — 进入新作用域（推入空作用域栈帧）
  void enterScope();

  /// exitScope — 退出当前作用域（弹出栈帧）
  void exitScope();

  /// declare — 在当前作用域声明变量
  /// @return false 表示变量在当前作用域已存在（重复声明）
  bool declare(const std::string &name);

  /// lookup — 从内向外查找变量
  /// @return true 表示变量在某层作用域中已声明
  bool lookup(const std::string &name) const;

  /// isDeclaredInCurrentScope — 仅在当前作用域查找（用于检测重复声明）
  bool isDeclaredInCurrentScope(const std::string &name) const;

  /// clear — 清空所有作用域
  void clear();
};

// ============================== 语义分析器 ===================================

/// SemanticAnalyzer — 执行 AST 的语义检查
///
/// 使用方法：
///   bool ok = SemanticAnalyzer::analyze(functionAST);
///
class SemanticAnalyzer {
  SymbolTable m_SymbolTable;
  bool        m_HasError;   // 是否发现语义错误
  std::string m_ErrorMsg;   // 错误描述

  // 构造函数私有，通过静态方法 create 创建
  SemanticAnalyzer() : m_HasError(false) {}

  // ---- AST 节点检查 ----
  bool visit(const NumberExprAST &node);
  bool visit(const VariableExprAST &node);
  bool visit(const BinaryExprAST &node);
  bool visit(const UnaryExprAST &node);
  bool visit(const CallExprAST &node);
  bool visit(const IfExprAST &node);
  bool visit(const ForExprAST &node);
  bool visit(const VarExprAST &node);
  bool visit(const PrototypeAST &node);
  bool visit(const FunctionAST &node);

  /// reportError — 记录语义错误
  void reportError(const std::string &msg);

  /// visitDispatch — 通过 dynamic_cast 将 ExprAST 分派到具体 visit 方法
  bool visitDispatch(const ExprAST &node);

public:
  /// analyze — 对 FunctionAST 执行语义检查
  /// @return true 检查通过，false 有语义错误
  static bool analyze(const FunctionAST &funcAST);
};

#endif // KALEIDOSCOPE_SEMANTICS_H
