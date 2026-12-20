# Student-Nightmare（学生噩梦）

一款 Windows 图形化**学生练习程序**，界面与交互均为中文。它面向学生提供数学口算练习：闯关模式、限时测试、自动生成作业，并通过积分和等级系统记录练习进度；同时提供表达式计算器等辅助功能。程序完全离线运行，不联网、不收集任何数据。

界面由 HTML/CSS 构建、通过 WebView2 承载，视觉现代；**所有功能逻辑（出题、判分、积分、等级、计算器、彩蛋、作业生成）均由 C++ 实现**，Web 层只负责渲染界面与转发用户操作。

> 项目原名 `Student-NightmarePreview`，源码由 Francis442024 编写，以 GPL-3.0 协议开源。

## 功能特性

主界面是 3×2 的六个卡片按钮，鼠标悬停会高亮边框（颜色取自 Windows 系统强调色），单击进入对应模块，按 `Esc` 可返回主界面。

| 模块 | 说明 |
| --- | --- |
| **大闯关** | 根据当前积分动态出题，键盘输入数字、按回车提交（也可点击「提交」按钮）。答对 +5 分，答错 -8 分，结果用绿/红反馈。 |
| **做作业** | 通过选项卡自定义题目数量（1–500）、题目类型（加/减/乘/除可多选）和难度（数字范围 1–10 至 1–200），由 C++ 按设置出题后写入 `resources/HomeWork.txt` 并尝试用系统默认程序打开。 |
| **测试** | 限时完成 50 道题，结束后显示正确数、错误数和用时（分钟）。 |
| **人工智能** | 简单的四则运算表达式计算器，同时内置几个文字彩蛋（输入 `Francis`、`Esc` 等）。沿用原作者对该模块的称呼「人工智能」。 |
| **游戏** | 占位模块，尚未实现完整玩法。 |
| **设置** | 包含五个子页面：关于、个性化、更新、帮助、鸣谢。 |

**等级系统**：由累计积分决定题目难度，积分 <50 为 Lv1（加法），<100 为 Lv2（加减法），<200 为 Lv3（加减乘除）；Lv4/Lv5 对应更高分段。

**积分保存**：积分用 64 位高精度整数存储与运算，避免累计加减分时的整数溢出。每次变动后立即写入项目根目录的加密二进制存档 `score.dat`（固定 24 字节：文件标识 + 版本 + 经硬编码密钥混淆的高/低半字 + 64 位 FNV-1a 校验和）。直接改字节或用记事本编辑都会破坏校验，被识别为篡改后回退到 0 分。下次启动自动恢复积分、等级与题目难度；日志仍每次启动覆盖，两者互不影响。旧版明文 `score.txt` 会在首次升级时自动迁移为加密格式。

**个性化**：可切换 dark / light / green / blue 多套主题，并可跟随系统明暗主题（读取 Windows 的 `AppsUseLightTheme` 注册表项）。

**其他**：设置中的"更新"会打开作者官网；"帮助"打开 `Helps.docx`；"鸣谢"播放 `Thanks.mp4`；"关于"显示版本信息。

## 运行

**本仓库只包含源码，不含编译好的程序与运行库**（exe、DLL 均不入库）。有两种方式获得可运行程序：

1. **从源码构建**：按下方"从源码构建"用 MinGW64 编译，并把 `WebView2Loader.dll`、`libgcc_s_seh-1.dll`、`libstdc++-6.dll` 与 `ui/`、`resources/`、`logs/` 放到 exe 同目录。
2. **使用分发包**：`web-dist/` 是完整分发包（exe + 全部依赖与资源），可直接整体拷贝分发——该目录按约定不入库，请从构建产物或发布页获取。

程序入口为 `Student-Nightmare.exe`，双击即可启动；`ui/`、`resources/`、`logs/` 位于同目录。

- **依赖**：需要系统已安装 **Microsoft Edge WebView2 Runtime**（Win10/11 通常自带；若无，需从微软官网安装 Evergreen Runtime）。
- 打开网页、帮助文档和鸣谢视频使用系统 Shell 关联程序，不会弹出临时命令行窗口。

## 架构

项目只保留 WebView 一版界面，源码组织如下：

