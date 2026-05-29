// =============================================================================
// KaleidoscopeCodeGen.cpp — LLVM IR 代码生成实现
// =============================================================================
//
// 每个 AST 节点对应的 LLVM IR 生成策略：
//
// NumberExprAST  → ConstantFP::get()       — 浮点常量
// VariableExprAST → CreateLoad()            — 从 Alloca 加载变量
// BinaryExprAST  → CreateFAdd/FSub/FMul/FDiv — 浮点二元运算
//                 → CreateFCmpULT + Select  — 比较运算 (<)
//                 → 函数调用                — 自定义运算符
// UnaryExprAST   → 函数调用                 — 自定义一元运算
// CallExprAST    → CreateCall()            — LLVM Call 指令
// IfExprAST      → 分支 + PHI 节点          — 条件选择
// ForExprAST     → PHI + 循环 BasicBlock   — 循环
// PrototypeAST   → Function::Create()      — LLVM 函数声明
// FunctionAST    → 创建函数体 BasicBlock    — 完整函数定义
// =============================================================================

#include "KaleidoscopeCodeGen.h"
#include "KaleidoscopeAST.h"
#include "KaleidoscopeLexer.h"

#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/BasicBlock.h"
#include "llvm/IR/Value.h"
#include "llvm/IR/Type.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/Verifier.h"
#include "llvm/IR/DerivedTypes.h"

#include <cstdio>
#include <algorithm>

// ============================== 全局变量定义 =================================

std::unique_ptr<llvm::LLVMContext> g_LLVMContext;
std::unique_ptr<llvm::Module>      g_Module;
std::unique_ptr<llvm::IRBuilder<>> g_Builder;

std::map<std::string, llvm::AllocaInst *> g_NamedValues;
std::map<char, int> s_BinOpPrecedence;
std::set<std::string> g_KnownFunctions;

// ============================== 初始化 =======================================

/// InitializeCodeGen — 创建 LLVM 核心对象
///
void InitializeCodeGen() {
  g_LLVMContext = std::make_unique<llvm::LLVMContext>();
  g_Module      = std::make_unique<llvm::Module>("Kaleidoscope JIT", *g_LLVMContext);
  g_Builder     = std::make_unique<llvm::IRBuilder<>>(*g_LLVMContext);
}

/// InitializeModuleAndPassManager — 重置 Module（创建新模块）
/// 在 JIT 添加模块后调用，为下一个代码段准备新模块
///
void InitializeModuleAndPassManager() {
  g_Module = std::make_unique<llvm::Module>("Kaleidoscope JIT", *g_LLVMContext);
}

// ============================== 辅助函数 =====================================

/// CreateEntryBlockAlloca — 在函数入口块创建 Alloca 指令
///
/// 为什么用 Alloca + load/store 而不用 SSA 值？
///   1. 简化变量定义和赋值的 IR 生成
///   2. 对 if-else 中的变量赋值不需要 PHI 节点
///   3. LLVM mem2reg pass 会自动将 Alloca 提升为 SSA 寄存器
///
/// @param func    所属函数
/// @param varName 变量名（用于调试信息）
/// @return        创建的 AllocaInst 指针
///
llvm::AllocaInst *CreateEntryBlockAlloca(llvm::Function *func,
                                         const std::string &varName) {
  llvm::IRBuilder<> tmpBuilder(
      &func->getEntryBlock(), func->getEntryBlock().begin());
  return tmpBuilder.CreateAlloca(llvm::Type::getDoubleTy(*g_LLVMContext),
                                 nullptr, varName);
}

/// GetFunction — 在模块中查找函数，找不到时尝试从外部声明获取
///
/// 查找顺序：
///   1. 当前模块中已定义的函数
///   2. 当前模块中已声明的外部函数（通过 extern）
///   3. 用给定名称创建新的外部函数声明
///
llvm::Function *GetFunction(const std::string &name, size_t numParams) {
  // 先检查模块中是否已有该函数
  if (auto *func = g_Module->getFunction(name)) {
    return func;
  }

  // 未在当前模块找到 — 在当前模块声明为外部函数。
  // JIT 的跨模块链接会在运行时将其解析到已提交模块中的实际定义。
  std::vector<llvm::Type *> paramTypes(numParams,
                                       llvm::Type::getDoubleTy(*g_LLVMContext));
  llvm::FunctionType *funcType = llvm::FunctionType::get(
      llvm::Type::getDoubleTy(*g_LLVMContext), paramTypes, false);
  return llvm::Function::Create(funcType, llvm::Function::ExternalLinkage,
                                name, g_Module.get());
}

