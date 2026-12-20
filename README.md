# Student-Nightmare（学生噩梦）

一款基于 SDL2 开发的 Windows 图形化**学生练习程序**，界面与交互均为中文。它面向学生提供数学口算练习：闯关模式、限时测试、自动生成作业，并通过积分和等级系统记录练习进度；同时提供主题个性化、表达式计算器等辅助功能。程序完全离线运行，不联网、不收集任何数据。

> 项目原名 `Student-NightmarePreview`，源码由 Francis442024 编写，以 GPL-3.0 协议开源。

## 功能特性

主界面是 3×2 的六个按钮，鼠标悬停会高亮边框（颜色取自 Windows 系统强调色），单击进入对应模块，按 `Esc` 可返回主界面。

| 模块 | 说明 |
| --- | --- |
| **大闯关** | 根据当前积分动态出题，键盘输入数字、按空格提交。答对 +5 分，答错 -8 分，结果用绿/红边框反馈。 |
| **做作业** | 按当前等级一次性生成 100 道算术题，写入当前目录的 `HomeWork.txt` 并尝试用系统默认程序打开。 |
| **测试** | 限时完成 50 道题，结束后显示正确数、错误数和用时（分钟）。 |
| **智能** | 简单的四则运算表达式计算器，同时内置几个文字彩蛋（输入 `Francis`、`Esc` 等）。 |
| **游戏** | 占位模块，当前仅绘制一个方块后跳转到设置页，尚未实现完整玩法。 |
| **设置** | 包含五个子页面：关于、个性化、更新、帮助、鸣谢。 |

**等级系统**：由累计积分决定题目难度，积分 <50 为 Lv1（加法），<100 为 Lv2（加减法），<200 为 Lv3（加减乘除）；Lv4/Lv5 对应更高分段。

**个性化**：可选择 Dark / Light / DarkGreen / LightBlue 四种主题，并用滑块调整主界面按钮大小（50%–200%）与动画速度（50%–200%）。程序启动时会读取 Windows 的 `AppsUseLightTheme` 注册表项，自动匹配系统明暗主题。

**其他**：设置中的"更新"会打开作者官网；"帮助"打开 `Helps.docx`；"鸣谢"播放 `Thanks.mp4`；"关于"显示 `Version Page.png`。

## 日志

程序为 Windows GUI 应用，**不显示调试控制台窗口**。所有原本输出到控制台的调试信息（包括启动时的横幅彩蛋、主题检测结果、运行提示、错误信息，以及退出时的诗句彩蛋）都会写入 exe 同目录下的 `logs/log.txt`：

- 每次启动都会**覆盖**上一次的日志，文件中的内容始终对应最近一次运行。
- 日志采用系统 ANSI（GBK）编码，可用 Windows 记事本直接打开查看中文。
- `logs/` 目录在首次启动时自动创建。打开网页、帮助文档和鸣谢视频使用系统 Shell 关联程序，不会弹出临时命令行窗口。

## 运行环境

- **操作系统**：Windows 10 及以上（使用了注册表 `RegGetValue`、`Dwmapi` 等 Windows 专有 API）。
- **字体**：需安装微软雅黑（`msyh.ttc`），否则中文无法正常显示。
- **运行库**：exe 需与下列 DLL 放在同一目录——`SDL2.dll`、`SDL2_image.dll`、`SDL2_ttf.dll`，以及 MinGW 构建所需的 `libgcc_s_seh-1.dll`、`libstdc++-6.dll`。仓库的 `dist/` 目录已备齐全部运行依赖，可直接运行。

直接双击 `dist/Student-Nightmare.exe` 即可启动。首次运行会尝试在 `D:\` 根目录写入标记文件 `NoFirst.sn`；若本机没有 D 盘，相关提示会记录在 `logs/log.txt` 中，程序仍可正常使用。

## 从源码构建

### 依赖库

- SDL2 2.32.10
- SDL2_image 2.8.8
- SDL2_ttf 2.24.0

以上库均需下载 **MinGW 版本**的开发包（含 `include/SDL2` 头文件与 `lib/*.dll.a` 导入库）。

### MinGW / g++（本项目实测可用）

```bash
g++ -std=c++20 -O2 -mwindows -I<SDL2头文件目录> main.cpp \
    -o Student-Nightmare.exe \
    -L<SDL2导入库目录> \
    -lmingw32 -lSDL2main -lSDL2 -lSDL2_image -lSDL2_ttf \
    -ldwmapi -ladvapi32 -lshell32
```

其中 `-mwindows` 用于构建无控制台的 GUI 子系统程序（调试输出改由 `logs/log.txt` 承接），`-lshell32` 用于 ShellExecute 打开外部文件/网址。

编译后把上述 DLL 与 `*.png`、`*.bmp`、`msyh.ttc`、`Helps.docx`、`Thanks.mp4` 等资源放到 exe 同目录即可运行。

### Visual Studio 2022（原工程配置）

仓库中的 `.sln` / `.vcxproj` 使用 v143 工具集、C++20 标准，原配置中 SDL2 的 include/lib 路径指向 `D:\SYSTEM\SDL\...`。在 VS 中打开工程后，请按本机实际路径修改 `Student-NightmarePreview.vcxproj` 中的包含目录与库目录，并确保链接 `SDL2.lib`、`SDL2_ttf.lib`、`SDL2_image.lib`。

## 项目结构

```
.
├── main.cpp                       # 主程序：界面、事件循环与各功能模块
├── TTF_NB.h                       # 工具库：文字/图片绘制、过渡动画、主题色、日志初始化、ShellExecute 等
├── logs/log.txt                   # 运行日志（每次启动覆盖，含调试输出与彩蛋，自动生成）
├── Student-NightmarePreview.sln   # Visual Studio 解决方案
├── Student-NightmarePreview.vcxproj
├── HomeWork.txt                   # "做作业"模块生成的示例作业
├── Helps.docx                     # 帮助文档
├── LICENSE.txt                    # GPL-3.0 许可证
├── *.png / look.bmp               # 界面图片与主题缩略图
├── msyh.ttc                       # 微软雅黑字体
├── Thanks.mp4                     # 鸣谢视频
└── dist/                          # 已编译 exe 及全部运行依赖
```

## 已知问题与限制

- 程序仅支持 Windows；首次运行依赖 D 盘写入标记文件。
- "游戏"模块尚未实现，属于开发中的占位功能。
- `Lv()` 函数在积分达到 1000 及以上时缺少返回值，属于上游代码遗留问题。
- 中文输入在部分输入法下可能异常，建议在"智能"模块使用英文输入法。
- 完全离线，官网与更新链接指向 GitHub Pages，部分地区可能无法访问。

## 作者与许可

- 作者：Francis442024
- 官网：<https://francis442024.github.io/Francis_442024.github.io/>
- 邮箱：Francis.442024@gmail.com
- 许可证：[GPL-3.0](LICENSE.txt)（详见 `LICENSE.txt`）
