// =============================================================================
// KaleidoscopeAST.h — 抽象语法树 (AST) 节点定义
// =============================================================================
//
// 节点体系：
//
//   ExprAST (基类)         — 所有表达式的抽象基类
//   ├── NumberExprAST      — 浮点数常量，如 3.14
//   ├── VariableExprAST    — 变量引用，如 x
//   ├── BinaryExprAST      — 二元运算，如 x + y
//   ├── UnaryExprAST       — 一元运算，如 -x
//   ├── CallExprAST        — 函数调用，如 foo(x)
//   ├── IfExprAST          — if-then-else 条件表达式
//   └── ForExprAST         — for 循环表达式
//
//   PrototypeAST           — 函数原型（名称 + 参数列表 + 运算符信息）
//   FunctionAST            — 函数定义（原型 + 函数体表达式）
//
// 每个节点提供 codegen() 方法用于 LLVM IR 生成，
// 以及 toString() / print() 方法用于 AST 可视化调试。
// =============================================================================

#ifndef KALEIDOSCOPE_AST_H
#define KALEIDOSCOPE_AST_H

#include <memory>
#include <string>
#include <vector>

// 前向声明：CodeGen 中使用 LLVM 类型，仅在 .cpp 中包含 LLVM 头
namespace llvm {
  class Value;
  class Function;
  class Module;
  class LLVMContext;
}

// ============================== 前向声明 =====================================

class ExprAST;
class PrototypeAST;

// ============================== ExprAST 基类 =================================

/// ExprAST — 所有 AST 表达式的抽象基类
/// codegen() 返回 LLVM Value*，代表生成的 IR 值
class ExprAST {
public:
  virtual ~ExprAST() = default;

  /// 生成 LLVM IR 并返回表示该表达式的 LLVM Value
  virtual llvm::Value *codegen() = 0;

  /// 返回可读的 AST 节点描述，用于调试
  virtual std::string toString() const = 0;
};

// ============================== 字面量 =======================================

/// NumberExprAST — 浮点数常量节点
/// 例如: 1.0, 3.14, 2.0
class NumberExprAST : public ExprAST {
  double m_Value;  // 常量值

public:
  explicit NumberExprAST(double value) : m_Value(value) {}

  llvm::Value *codegen() override;
  std::string  toString() const override {
    return "Number(" + std::to_string(m_Value) + ")";
  }

  double getValue() const { return m_Value; }
};

// ============================== 变量 =========================================

/// VariableExprAST — 变量引用节点
/// 例如: x, foo, myVar
class VariableExprAST : public ExprAST {
  std::string m_Name;  // 变量名

public:
  explicit VariableExprAST(const std::string &name) : m_Name(name) {}

  llvm::Value *codegen() override;
  std::string  toString() const override {
    return "Variable(" + m_Name + ")";
  }

  const std::string &getName() const { return m_Name; }
};

// ============================== 二元运算 =====================================

/// BinaryExprAST — 二元运算节点
/// 例如: 1 + 2, x * y, a < b
/// 运算符可以是预定义的 (+, -, *, /, <) 或用 'def binary...' 自定义的
class BinaryExprAST : public ExprAST {
  char                m_Op;        // 运算符字符
  std::unique_ptr<ExprAST> m_LHS;  // 左操作数
  std::unique_ptr<ExprAST> m_RHS;  // 右操作数

public:
  BinaryExprAST(char op,
                std::unique_ptr<ExprAST> lhs,
                std::unique_ptr<ExprAST> rhs)
    : m_Op(op), m_LHS(std::move(lhs)), m_RHS(std::move(rhs)) {}

  llvm::Value *codegen() override;
  std::string  toString() const override {
    return "Binary(" + std::string(1, m_Op) + ", "
         + m_LHS->toString() + ", "
         + m_RHS->toString() + ")";
  }

  char                    getOp()  const { return m_Op; }
  const ExprAST*          getLHS() const { return m_LHS.get(); }
  const ExprAST*          getRHS() const { return m_RHS.get(); }
};

// ============================== 一元运算 =====================================