/// FunctionExists — 跨模块检查函数是否已定义
bool FunctionExists(const std::string &name) {
  if (g_Module && g_Module->getFunction(name)) return true;
  return g_KnownFunctions.count(name) > 0;
}

// ============================== 数值 IR 生成 =================================

/// NumberExprAST::codegen — 生成浮点常量
///
/// LLVM IR:  ret double 3.140000e+00
///
llvm::Value *NumberExprAST::codegen() {
  return llvm::ConstantFP::get(*g_LLVMContext,
                               llvm::APFloat(m_Value));
}

// ============================== 变量 IR 生成 =================================

/// VariableExprAST::codegen — 生成变量加载
///
/// 从 Alloca 栈地址加载变量值。
/// 如果变量未在符号表中找到，报告错误。
///
/// LLVM IR:  %x = load double, double* %x_alloca
///
llvm::Value *VariableExprAST::codegen() {
  // 在 namedValues 中查找变量
  auto it = g_NamedValues.find(m_Name);
  if (it == g_NamedValues.end()) {
    fprintf(stderr, "[CodeGen Error] Unknown variable '%s'\n", m_Name.c_str());
    return nullptr;
  }

  // 从 Alloca 加载值
  return g_Builder->CreateLoad(llvm::Type::getDoubleTy(*g_LLVMContext),
                               it->second, m_Name.c_str());
}

// ============================== 二元运算 IR 生成 =============================

/// BinaryExprAST::codegen — 生成二元运算 IR
///
/// 内建运算符处理:
///   '+' → CreateFAdd
///   '-' → CreateFSub
///   '*' → CreateFMul
///   '/' → CreateFDiv
///   '<' → CreateFCmpULT + CreateUIToFP（将布尔值转为 double）
///   '=' → CreateStore（赋值）
///
/// 自定义运算符 → 生成函数调用 "binaryX"(lhs, rhs)
///
llvm::Value *BinaryExprAST::codegen() {
  // 赋值是特例：'=' 的 LHS 必须是 VariableExprAST
  if (m_Op == '=') {
    auto *varExpr = dynamic_cast<VariableExprAST *>(m_LHS.get());
    if (!varExpr) {
      fprintf(stderr, "[CodeGen Error] Destination of '=' must be a variable\n");
      return nullptr;
    }

    // 生成右操作数的 IR
    llvm::Value *rhsVal = m_RHS->codegen();
    if (!rhsVal) return nullptr;

    // 查找变量 Alloca
    auto it = g_NamedValues.find(varExpr->getName());
    if (it == g_NamedValues.end()) {
      fprintf(stderr, "[CodeGen Error] Unknown variable '%s'\n",
              varExpr->getName().c_str());
      return nullptr;
    }

    // 生成 store 指令
    g_Builder->CreateStore(rhsVal, it->second);
    return rhsVal;
  }

  // 其他二元运算：先生成左右操作数的 IR
  llvm::Value *lhsVal = m_LHS->codegen();
  llvm::Value *rhsVal = m_RHS->codegen();
  if (!lhsVal || !rhsVal) return nullptr;

  switch (m_Op) {
    case '+':
      return g_Builder->CreateFAdd(lhsVal, rhsVal, "addtmp");
    case '-':
      return g_Builder->CreateFSub(lhsVal, rhsVal, "subtmp");
    case '*':
      return g_Builder->CreateFMul(lhsVal, rhsVal, "multmp");
    case '/':
      return g_Builder->CreateFDiv(lhsVal, rhsVal, "divtmp");
    case '<': {
      // 比较返回 i1，需要转换为 double：true=1.0, false=0.0
      llvm::Value *cmp = g_Builder->CreateFCmpULT(lhsVal, rhsVal, "cmptmp");
      return g_Builder->CreateUIToFP(cmp,
                                     llvm::Type::getDoubleTy(*g_LLVMContext),
                                     "booltmp");
    }
    default:
      break;
  }

  // 用户自定义二元运算符: 生成为函数调用 "binaryX"(lhs, rhs)
  llvm::Function *func = GetFunction(std::string("binary") + m_Op, 2);
  if (!func) {
    fprintf(stderr, "[CodeGen Error] Unknown binary operator '%c'\n", m_Op);
    return nullptr;
  }
  return g_Builder->CreateCall(func, {lhsVal, rhsVal}, "binop");
}

