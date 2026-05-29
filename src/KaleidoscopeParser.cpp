// =============================================================================
// KaleidoscopeParser.cpp — 递归下降语法分析器实现
// =============================================================================
//
// 采用"优先级爬升法"(Pratt Parsing / Precedence Climbing)处理二元运算符：
//   1. 先解析基础表达式 (primary) 作为左操作数
//   2. 当后续 token 的优先级 ≥ 当前最小优先级时，
//      将运算符和右操作数并入表达式
//   3. 递归处理更高优先级的嵌套
//
// 错误恢复: 遇到语法错误时打印错误信息并返回 nullptr，
// 外层 REPL 驱动会跳过当前输入继续下一行。
// =============================================================================

#include "KaleidoscopeParser.h"
#include "KaleidoscopeLexer.h"
#include "KaleidoscopeCodeGen.h"
#include "KaleidoscopeSemantics.h"
#include "KaleidoscopeOptimizer.h"

#include <cstdio>
#include <cstdlib>

// ============================== 运算符优先级表 ===============================

/// 内建二元运算符及其优先级（数值越大优先级越高）
static int getBuiltInPrecedence(char op) {
  switch (op) {
    case '=': return 2;   // 赋值（最低）
    case '<': return 10;  // 比较
    case '+': return 20;
    case '-': return 20;
    case '*': return 40;
    case '/': return 40;
    default:  return -1;  // 未识别的运算符
  }
}

/// GetTokPrecedence — 查询当前 token 的运算符优先级
///
/// 1. 先查内建运算符优先级表
/// 2. 再查用户自定义二元运算符的优先级
/// 3. 非运算符返回 -1
///
int GetTokPrecedence() {
  int tok = g_CurrentToken;
  // 只有单字符 ASCII 运算符才可能有优先级
  if (tok < 128 && isprint(tok)) {
    int prec = getBuiltInPrecedence(static_cast<char>(tok));
    if (prec > 0) return prec;

    // 检查用户自定义二元运算符的优先级
    if (s_BinOpPrecedence.count(static_cast<char>(tok))) {
      return s_BinOpPrecedence[static_cast<char>(tok)];
    }
  }
  return -1;
}

// ============================== 错误报告 =====================================

/// LogError — 打印语法错误并返回 nullptr（ExprAST 版本）
std::unique_ptr<ExprAST> LogError(const char *msg) {
  fprintf(stderr, "[Syntax Error] %s\n", msg);
  return nullptr;
}

/// LogErrorProto — 打印语法错误并返回 nullptr（PrototypeAST 版本）
std::unique_ptr<PrototypeAST> LogErrorProto(const char *msg) {
  LogError(msg);
  return nullptr;
}

// ============================== 基础表达式解析 ===============================

/// ParseNumberExpr — 解析数字字面量
///
/// number-expr → TOK_NUMBER
///
std::unique_ptr<ExprAST> ParseNumberExpr() {
  // 断言: g_CurrentToken == TOK_NUMBER
  auto result = std::make_unique<NumberExprAST>(g_NumberVal);
  getNextToken();  // 消费数字，前进到下一个 token
  return result;
}

/// ParseParenExpr — 解析括号表达式
///
/// paren-expr → '(' expression ')'
///
std::unique_ptr<ExprAST> ParseParenExpr() {
  getNextToken();  // 消费 '('
  auto expr = ParseExpression();
  if (!expr) return nullptr;

  if (g_CurrentToken != ')') {
    return LogError("expected ')' at end of parenthesized expression");
  }
  getNextToken();  // 消费 ')'
  return expr;
}

/// ParseIdentifierExpr — 解析标识符
///
/// identifier-expr → TOK_IDENTIFIER
///                 → TOK_IDENTIFIER '(' expr* ')'   （函数调用）
///
/// 解析分为两步：
///   1. 读标识符名
///   2. 如果下一个 token 是 '('，则作为函数调用解析；
///      否则作为变量引用
///
std::unique_ptr<ExprAST> ParseIdentifierExpr() {
  std::string name = g_IdentifierStr;
  getNextToken();  // 消费标识符

  // 简单变量引用: foo
  if (g_CurrentToken != '(') {
    return std::make_unique<VariableExprAST>(name);
  }

  // 函数调用: foo(arg1, arg2, ...)
  getNextToken();  // 消费 '('
  std::vector<std::unique_ptr<ExprAST>> args;
  while (g_CurrentToken != ')') {
    auto arg = ParseExpression();
    if (!arg) return nullptr;
    args.push_back(std::move(arg));
    if (g_CurrentToken == ',') {
      getNextToken();  // 消费 ','
    } else if (g_CurrentToken != ')') {
      return LogError("expected ')' or ',' in function call argument list");
    }
  }
  getNextToken();  // 消费 ')'

  return std::make_unique<CallExprAST>(name, std::move(args));
}

