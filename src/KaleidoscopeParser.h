// =============================================================================
// KaleidoscopeParser.h — 递归下降语法分析器
// =============================================================================
//
// 语法产生式:
//
//   program        → { definition | external | expression ';' }
//   definition     → 'def' prototype function-body
//   external       → 'extern' prototype
//   prototype      → id '(' id* ')'
//                  → 'binary' OPERATOR PRECEDENCE? '(' id id ')'
//                  → 'unary'  OPERATOR '(' id ')'
//   function-body  → expression
//   expression     → primary (binop primary)*
//   primary        → unary-expr
//   unary-expr     → ('-' | unary-op)* primary
//   primary        → number
//                  → id '(' expr* ')'           // 函数调用
//                  → '(' expression ')'         // 括号
//                  → 'if' expr 'then' expr 'else' expr
//                  → 'for' id '=' expr ',' expr (',' expr)? 'in' expr
//
// 运算符优先级表:
//   '='   → 2 (最低)
//   '<'   → 10
//   '+'   → 20
//   '-'   → 20
//   '*'   → 40
//   '/'   → 40
//
// =============================================================================

#ifndef KALEIDOSCOPE_PARSER_H
#define KALEIDOSCOPE_PARSER_H

#include "KaleidoscopeAST.h"
#include <memory>

// ============================== 语法分析接口 =================================

/// ParseNumberExpr    — 解析数字字面量
std::unique_ptr<ExprAST> ParseNumberExpr();

/// ParseParenExpr     — 解析括号表达式 '(' expression ')'
std::unique_ptr<ExprAST> ParseParenExpr();

/// ParseIdentifierExpr — 解析标识符（变量引用或函数调用）
std::unique_ptr<ExprAST> ParseIdentifierExpr();

/// ParseUnaryExpr     — 解析一元运算符表达式（如 -x, !flag）
std::unique_ptr<ExprAST> ParseUnaryExpr();

/// ParsePrimary       — 解析基础表达式（分派到具体解析函数）
std::unique_ptr<ExprAST> ParsePrimary();

/// GetTokPrecedence   — 查询当前 token 的运算符优先级
int GetTokPrecedence();

/// ParseExpression    — 解析完整的表达式（含二元运算）
std::unique_ptr<ExprAST> ParseExpression();

/// ParseBinOpRHS      — 解析二元运算符右侧（优先级爬升算法核心）
std::unique_ptr<ExprAST> ParseBinOpRHS(int exprPrec,
                                       std::unique_ptr<ExprAST> lhs);

/// ParseIfExpr        — 解析 if-then-else 表达式
std::unique_ptr<ExprAST> ParseIfExpr();

/// ParseForExpr       — 解析 for 循环表达式
std::unique_ptr<ExprAST> ParseForExpr();

/// ParseVarExpr       — 解析变量声明表达式
std::unique_ptr<ExprAST> ParseVarExpr();

/// ParsePrototype     — 解析函数原型
std::unique_ptr<PrototypeAST> ParsePrototype();

/// ParseDefinition    — 解析函数定义 'def ...'
std::unique_ptr<FunctionAST> ParseDefinition();

/// ParseExtern        — 解析外部声明 'extern ...'
std::unique_ptr<PrototypeAST> ParseExtern();

/// ParseTopLevelExpr  — 解析顶层表达式（自动包装为命名函数）
/// @param anonName  匿名函数的名称（调用方应保证唯一性）
std::unique_ptr<FunctionAST> ParseTopLevelExpr(const std::string &anonName = "__anon_expr");

// ============================== REPL 高层驱动 ================================

/// HandleDefinition  — 处理函数定义
void HandleDefinition();

/// HandleExtern      — 处理外部声明
void HandleExtern();

/// HandleTopLevelExpression — 处理顶层表达式（JIT 执行）
/// @param anonName  匿名函数名称（调用方保证唯一性）
void HandleTopLevelExpression(const std::string &anonName = "__anon_expr");

#endif // KALEIDOSCOPE_PARSER_H