/// UnaryExprAST — 一元运算节点
/// 例如: -x, !flag
/// 运算符用 'def unary...' 自定义
class UnaryExprAST : public ExprAST {
  char                m_Op;        // 运算符字符
  std::unique_ptr<ExprAST> m_Operand;  // 操作数

public:
  UnaryExprAST(char op, std::unique_ptr<ExprAST> operand)
    : m_Op(op), m_Operand(std::move(operand)) {}

  llvm::Value *codegen() override;
  std::string  toString() const override {
    return "Unary(" + std::string(1, m_Op) + ", "
         + m_Operand->toString() + ")";
  }
};

// ============================== 函数调用 =====================================

/// CallExprAST — 函数调用节点
/// 例如: sin(x), foo(1, 2), myFunc()
/// 内置函数（如 sin, cos, atan）通过 extern 声明后直接调用
class CallExprAST : public ExprAST {
  std::string                     m_Callee;    // 被调函数名
  std::vector<std::unique_ptr<ExprAST>> m_Args; // 实参列表

public:
  CallExprAST(const std::string &callee,
              std::vector<std::unique_ptr<ExprAST>> args)
    : m_Callee(callee), m_Args(std::move(args)) {}

  llvm::Value *codegen() override;
  std::string  toString() const override;
};

// ============================== if-then-else =================================

/// IfExprAST — if-then-else 条件表达式节点
///
/// 语义: if <条件> then <真分支> else <假分支>
/// 整个 if 表达式的值是其中某一分支的值（类似 C 的三目运算符 ?:）
///
/// LLVM IR 生成策略：
///   1. 创建三个 BasicBlock: then, else, merge
///   2. 条件跳转分派到 then/else
///   3. 然后在 merge 用 phi 节点合并结果
///
class IfExprAST : public ExprAST {
  std::unique_ptr<ExprAST> m_Cond;    // 条件表达式
  std::unique_ptr<ExprAST> m_Then;    // then 分支
  std::unique_ptr<ExprAST> m_Else;    // else 分支

public:
  IfExprAST(std::unique_ptr<ExprAST> cond,
            std::unique_ptr<ExprAST> thenExpr,
            std::unique_ptr<ExprAST> elseExpr)
    : m_Cond(std::move(cond)),
      m_Then(std::move(thenExpr)),
      m_Else(std::move(elseExpr)) {}

  llvm::Value *codegen() override;
  std::string  toString() const override {
    return "If(" + m_Cond->toString() + ", "
         + m_Then->toString() + ", "
         + m_Else->toString() + ")";
  }

  const ExprAST *getCond() const { return m_Cond.get(); }
  const ExprAST *getThen() const { return m_Then.get(); }
  const ExprAST *getElse() const { return m_Else.get(); }
};

// ============================== 变量声明 =====================================

/// VarExprAST — 变量声明表达式节点
///
/// 语法: var <变量名> (= <初始化表达式>)?
///
/// 语义:
///   1. 在当前作用域声明新变量
///   2. 如果提供初始化表达式则计算并赋值
///   3. 变量必须先声明再使用（在语义分析中检查）
///
class VarExprAST : public ExprAST {
  std::string                m_VarName;   // 变量名
  std::unique_ptr<ExprAST>  m_Init;      // 初始化表达式（可为 nullptr → 默认 0.0）
  std::unique_ptr<ExprAST>  m_Body;      // 'in' 后的主体表达式

public:
  VarExprAST(const std::string &varName,
             std::unique_ptr<ExprAST> init,
             std::unique_ptr<ExprAST> body)
    : m_VarName(varName), m_Init(std::move(init)), m_Body(std::move(body)) {}

  llvm::Value *codegen() override;
  std::string  toString() const override {
    std::string r = "Var(" + m_VarName;
    if (m_Init) r += " = " + m_Init->toString();
    r += ", " + m_Body->toString() + ")";
    return r;
  }

  const std::string &getVarName() const { return m_VarName; }
  const ExprAST     *getInit()    const { return m_Init.get(); }
  const ExprAST     *getBody()    const { return m_Body.get(); }
};

// ============================== for 循环 =====================================