/// ParseIfExpr — 解析 if-then-else 表达式
///
/// if-expr → 'if' expression 'then' expression 'else' expression
///
std::unique_ptr<ExprAST> ParseIfExpr() {
  getNextToken();  // 消费 'if'

  // 解析条件表达式
  auto cond = ParseExpression();
  if (!cond) return nullptr;

  if (g_CurrentToken != TOK_THEN) {
    return LogError("expected 'then' after if condition");
  }
  getNextToken();  // 消费 'then'

  // 解析 then 分支
  auto thenExpr = ParseExpression();
  if (!thenExpr) return nullptr;

  if (g_CurrentToken != TOK_ELSE) {
    return LogError("expected 'else' after if-then expression");
  }
  getNextToken();  // 消费 'else'

  // 解析 else 分支
  auto elseExpr = ParseExpression();
  if (!elseExpr) return nullptr;

  return std::make_unique<IfExprAST>(std::move(cond),
                                     std::move(thenExpr),
                                     std::move(elseExpr));
}

/// ParseForExpr — 解析 for 循环表达式
///
/// for-expr → 'for' id '=' expr ',' expr (',' expr)? 'in' expression
///   for <循环变量> = <起始值>, <终止条件>, <步长> in <循环体>
///
std::unique_ptr<ExprAST> ParseForExpr() {
  getNextToken();  // 消费 'for'

  if (g_CurrentToken != TOK_IDENTIFIER) {
    return LogError("expected identifier after 'for'");
  }

  std::string varName = g_IdentifierStr;
  getNextToken();  // 消费循环变量名

  if (g_CurrentToken != '=') {
    return LogError("expected '=' after for loop variable");
  }
  getNextToken();  // 消费 '='

  // 起始值
  auto start = ParseExpression();
  if (!start) return nullptr;

  if (g_CurrentToken != ',') {
    return LogError("expected ',' after for loop start value");
  }
  getNextToken();  // 消费 ','

  // 终止条件
  auto end = ParseExpression();
  if (!end) return nullptr;

  // 步长（可选）
  std::unique_ptr<ExprAST> step;
  if (g_CurrentToken == ',') {
    getNextToken();  // 消费 ','
    step = ParseExpression();
    if (!step) return nullptr;
  }

  if (g_CurrentToken != TOK_IN) {
    return LogError("expected 'in' after for loop end condition");
  }
  getNextToken();  // 消费 'in'

  // 循环体
  auto body = ParseExpression();
  if (!body) return nullptr;

  return std::make_unique<ForExprAST>(varName,
                                      std::move(start),
                                      std::move(end),
                                      std::move(step),
                                      std::move(body));
}

/// ParseVarExpr — 解析变量声明表达式
///
/// var-expr → 'var' id ('=' expression)? 'in' expression
///
/// 语义: 在当前作用域声明变量，初始化为指定值（或 0.0），
/// 然后在 in 后的表达式中使用该变量。
///
std::unique_ptr<ExprAST> ParseVarExpr() {
  getNextToken();  // 消费 'var'

  if (g_CurrentToken != TOK_IDENTIFIER) {
    return LogError("expected identifier after 'var'");
  }

  std::string varName = g_IdentifierStr;
  getNextToken();  // 消费变量名

  // 可选的初始化表达式
  std::unique_ptr<ExprAST> init;
  if (g_CurrentToken == '=') {
    getNextToken();  // 消费 '='
    init = ParseExpression();
    if (!init) return nullptr;
  }

  // 需要 'in' 关键字连接作用域表达式
  if (g_CurrentToken != TOK_IN) {
    return LogError("expected 'in' after var declaration");
  }
  getNextToken();  // 消费 'in'

  // 解析后续表达式（变量在此作用域内有效）
  auto body = ParseExpression();
  if (!body) return nullptr;

  return std::make_unique<VarExprAST>(varName, std::move(init), std::move(body));
}

