// =============================================================================
// KaleidoscopeLexer.cpp — 词法分析器实现
// =============================================================================
//
// 实现细节：
// 1. getchar() / ungetc() 驱动的字符流
// 2. 跳过空白字符与注释 (# 到行尾)
// 3. 关键字识别：先读标识符再查表
// 4. 数字识别：支持 3.14 / .5 / 2. 等浮点数格式
// 5. 运算符识别：单字符运算符原样返回 ASCII
// =============================================================================

#include "KaleidoscopeLexer.h"
#include <cstdio>
#include <cctype>
#include <map>

// ============================== 全局变量定义 =================================

int           g_CurrentToken = 0;
std::string   g_IdentifierStr;
double        g_NumberVal    = 0.0;

// ============================== 关键字查找表 =================================

/// 将标识符名称映射到对应 Token 类型
static const std::map<std::string, Token> s_Keywords = {
  {"def",    TOK_DEF},
  {"extern", TOK_EXTERN},
  {"if",     TOK_IF},
  {"then",   TOK_THEN},
  {"else",   TOK_ELSE},
  {"for",    TOK_FOR},
  {"in",     TOK_IN},
  {"binary", TOK_BINARY},
  {"unary",  TOK_UNARY},
  {"var",    TOK_VAR},
};

// ============================== 词法分析主函数 ===============================

/// getNextToken — 词法分析核心
///
/// 词法规则（按优先级）：
///   1. 跳过空白和注释
///   2. 标识符/关键字：字母或下划线开头 → TOK_IDENTIFIER 或关键字
///   3. 数字：数字或小数点开头 → TOK_NUMBER (double)
///   4. 运算符/分隔符：单字符 → 直接返回该字符的 ASCII 值
///   5. EOF → 返回 TOK_EOF
///
int getNextToken() {
  // ---- 跳过空白字符（空格、制表符、换行符）----
  int ch = getchar();
  while (isspace(ch)) {
    ch = getchar();
  }

  // ---- 注释：从 '#' 到行尾 ----
  if (ch == '#') {
    while (ch != EOF && ch != '\n' && ch != '\r') {
      ch = getchar();
    }
    // 如果注释后还有内容，递归获取下一个 token
    if (ch != EOF) {
      return getNextToken();
    }
  }

  // ---- EOF ----
  if (ch == EOF) {
    return g_CurrentToken = TOK_EOF;
  }

  // ---- 标识符 或 关键字 ----
  // 规则：以字母或下划线开头，后接字母、数字或下划线
  if (isalpha(ch) || ch == '_') {
    g_IdentifierStr.clear();
    do {
      g_IdentifierStr += static_cast<char>(ch);
      ch = getchar();
    } while (isalnum(ch) || ch == '_');
    ungetc(ch, stdin);  // 多读的字符退回

    // 查关键字表
    auto it = s_Keywords.find(g_IdentifierStr);
    if (it != s_Keywords.end()) {
      return g_CurrentToken = it->second;
    }
    return g_CurrentToken = TOK_IDENTIFIER;
  }

  // ---- 数字字面量 ----
  // 规则：以数字或小数点开头 → 读完整的浮点数
  if (isdigit(ch) || ch == '.') {
    std::string numStr;
    do {
      numStr += static_cast<char>(ch);
      ch = getchar();
    } while (isdigit(ch) || ch == '.');

    ungetc(ch, stdin);
    g_NumberVal = std::stod(numStr);
    return g_CurrentToken = TOK_NUMBER;
  }

  // ---- 运算符与分隔符 ----
  // 单字符直接返回其 ASCII 码，由语法分析器处理
  return g_CurrentToken = ch;
}
