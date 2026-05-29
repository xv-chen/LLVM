// =============================================================================
// KaleidoscopeLexer.h — 词法分析器
// =============================================================================
//
// 功能：将源代码字符流转换为 Token 流。
// - 支持关键字: def, extern, if, then, else, for, in, binary, unary
// - 支持标识符与浮点数
// - 支持一元/二元运算符
// - 支持行注释 (# ...)
//
// 接口：外层通过 getNextToken() 驱动，当前 Token 存储在全局变量中：
//   g_CurrentToken   — 当前 token 种类
//   g_IdentifierStr  — 当 token 为 TOK_IDENTIFIER 时的名称
//   g_NumberVal      — 当 token 为 TOK_NUMBER 时的数值
// =============================================================================

#ifndef KALEIDOSCOPE_LEXER_H
#define KALEIDOSCOPE_LEXER_H

#include <string>

// ============================== Token 枚举 ===================================

enum Token : int {
  TOK_EOF         = -1,

  // 命令词 (command)
  TOK_DEF         = -2,   // def
  TOK_EXTERN      = -3,   // extern

  // 控制流 (control flow)
  TOK_IF          = -4,   // if
  TOK_THEN        = -5,   // then
  TOK_ELSE        = -6,   // else
  TOK_FOR         = -7,   // for
  TOK_IN          = -8,   // in

  // 运算符声明 (operator declaration)
  TOK_BINARY      = -9,   // binary
  TOK_UNARY       = -10,  // unary

  // 字面量与名称 (literals & names)
  TOK_IDENTIFIER  = -11,  // 标识符
  TOK_NUMBER      = -12,  // 浮点数

  // 变量声明
  TOK_VAR         = -13,  // var
};

// ============================== 全局状态 =====================================

// 当前解析的 Token，驱动语法分析器的主循环
extern int           g_CurrentToken;
// 当 g_CurrentToken == TOK_IDENTIFIER 时，存储标识符名称
extern std::string   g_IdentifierStr;
// 当 g_CurrentToken == TOK_NUMBER 时，存储数值
extern double        g_NumberVal;

// ============================== 接口函数 =====================================

/// getNextToken — 从标准输入读取下一个 token
/// 返回 token 类型，并更新 g_CurrentToken / g_IdentifierStr / g_NumberVal
int getNextToken();

#endif // KALEIDOSCOPE_LEXER_H