/// ParseUnaryExpr — 解析一元运算符表达式
///
/// unary-expr → ('-' | unary-op)* primary
///
/// Kaleidoscope 的一元运算符：
///   内建: '-' 表示取负
///   用户自定义: 通过 'def unary! (x) ...' 声明
///
/// 注意: 内建 '-' 既是二元运算符也是 unary 前缀运算符。
/// 当在 primary 位置遇到 '-' 时，做 unary 解析。
///
std::unique_ptr<ExprAST> ParseUnaryExpr() {
  // 检查当前 token 是否为一元运算符
  // 一元运算符包括: '-' (内建) 以及用户通过 def unary 声明的运算符
  bool isUnaryOp = false;
  char opChar = 0;

  if (g_CurrentToken == '-') {
    // 内建一元取负
    isUnaryOp = true;
    opChar = '-';
  } else if (g_CurrentToken > 127 || !isprint(g_CurrentToken)) {
    // 不是可打印字符，也不是一元运算符
    return ParsePrimary();
  } else if (s_BinOpPrecedence.count(static_cast<char>(g_CurrentToken))) {
    // 检查是否为已声明的自定义一元运算符
    // 由于一元和二元运算符共享字符，检查是否有 unary 函数
    char ch = static_cast<char>(g_CurrentToken);
    std::string funcName = "unary" + std::string(1, ch);
    if (FunctionExists(funcName)) {
      isUnaryOp = true;
      opChar = ch;
    }
  } else {
    // 对任何可打印字符，检查是否有 unary 函数定义
    // （一元运算符不需要同时注册为二元运算符）
    char ch = static_cast<char>(g_CurrentToken);
    std::string funcName = "unary" + std::string(1, ch);
    if (FunctionExists(funcName)) {
      isUnaryOp = true;
      opChar = ch;
    }
  }

  if (isUnaryOp) {
    getNextToken();  // 消费一元运算符
    auto operand = ParseUnaryExpr();
    if (!operand) return nullptr;
    return std::make_unique<UnaryExprAST>(opChar, std::move(operand));
  }

  // 不是一元运算符，回退到 primary 解析
  return ParsePrimary();
}

/// ParsePrimary — 分派到具体的 primary 解析函数
///
/// primary → number-expr
///         → identifier-expr
///         → paren-expr
///         → if-expr
///         → for-expr
///         → unary-expr  (如 -x 由 ParseUnaryExpr 处理后调用 ParsePrimary)
///
/// 注意: 一元运算符的解析由 ParseExpression 和 ParseBinOpRHS 驱动，
/// ParsePrimary 本身不处理一元运算符。
///
std::unique_ptr<ExprAST> ParsePrimary() {
  switch (g_CurrentToken) {
    case TOK_NUMBER:
      return ParseNumberExpr();
    case TOK_IDENTIFIER:
      return ParseIdentifierExpr();
    case TOK_IF:
      return ParseIfExpr();
    case TOK_FOR:
      return ParseForExpr();
    case TOK_VAR:
      return ParseVarExpr();
    case '(':
      return ParseParenExpr();
    default:
      return LogError(("unexpected token '" + std::to_string(g_CurrentToken) + "'").c_str());
  }
}

// ============================== 二元运算表达式解析 ===========================