// ============================== 一元运算 IR 生成 =============================

/// UnaryExprAST::codegen — 生成一元运算 IR
///
/// 内建:  '-' → CreateFNeg
/// 自定义: → 函数调用 "unaryX"(operand)
///
llvm::Value *UnaryExprAST::codegen() {
  llvm::Value *operandVal = m_Operand->codegen();
  if (!operandVal) return nullptr;

  // 内建一元运算
  if (m_Op == '-') {
    return g_Builder->CreateFNeg(operandVal, "negtmp");
  }

  // 用户自定义一元运算符: 函数调用
  llvm::Function *func = GetFunction(std::string("unary") + m_Op, 1);
  if (!func) {
    fprintf(stderr, "[CodeGen Error] Unknown unary operator '%c'\n", m_Op);
    return nullptr;
  }
  return g_Builder->CreateCall(func, {operandVal}, "unop");
}

// ============================== 变量声明 IR 生成 ============================

/// VarExprAST::codegen — 生成变量声明 + 作用域表达式 IR
///
/// 实现策略：
///   1. 在当前函数的入口块创建 Alloca
///   2. 计算初始化表达式并 store
///   3. 将变量注册到符号表（g_NamedValues），保存旧值用于恢复
///   4. 生成主体表达式 IR
///   5. 恢复外层同名变量（如果有）
///   6. 返回主体表达式的值
///
/// LLVM IR 结构:
///   %alloca = alloca double
///   store double %init_val, double* %alloca
///   %result = ...主体表达式...
///   ret double %result
///
llvm::Value *VarExprAST::codegen() {
  llvm::Function *func = g_Builder->GetInsertBlock()->getParent();

  // 1. 创建 Alloca
  llvm::AllocaInst *alloca = CreateEntryBlockAlloca(func, m_VarName);

  // 2. 计算初始值并 store
  llvm::Value *initVal;
  if (m_Init) {
    initVal = m_Init->codegen();
    if (!initVal) return nullptr;
  } else {
    initVal = llvm::ConstantFP::get(*g_LLVMContext, llvm::APFloat(0.0));
  }
  g_Builder->CreateStore(initVal, alloca);

  // 3. 注册到符号表，保存可能存在的旧值
  llvm::AllocaInst *oldVal = g_NamedValues[m_VarName];
  g_NamedValues[m_VarName] = alloca;

  // 4. 生成主体表达式
  llvm::Value *bodyVal = m_Body->codegen();
  if (!bodyVal) return nullptr;

  // 5. 恢复外层同名变量
  if (oldVal) {
    g_NamedValues[m_VarName] = oldVal;
  } else {
    g_NamedValues.erase(m_VarName);
  }

  // 6. 返回主体表达式的值
  return bodyVal;
}

// ============================== 函数调用 IR 生成 =============================

/// CallExprAST::codegen — 生成函数调用 IR
///
/// LLVM IR:  %result = call double @foo(double %arg)
///
llvm::Value *CallExprAST::codegen() {
  // 查找被调函数
  llvm::Function *calleeFunc = GetFunction(m_Callee, m_Args.size());
  if (!calleeFunc) {
    fprintf(stderr, "[CodeGen Error] Call to unknown function '%s'\n",
            m_Callee.c_str());
    return nullptr;
  }

  // 参数数量校验
  if (calleeFunc->arg_size() != m_Args.size()) {
    fprintf(stderr, "[CodeGen Error] Function '%s' expects %zu arguments, "
                    "but %zu provided\n",
            m_Callee.c_str(), calleeFunc->arg_size(), m_Args.size());
    return nullptr;
  }

  // 生成所有实参的 IR
  std::vector<llvm::Value *> args;
  for (auto &arg : m_Args) {
    llvm::Value *argVal = arg->codegen();
    if (!argVal) return nullptr;
    args.push_back(argVal);
  }

  return g_Builder->CreateCall(calleeFunc, args, "calltmp");
}