/// ForExprAST — for 循环表达式节点
///
/// 语义: for <变量名> = <起始值>, <终止条件>, <步长> in <循环体>
/// 其中步长为可选项，默认步长 1.0
///
/// LLVM IR 生成策略：
///   1. 创建四个 BasicBlock: preheader, loop, step, after
///   2. 循环变量用 phi 节点管理
///   3. 在 step 块中更新循环变量
///
class ForExprAST : public ExprAST {
  std::string                m_VarName;  // 循环变量名
  std::unique_ptr<ExprAST>  m_Start;    // 起始值
  std::unique_ptr<ExprAST>  m_End;      // 终止条件
  std::unique_ptr<ExprAST>  m_Step;     // 步长（可为 nullptr，默认 1.0）
  std::unique_ptr<ExprAST>  m_Body;     // 循环体

public:
  ForExprAST(const std::string &varName,
             std::unique_ptr<ExprAST> start,
             std::unique_ptr<ExprAST> end,
             std::unique_ptr<ExprAST> step,
             std::unique_ptr<ExprAST> body)
    : m_VarName(varName),
      m_Start(std::move(start)),
      m_End(std::move(end)),
      m_Step(std::move(step)),
      m_Body(std::move(body)) {}

  llvm::Value *codegen() override;
  std::string  toString() const override;

  const std::string &getLoopVar() const { return m_VarName; }
  const ExprAST     *getStart()   const { return m_Start.get(); }
  const ExprAST     *getEnd()     const { return m_End.get(); }
  const ExprAST     *getStep()    const { return m_Step.get(); }
  const ExprAST     *getBody()    const { return m_Body.get(); }
};

// ============================== 函数原型 =====================================

/// PrototypeAST — 函数原型节点
///
/// 包含函数名称、参数列表、运算符优先级信息。
/// 如果是自定义运算符 (binary/unary)，还会记录优先级。
///
/// 示例:
///   def foo(x, y)     → 普通函数原型
///   def binary| 5 (x, y)  → 自定义优先级为 5 的二元运算符 '|'
///   def unary! (x)         → 自定义一元运算符 '!'
///
class PrototypeAST {
  std::string              m_Name;        // 函数名
  std::vector<std::string> m_Params;      // 参数名列表
  char                     m_Operator;    // 运算符字符（非运算符则为 0）
  int                      m_Precedence;  // 运算符优先级（1~100）

public:
  PrototypeAST(const std::string &name,
               std::vector<std::string> params,
               char op = 0, int prec = 0)
    : m_Name(name),
      m_Params(std::move(params)),
      m_Operator(op),
      m_Precedence(prec) {}

  /// 生成 LLVM Function 原型声明
  llvm::Function *codegen();

  std::string toString() const;

  const std::string &getName()       const { return m_Name; }
  bool               isOperator()    const { return m_Operator != 0; }
  bool               isUnaryOp()     const { return m_Operator != 0 && m_Params.size() == 1; }
  bool               isBinaryOp()    const { return m_Operator != 0 && m_Params.size() == 2; }
  char               getOperator()   const { return m_Operator; }
  int                getPrecedence() const { return m_Precedence; }
  const std::vector<std::string> &getParams()  const { return m_Params; }
};

// ============================== 函数定义 =====================================

/// FunctionAST — 函数定义节点
///
/// 由 Prototype（原型）和 ExprAST（函数体）组成。
/// 函数体是一个表达式，其值即为函数返回值。
///
/// 示例:
///   def square(x) x * x;       → Prototype("square", ["x"]) + 体 Binary('*', x, x)
///   def fib(x) if x < 3 then 1 else fib(x-1) + fib(x-2);
///
class FunctionAST {
  std::unique_ptr<PrototypeAST> m_Proto;  // 函数原型
  std::unique_ptr<ExprAST>      m_Body;   // 函数体（表达式）

public:
  FunctionAST(std::unique_ptr<PrototypeAST> proto,
              std::unique_ptr<ExprAST> body)
    : m_Proto(std::move(proto)), m_Body(std::move(body)) {}

  /// 生成 LLVM IR 函数定义（原型 + 体）
  llvm::Function *codegen();

  const PrototypeAST &getProto() const { return *m_Proto; }
  const ExprAST      &getBody()  const { return *m_Body; }

  std::string toString() const {
    return m_Proto->toString() + "\n  Body: " + m_Body->toString();
  }
};

#endif // KALEIDOSCOPE_AST_H
