# Mesa

Mesa 是一门以乌尔都语书写关键字、字面量和界面用词的通用编程语言，源文件扩展名是
`.mesa`。它既支持变量、分支、循环、函数和文本文件读写，也提供工作表：单元格保存
公式，公式按引用关系惰性求值并缓存，循环引用、反向区间和除零都有明确报错。

解释器、终端界面和 macOS 原生窗口都用 C11 编写。程序直接调用 libc、POSIX 接口和
系统 AppKit，不依赖网页运行时、其他语言的解释器或外部资源文件。终端界面与原生窗口
调用同一个语言核心，不另起解释器进程。

![Mesa 原生 macOS 窗口](界面/界面预览.png)

## 目录

```text
.
├── README.md                    项目入口
├── LICENSE                      MIT 许可证
├── build.sh                     从 C11 源码重新构建两个程序
├── test.sh                      完整回归测试
├── 文档/
│   ├── 入门教程.md              从第一个单元格到函数和工作表
│   ├── 语法规则.md              完整语法、运行时语义与错误规则
│   ├── 使用指南.md              命令行、终端界面、原生应用、接口与边界
│   └── 实现说明.md              源码结构和实现方式
├── 解释器/
│   ├── README.md
│   ├── 可执行程序/
│   │   └── mesa                 命令行解释器，同时提供终端界面
│   └── 源代码/
│       ├── mesa.h               公共 C API 与数据类型
│       ├── lang.c               词法、语法、校验、求值、错误与文件读写
│       ├── main.c               子命令分派
│       ├── server.c             本机 HTTP /api/* 接口
│       └── examples_data.c      界面内嵌的四个示例
├── 界面/
│   ├── README.md
│   ├── 界面预览.png             原生窗口运行截图
│   ├── 源代码/
│   │   ├── tui.c                终端界面：布局、画布、交互
│   │   └── gui_macos.c          macOS 原生窗口，纯 C 调用 AppKit
│   └── macOS原生应用/
│       └── Mesa.app             可直接双击运行的应用包
├── 示例/
│   ├── README.md
│   ├── budget.mesa              预算表
│   ├── grades.mesa              成绩表
│   ├── chain.mesa               公式依赖链
│   ├── cycle.mesa               循环引用，用于观察错误
│   ├── program.mesa             过程式程序
│   └── numbers.txt              供 program.mesa 读取的文本
└── 测试/
    ├── README.md
    └── gui_selftest.c           原生窗口接线自测
```

项目没有专用浏览器软件，因此没有保留“浏览器”分类。`界面/` 中是对应的终端交互界面
和原生编辑运行窗口，它们不具备网页浏览器的功能。

## 运行

以下命令都在项目根目录执行。`示例/program.mesa` 会按相对路径读取
`示例/numbers.txt`，从其他目录运行时请先切换到根目录。

```bash
# 执行一个 Mesa 源文件
./解释器/可执行程序/mesa run 示例/budget.mesa

# 直接执行一段源码
./解释器/可执行程序/mesa eval 'A1 = 6
A2 = 7
A3 = A1 * A2
دکھائیں A3'

# 打开终端界面
./解释器/可执行程序/mesa ui

# 输出一帧无 ANSI 转义的终端界面，适合查看或保存
./解释器/可执行程序/mesa ui --dump --width 90 --height 28

# 打开原生 macOS 窗口（也可以双击应用包）
open 界面/macOS原生应用/Mesa.app
```

`示例/program.mesa` 展示变量、循环、递归和文件读取；`budget.mesa`、`grades.mesa`、
`chain.mesa` 展示工作表公式；`cycle.mesa` 会按设计以循环引用错误结束，适合用来观察
错误格式。各示例的输出见 [示例/README.md](示例/README.md)。

## 文档

- [入门教程](文档/入门教程.md)：按课程顺序学习，包含可以立即运行的代码和练习。
- [语法规则](文档/语法规则.md)：完整的词法、语法、优先级、作用域、单元格求值、
  内建函数与错误规则，可作为查错和实现参考。
- [使用指南](文档/使用指南.md)：命令行参数、终端交互命令、原生窗口、HTTP 接口、
  构建方式和当前实现边界。
- [实现说明](文档/实现说明.md)：各 C 源文件的职责、核心数据结构和执行流程。
- [解释器](解释器/README.md)、[界面](界面/README.md)、[示例](示例/README.md)、
  [测试](测试/README.md)：对应目录的单独说明。

## 构建与测试

重新构建需要 macOS、clang 和 Command Line Tools。源码中只有 C11 和头文件；构建脚本
和测试脚本是开发工具，不参与程序运行，应用包内也没有启动脚本。

```bash
./build.sh
./test.sh
```

`build.sh` 以 `-std=c11 -Wall -Wextra -Wpedantic -Werror` 编译出
`解释器/可执行程序/mesa` 和 `界面/macOS原生应用/Mesa.app/Contents/MacOS/Mesa`。
`test.sh` 会重新构建软件，并检查语言语义、示例、终端界面、HTTP 接口和原生应用接线。

## 平台与实现边界

- 终端程序面向 macOS，使用 POSIX socket 与 pthread；当前可执行文件是 arm64 Mach-O。
- 原生 `Mesa.app` 使用 macOS 自带的 AppKit，只支持 macOS。
- 工作表只有一张，固定为 A–H 列、1–99 行；没有多表、排序、格式化和持久化。
- 语言没有数组、结构体、闭包、类、模块、异常或逻辑运算符；表达式不能跨行书写。
- 源码使用 UTF-8。字符串和路径中的 NUL 字节不受支持；文件 IO 没有逐行或二进制模式。

完整说明见 [使用指南](文档/使用指南.md) 的“已知边界”一节。

## 许可证

本项目采用 MIT License，完整条款见 [LICENSE](LICENSE)。