/// CallExprAST::toString — 生成函数调用的调试字符串
std::string CallExprAST::toString() const {
  std::string result = "Call(" + m_Callee + ", [";
  for (size_t i = 0; i < m_Args.size(); ++i) {
    if (i > 0) result += ", ";
    result += m_Args[i]->toString();
  }
  result += "])";
  return result;
}

// ============================== if-then-else IR 生成 =========================

/// IfExprAST::codegen — 生成 if-then-else 条件分支 IR
///
/// 生成的 LLVM IR 结构:
///
///   entry:
///     %cond = ...条件计算...
///     %bool = fcmp one double %cond, 0.0
///     br i1 %bool, label %then, label %else
///
///   then:
///     ...then 分支计算...
///     br label %merge
///
///   else:
///     ...else 分支计算...
///     br label %merge
///
///   merge:
///     %phi = phi double [%then_val, %then], [%else_val, %else]
///     ...继续使用 %phi...
///
llvm::Value *IfExprAST::codegen() {
  // 1. 生成条件表达式 IR
  llvm::Value *condVal = m_Cond->codegen();
  if (!condVal) return nullptr;

  // 将条件转为布尔值: 与 0.0 比较
  condVal = g_Builder->CreateFCmpONE(
      condVal,
      llvm::ConstantFP::get(*g_LLVMContext, llvm::APFloat(0.0)),
      "ifcond");

  // 2. 创建三个 BasicBlock: then, else, merge
  llvm::Function *func = g_Builder->GetInsertBlock()->getParent();
  llvm::BasicBlock *thenBB  = llvm::BasicBlock::Create(*g_LLVMContext, "then", func);
  llvm::BasicBlock *elseBB  = llvm::BasicBlock::Create(*g_LLVMContext, "else");
  llvm::BasicBlock *mergeBB = llvm::BasicBlock::Create(*g_LLVMContext, "ifcont");

  // 3. 条件分支指令
  g_Builder->CreateCondBr(condVal, thenBB, elseBB);

  // 4. 生成 then 分支 IR
  g_Builder->SetInsertPoint(thenBB);
  llvm::Value *thenVal = m_Then->codegen();
  if (!thenVal) return nullptr;

  // then 分支跳转到 merge（如果当前块没有被提前终止）
  g_Builder->CreateBr(mergeBB);
  // 记录 then 分支的最后插入点（用于 PHI 节点）
  llvm::BasicBlock *thenEndBB = g_Builder->GetInsertBlock();

  // 5. 生成 else 分支 IR
  func->insert(func->end(), elseBB);
  g_Builder->SetInsertPoint(elseBB);
  llvm::Value *elseVal = m_Else->codegen();
  if (!elseVal) return nullptr;

  g_Builder->CreateBr(mergeBB);
  llvm::BasicBlock *elseEndBB = g_Builder->GetInsertBlock();

  // 6. 生成 merge 块的 PHI 节点
  func->insert(func->end(), mergeBB);
  g_Builder->SetInsertPoint(mergeBB);

  llvm::PHINode *phiNode = g_Builder->CreatePHI(
      llvm::Type::getDoubleTy(*g_LLVMContext), 2, "iftmp");
  phiNode->addIncoming(thenVal, thenEndBB);
  phiNode->addIncoming(elseVal, elseEndBB);

  return phiNode;
}

// ============================== for 循环 IR 生成 =============================

