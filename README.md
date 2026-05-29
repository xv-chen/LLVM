# Kaleidoscope 编译器

基于 LLVM 21 实现的 Kaleidoscope 语言编译器，覆盖从源码到机器码的完整编译链路。

## 快速开始

项目位于 `C:/kaleidoscope/`，直接运行编译好的可执行文件：

```bash
C:\kaleidoscope\build\Kaleidoscope.exe
```

看到 `ready>` 提示符后输入代码，按 `Ctrl+Z` + 回车退出。

### 示例

```kaleidoscope
# 算术运算
3 + 4 * 5;

# 函数定义
def square(x) x * x;
square(6);

# if-else 条件
def fib(x) if x < 3 then 1 else fib(x-1) + fib(x-2);
fib(15);

# for 循环 + 变量累加
def sumTo(n) var s = 0 in for i = 1, i < n, 1 in s = s + i;
sumTo(100);

# 嵌套作用域
var a = 5 in var b = 10 in a + b;

# 外部函数调用
extern sin(x);
sin(3.14159 / 2);
```

## 项目架构

```
Kaleidoscope.exe
 │
 ├── KaleidoscopeLexer      词法分析: 字符流 → Token 流
 │     getNextToken()       识别关键字/标识符/数字/运算符
 │
 ├── KaleidoscopeParser     语法分析: Token 流 → AST
 │     递归下降 + Pratt       if/for/var/函数定义/函数调用
 │
 ├── KaleidoscopeSemantics  语义分析: AST 正确性检查
 │     SymbolTable           变量声明/重复声明/作用域管理
 │
 ├── KaleidoscopeCodeGen    代码生成: AST → LLVM IR
 │     IRBuilder             Alloca/Load/Store/PHI/Call
 │
 ├── KaleidoscopeOptimizer  Pass 优化: IR 优化
 │     InstCombine/DCE/GVN   常量折叠/死代码消除/公共子表达式消除
 │
 └── main → LLJIT           即时编译: IR → 机器码 → 执行
       ORCv2                 跨模块符号链接/进程符号注册
```

## 完整数据流

```
源码 ──→ 词法分析 ──→ Token流 ──→ 语法分析 ──→ AST ──→ 语义分析 ──→ 合法AST ──→ IR生成 ──→ LLVM IR ──→ Pass优化 ──→ 优化IR ──→ JIT编译 ──→ 机器码 ──→ 执行结果
```

## 语言参考

### 字面量
```
42           # 整数
3.14         # 浮点数
```

### 运算符（优先级从低到高）
| 运算符 | 优先级 | 说明 |
|--------|--------|------|
| `=` | 2 | 赋值 |
| `<` | 10 | 比较 |
| `+` `-` | 20 | 加减 |
| `*` `/` | 40 | 乘除 |

### 表达式
```kaleidoscope
# 条件
if condition then a else b

# 循环: for 变量 = 起始值, 终止条件, 步长 in 循环体
for i = 1, i < 10, 1 in i

# 变量声明: var 变量名 = 初始值 in 表达式
var x = 42 in x * 2

# 函数定义: def 函数名(参数列表) 函数体
def square(x) x * x

# 外部声明: extern 函数名(参数列表)
extern sin(x)
```

### 语义约束
- 变量必须先通过 `var` 声明再使用
- 函数参数名不能重复
- 赋值操作的左值必须是已声明变量
- 所有值类型统一为 double

## 构建说明

需要 LLVM 21 + MSVC 2022 + Ninja：

```bash
cd C:\kaleidoscope\build
build_ci.bat
```
# LLVM