- `src/webview_main.cpp`：C++ 宿主，承载 WebView2 控件、消息桥，**并实现全部游戏业务逻辑与状态**（出题、判分、积分增减、等级判定、表达式计算、文字彩蛋、作业生成、日志、ShellExecute）。
- `ui/index.html`、`ui/style.css`、`ui/app.js`：纯界面层。卡片式布局、毛玻璃质感、渐变背景与多套主题，支持响应式显示。`app.js` 只把用户点击/输入以消息形式发给 C++，再接收 C++ 下发的渲染指令更新 DOM，不含任何游戏规则。

运行时由 C++ 将 CSS 与 JS 内联注入页面，避免本地文件路径与编码问题。宿主通过 `LoadLibrary` + `GetProcAddress` 动态加载 WebView2 Loader，因此不依赖 MSVC 的 `.lib`。

**资源路径**：exe 位于主文件夹时，程序从同目录查找 `ui/`、`resources/`、`logs/`；若 exe 放在 `bin/` 子目录，则自动从上一级目录查找。两种布局都支持，因此 `web-dist/` 分发包只需整体拷贝即可。

### 从源码构建

需要 MinGW64 的 `g++`，以及 WebView2 SDK 中的 `WebView2.h` 头文件。

```bash
g++ -std=c++17 -O2 -mwindows -I<WebView2 SDK 头文件目录> src/webview_main.cpp \
    -o Student-Nightmare.exe \
    -luser32 -lole32 -loleaut32 -luuid -lshell32 -ladvapi32 -ldwmapi
```

其中 `-mwindows` 用于构建无控制台的 GUI 子系统程序（调试输出改由 `logs/log.txt` 承接）。`WebView2Loader.dll`、`libgcc_s_seh-1.dll`、`libstdc++-6.dll` 需与 exe 同在主文件夹，`ui/`、`resources/` 也保留在主文件夹。

## 日志

程序为 Windows GUI 应用，**不显示调试控制台窗口**。所有原本输出到控制台的调试信息（包括启动时的横幅彩蛋、主题检测结果、运行提示、错误信息，以及退出时的诗句彩蛋）都会写入主文件夹的 `logs/log.txt`：

- 每次启动都会**覆盖**上一次的日志，文件中的内容始终对应最近一次运行。
- 日志采用 UTF-8 编码（带 BOM），可用 Windows 记事本直接打开查看中文。
- `logs/` 目录在首次启动时自动创建。

## 项目结构

```
.
├── README.md                      # 项目说明
├── LICENSE.txt                    # GPL-3.0 许可证
├── src/
│   └── webview_main.cpp           # C++ 宿主：全部业务逻辑 + WebView2 消息桥
├── ui/                            # 界面层：index.html / style.css / app.js（纯视图）
├── resources/
│   ├── Helps.docx                 # 帮助文档
│   ├── HomeWork.txt               # "做作业"模块生成的示例作业
│   └── Thanks.mp4                 # 鸣谢视频
├── media/                         # 视频制作工程与素材（AxR-Daydream.m4a、*.miora）
├── logs/log.txt                   # 运行日志（每次启动覆盖，含调试输出与彩蛋，自动生成）
├── score.dat                      # 加密积分存档（24 字节二进制，跨会话保留，不入库）
├── .build/                        # 构建与调试产物（不入库）
└── web-dist/                      # 完整分发包（exe + 依赖 + 资源，不入库）

# 以下为编译/运行产物，均不入库：
#   Student-Nightmare.exe、WebView2Loader.dll、libgcc_s_seh-1.dll、libstdc++-6.dll
```

## 已知问题与限制

- 程序仅支持 Windows，且依赖 WebView2 Runtime。
- "游戏"模块尚未实现，属于开发中的占位功能。
- 中文输入在部分输入法下可能异常，建议在"人工智能"模块使用英文输入法。
- 完全离线，官网与更新链接指向 GitHub Pages，部分地区可能无法访问。

## 作者与许可

- 作者：Francis442024
- 官网：<https://francis442024.github.io/Francis_442024.github.io/>
- 邮箱：Francis.442024@gmail.com
- 许可证：[GPL-3.0](LICENSE.txt)（详见 `LICENSE.txt`）