/// ParseBinOpRHS — 优先级爬升算法核心
///
/// 输入: 当前已解析的左操作数 lhs，和最小允许优先级 exprPrec
/// 算法:
///   1. 查看当前 token 的优先级
///   2. 如果 < exprPrec，返回 lhs（不继续合并）
///   3. 否则读取运算符和右操作数 primary
///   4. 如果下一个运算符优先级更高，递归解析为右操作数的子表达式
///   5. 创建 BinaryExprAST，作为新的 lhs，回到步骤 1
///
std::unique_ptr<ExprAST> ParseBinOpRHS(int exprPrec,
                                       std::unique_ptr<ExprAST> lhs) {
  while (true) {
    int tokPrec = GetTokPrecedence();

    // 如果当前运算符优先级不足，停止合并
    if (tokPrec < exprPrec) {
      return lhs;
    }

    // 当前运算符
    int binOp = g_CurrentToken;
    getNextToken();  // 消费运算符

    // 解析右操作数（允许一元运算符如 -x）
    auto rhs = ParseUnaryExpr();
    if (!rhs) return nullptr;

    // 检查下一个运算符是否优先级更高
    // 如果是，将当前 rhs 扩展为包含更高优先级运算的表达式
    int nextPrec = GetTokPrecedence();
    if (tokPrec < nextPrec) {
      rhs = ParseBinOpRHS(tokPrec + 1, std::move(rhs));
      if (!rhs) return nullptr;
    }

    // 合并为新的左操作数
    lhs = std::make_unique<BinaryExprAST>(
        static_cast<char>(binOp), std::move(lhs), std::move(rhs));
  }
}

/// ParseExpression — 解析完整表达式（含二元运算符）
///
/// expression → primary (binop primary)*
///
std::unique_ptr<ExprAST> ParseExpression() {
  auto lhs = ParseUnaryExpr();
  if (!lhs) return nullptr;

  return ParseBinOpRHS(0, std::move(lhs));
}

// ============================== 函数原型解析 =================================

/// ParsePrototype — 解析函数原型
///
/// 三种形式:
///   1. 普通函数:   id '(' id* ')'                    → foo(x, y)
///   2. 二元运算符: 'binary' OPERATOR PRECEDENCE? '(' id id ')'
///                                                   → binary| 5 (x, y)
///   3. 一元运算符: 'unary'  OPERATOR '(' id ')'      → unary! (x)
///
std::unique_ptr<PrototypeAST> ParsePrototype() {
  std::string funcName;

  // 判断原型类型
  char operatorChar = 0;  // 非运算符则为 0
  int  binaryPrecedence = 0;

  switch (g_CurrentToken) {
    case TOK_IDENTIFIER:
      // 普通函数: foo(x, y, ...)
      funcName = g_IdentifierStr;
      getNextToken();
      break;

    case TOK_BINARY:
      // 二元自定义运算符: binary| 5 (x, y)
      getNextToken();
      if (g_CurrentToken < 128 && isprint(g_CurrentToken)) {
        operatorChar = static_cast<char>(g_CurrentToken);
      } else {
        return LogErrorProto("expected operator character after 'binary'");
      }
      getNextToken();

      // 读取可选优先级
      if (g_CurrentToken == TOK_NUMBER) {
        binaryPrecedence = static_cast<int>(g_NumberVal);
        if (binaryPrecedence < 1 || binaryPrecedence > 100) {
          return LogErrorProto("operator precedence must be between 1 and 100");
        }
        getNextToken();
      }
      funcName = "binary" + std::string(1, operatorChar);
      break;

    case TOK_UNARY:
      // 一元自定义运算符: unary! (x)
      getNextToken();
      if (g_CurrentToken < 128 && isprint(g_CurrentToken)) {
        operatorChar = static_cast<char>(g_CurrentToken);
      } else {
        return LogErrorProto("expected operator character after 'unary'");
      }
      getNextToken();
      funcName = "unary" + std::string(1, operatorChar);
      break;

    default:
      return LogErrorProto(
          "expected function name in prototype (identifier, 'binary', or 'unary')");
  }

  // 解析参数列表: '(' id* ')'
  if (g_CurrentToken != '(') {
    return LogErrorProto("expected '(' in prototype parameter list");
  }
  getNextToken();  // 消费 '('

  std::vector<std::string> params;
  while (g_CurrentToken == TOK_IDENTIFIER) {
    params.push_back(g_IdentifierStr);
    getNextToken();
  }

  if (g_CurrentToken != ')') {
    return LogErrorProto("expected ')' at end of prototype parameter list");
  }
  getNextToken();  // 消费 ')'

  // 运算符合法性验证
  if (operatorChar && params.size() == 1 && funcName.substr(0, 5) == "unary") {
    // 一元运算符: 正确
  } else if (operatorChar && params.size() == 2 && funcName.substr(0, 6) == "binary") {
    // 二元运算符: 正确
  } else if (!operatorChar) {
    // 普通函数: 正确
  } else {
    return LogErrorProto("operator parameter count mismatch");
  }

  return std::make_unique<PrototypeAST>(funcName, std::move(params),
                                        operatorChar, binaryPrecedence);
}