/// ForExprAST::codegen — 生成 for 循环 IR
///
/// 生成的 LLVM IR 结构:
///
///   entry:
///     %var = alloca double
///     store double %startVal, double* %var
///     br label %loop
///
///   loop:
///     ; 循环体执行（结果存入 bodyResult）
///     br label %step
///
///   step:
///     %next = fadd double %cur, %stepVal
///     store double %next, double* %var
///     %cond = fcmp ... %endCond, 0.0
///     br i1 %cond, label %loop, label %after
///
///   after:
///     %result = load double, double* %bodyResult
///     ...使用 %result 作为 for 表达式的值...
///
/// for 循环返回最后一次循环体表达式的值（而非固定 0.0）。
///
llvm::Value *ForExprAST::codegen() {
  llvm::Function *func = g_Builder->GetInsertBlock()->getParent();

  // 1. 创建循环变量的 Alloca 和 body 结果存储
  llvm::AllocaInst *alloca = CreateEntryBlockAlloca(func, m_VarName);
  llvm::AllocaInst *bodyResultAlloca = CreateEntryBlockAlloca(func, "for.res");

  // 初始化 bodyResult 为 0.0
  g_Builder->CreateStore(
      llvm::ConstantFP::get(*g_LLVMContext, llvm::APFloat(0.0)),
      bodyResultAlloca);

  // 计算起始值并 store
  llvm::Value *startVal = m_Start->codegen();
  if (!startVal) return nullptr;
  g_Builder->CreateStore(startVal, alloca);

  // 2. 创建循环头 BasicBlock
  llvm::BasicBlock *loopBB = llvm::BasicBlock::Create(*g_LLVMContext, "loop", func);
  g_Builder->CreateBr(loopBB);
  g_Builder->SetInsertPoint(loopBB);

  // 3. 注册循环变量（保存旧值用于恢复）
  llvm::AllocaInst *oldVar = g_NamedValues[m_VarName];
  g_NamedValues[m_VarName] = alloca;

  // 4. 生成循环体 IR 并保存结果
  llvm::Value *bodyVal = m_Body->codegen();
  if (!bodyVal) return nullptr;
  g_Builder->CreateStore(bodyVal, bodyResultAlloca);

  // 5. 生成步长计算
  llvm::Value *stepVal;
  if (m_Step) {
    stepVal = m_Step->codegen();
    if (!stepVal) return nullptr;
  } else {
    stepVal = llvm::ConstantFP::get(*g_LLVMContext, llvm::APFloat(1.0));
  }

  // 加载当前值 + 步长 → store back
  llvm::Value *curVar = g_Builder->CreateLoad(
      llvm::Type::getDoubleTy(*g_LLVMContext), alloca, m_VarName.c_str());
  llvm::Value *nextVar = g_Builder->CreateFAdd(curVar, stepVal, "nextvar");
  g_Builder->CreateStore(nextVar, alloca);

  // 6. 终止条件判断
  llvm::Value *endCond = m_End->codegen();
  if (!endCond) return nullptr;
  endCond = g_Builder->CreateFCmpONE(
      endCond,
      llvm::ConstantFP::get(*g_LLVMContext, llvm::APFloat(0.0)),
      "loopcond");

  // 7. 创建 after 块
  llvm::BasicBlock *afterBB = llvm::BasicBlock::Create(*g_LLVMContext,
                                                       "afterloop", func);
  g_Builder->CreateCondBr(endCond, loopBB, afterBB);
  g_Builder->SetInsertPoint(afterBB);

  // 8. 恢复外层同名变量
  if (oldVar) {
    g_NamedValues[m_VarName] = oldVar;
  } else {
    g_NamedValues.erase(m_VarName);
  }

  // 9. 返回最后一次循环体表达式的值
  return g_Builder->CreateLoad(
      llvm::Type::getDoubleTy(*g_LLVMContext), bodyResultAlloca, "for.res");
}

/// ForExprAST::toString — 生成 for 循环的调试字符串
std::string ForExprAST::toString() const {
  std::string result = "For(" + m_VarName + " = " + m_Start->toString();
  result += ", " + m_End->toString();
  if (m_Step) {
    result += ", " + m_Step->toString();
  }
  result += ", " + m_Body->toString() + ")";
  return result;
}

// ============================== 函数原型 IR 生成 =============================

/// PrototypeAST::codegen — 生成 LLVM 函数声明
///
/// Kaleidoscope 中所有函数参数和返回值都是 double 类型。
/// 函数类型: double (double, double, ...)
///
/// LLVM IR:  declare double @foo(double, double)
///
llvm::Function *PrototypeAST::codegen() {
  // 构造函数类型: double(double, double, ...)
  std::vector<llvm::Type *> paramTypes(m_Params.size(),
                                       llvm::Type::getDoubleTy(*g_LLVMContext));
  llvm::FunctionType *funcType = llvm::FunctionType::get(
      llvm::Type::getDoubleTy(*g_LLVMContext), paramTypes, false);

  // 创建或获取函数
  llvm::Function *func = llvm::Function::Create(
      funcType, llvm::Function::ExternalLinkage, m_Name, g_Module.get());

  // 为参数命名
  unsigned idx = 0;
  for (auto &arg : func->args()) {
    arg.setName(m_Params[idx++]);
  }

  return func;
}

/// PrototypeAST::toString — 生成函数原型的调试字符串
std::string PrototypeAST::toString() const {
  std::string result;
  if (isUnaryOp()) {
    result = "unary " + std::string(1, m_Operator);
  } else if (isBinaryOp()) {
    result = "binary " + std::string(1, m_Operator) + " " + std::to_string(m_Precedence);
  } else {
    result = m_Name;
  }

  result += "(";
  for (size_t i = 0; i < m_Params.size(); ++i) {
    if (i > 0) result += ", ";
    result += m_Params[i];
  }
  result += ")";
  return result;
}

// ============================== 函数定义 IR 生成 =============================

/// FunctionAST::codegen — 生成完整的 LLVM 函数定义
///
/// 步骤:
///   1. 获取或创建函数（检查与已有声明的冲突）
///   2. 创建入口 BasicBlock 并设置 IRBuilder 插入点
///   3. 为所有参数创建 Alloca 并 store 初始值
///   4. 将参数加入符号表
///   5. 生成函数体 IR
///   6. 创建返回值指令 (CreateRet)
///   7. 验证函数 IR 的正确性
///
llvm::Function *FunctionAST::codegen() {
  // 1. 获取或创建函数
  //    先检查是否已有同名函数声明（通过 extern）
  llvm::Function *func = g_Module->getFunction(m_Proto->getName());

  if (!func) {
    // 函数不存在，用原型创建
    func = m_Proto->codegen();
  } else if (func->size() > 0) {
    // 函数已定义，不可重复定义
    fprintf(stderr, "[CodeGen Error] Function '%s' already defined\n",
            m_Proto->getName().c_str());
    return nullptr;
  } else if (func->arg_size() != m_Proto->getParams().size()) {
    // 函数声明与定义的参数数量不匹配
    fprintf(stderr, "[CodeGen Error] Function '%s' parameter count mismatch "
                    "(declared %zu, defined %zu)\n",
            m_Proto->getName().c_str(),
            func->arg_size(), m_Proto->getParams().size());
    return nullptr;
  }

  // 2. 创建入口 BasicBlock
  llvm::BasicBlock *entryBB = llvm::BasicBlock::Create(*g_LLVMContext,
                                                       "entry", func);
  g_Builder->SetInsertPoint(entryBB);

  // 3. 为参数创建 Alloca 并 store
  //    同时注册到符号表
  g_NamedValues.clear();

  unsigned idx = 0;
  for (auto &arg : func->args()) {
    // 创建 Alloca
    llvm::AllocaInst *alloca = CreateEntryBlockAlloca(func, m_Proto->getParams()[idx]);
    // Store 初始值
    g_Builder->CreateStore(&arg, alloca);
    // 注册到符号表
    g_NamedValues[m_Proto->getParams()[idx]] = alloca;
    ++idx;
  }

  // 4. 生成函数体 IR
  llvm::Value *bodyVal = m_Body->codegen();
  if (!bodyVal) {
    // 函数体生成失败，删除已创建的函数
    func->eraseFromParent();
    return nullptr;
  }

  // 5. 创建返回值指令
  g_Builder->CreateRet(bodyVal);

  // 6. 验证函数
  llvm::verifyFunction(*func);

  // 7. 记录函数到已知函数集合（供跨模块解析和解析器使用）
  g_KnownFunctions.insert(m_Proto->getName());

  // 8. 优化函数
  // （优化在 HandleDefinition 中统一执行）

  return func;
}