// ============================== 定义与外部声明 ===============================

/// ParseDefinition — 解析函数定义
///
/// definition → 'def' prototype expression
///
std::unique_ptr<FunctionAST> ParseDefinition() {
  getNextToken();  // 消费 'def'
  auto proto = ParsePrototype();
  if (!proto) return nullptr;

  // 注册运算符优先级（如果是二元自定义运算符）
  if (proto->isBinaryOp()) {
    s_BinOpPrecedence[proto->getOperator()] = proto->getPrecedence();
  }

  auto body = ParseExpression();
  if (!body) return nullptr;

  return std::make_unique<FunctionAST>(std::move(proto), std::move(body));
}

/// ParseExtern — 解析外部声明
///
/// external → 'extern' prototype
///
std::unique_ptr<PrototypeAST> ParseExtern() {
  getNextToken();  // 消费 'extern'
  return ParsePrototype();
}

/// ParseTopLevelExpr — 解析顶层表达式
///
/// 将表达式包装为一个匿名函数 "__anon_expr"，无参数，函数体为表达式本身。
/// 这样 JIT 可以像调用普通函数一样编译和执行它。
///
std::unique_ptr<FunctionAST> ParseTopLevelExpr(const std::string &anonName) {
  auto body = ParseExpression();
  if (!body) return nullptr;

  auto proto = std::make_unique<PrototypeAST>(anonName,
                                              std::vector<std::string>());
  return std::make_unique<FunctionAST>(std::move(proto), std::move(body));
}

// ============================== REPL 高层驱动 ================================

/// HandleDefinition — REPL: 处理函数定义
/// 1. 解析函数定义
/// 2. 语义分析
/// 3. LLVM IR 生成
/// 4. LLVM Pass 优化
/// 5. JIT 注册（在 main.cpp 中完成）
///
void HandleDefinition() {
  auto funcAST = ParseDefinition();
  if (!funcAST) {
    getNextToken();  // 出错时跳过当前 token 恢复
    return;
  }

  // 语义分析
  if (!SemanticAnalyzer::analyze(*funcAST)) {
    fprintf(stderr, "[Semantic Error] Function '%s' failed semantic check\n",
            funcAST->getProto().getName().c_str());
    return;
  }

  // IR 生成
  llvm::Function *func = funcAST->codegen();
  if (!func) {
    fprintf(stderr, "[CodeGen Error] Failed to generate IR\n");
    return;
  }

  // Pass 优化
  Optimizer::optimizeFunction(func);
  Optimizer::optimizeModule(g_Module.get());

  fprintf(stderr, "[Info] Parsed function definition: %s\n",
          funcAST->getProto().getName().c_str());

  // IR 打印: 注释掉以保持轻量
  // 可以在 main.cpp 中通过设置 -print-ir 选项控制
}

/// HandleExtern — REPL: 处理外部声明
///
void HandleExtern() {
  auto protoAST = ParseExtern();
  if (!protoAST) {
    getNextToken();
    return;
  }

  // IR 生成（仅函数声明，无函数体）
  llvm::Function *func = protoAST->codegen();
  if (!func) {
    fprintf(stderr, "[CodeGen Error] Failed to generate extern prototype\n");
    return;
  }

  fprintf(stderr, "[Info] Parsed extern: %s\n", protoAST->getName().c_str());
}

/// HandleTopLevelExpression — REPL: 处理顶层表达式
///
void HandleTopLevelExpression(const std::string &anonName) {
  auto funcAST = ParseTopLevelExpr(anonName);
  if (!funcAST) {
    getNextToken();
    return;
  }

  // 语义分析
  if (!SemanticAnalyzer::analyze(*funcAST)) {
    fprintf(stderr, "[Semantic Error] Top-level expression failed semantic check\n");
    return;
  }

  // IR 生成
  llvm::Function *func = funcAST->codegen();
  if (!func) {
    fprintf(stderr, "[CodeGen Error] Failed to generate IR for top-level expr\n");
    return;
  }

  // Pass 优化
  Optimizer::optimizeFunction(func);

  fprintf(stderr, "[Info] Parsed top-level expression\n");
}
