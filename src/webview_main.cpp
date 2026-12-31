// Student-Nightmare-Neo — WebView2 版宿主程序
// Copyright(c) 2026 Francis442024. Licensed under GNU GPL v3.0
//
// 架构约定：所有功能逻辑（等级、出题、判分、积分、计算器、彩蛋、作业）都由本
// C++ 文件实现；WebView 仅作为界面层，app.js 只负责渲染与转发用户操作。

#include <windows.h>
#include <WebView2.h>
#include <dwmapi.h>
#include <winhttp.h>
#include <shellapi.h>
#include <commdlg.h>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <ctime>
#include <chrono>
#include <cstdint>
#include <climits>
#include <cmath>
#include <numeric>
#include <mutex>
#include <set>

namespace fs = std::filesystem;

// ---------- 动态加载 WebView2 Loader（避免依赖 MSVC 的 .lib） ----------
typedef HRESULT(__stdcall* FnCreateEnv)(
    PCWSTR, PCWSTR, PCWSTR,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
typedef HRESULT(__stdcall* FnGetVersion)(PCWSTR, LPWSTR*);

static FnCreateEnv g_createEnv = nullptr;

// ---------- 全局 ----------
static HWND g_hwnd = nullptr;
static ICoreWebView2Controller* g_controller = nullptr;
static ICoreWebView2* g_webview = nullptr;

// ---------- Electron 引擎模式（--engine）----------
// Electron 外壳以子进程方式启动本程序并附加 --engine：不创建 WebView2，改为
//   前端 → Electron → 本进程 stdin（每行一条 JSON 消息，交 UI 线程 HandleMessage）
//   本进程 stdout（每行一条渲染指令 JSON）→ Electron → 前端 window.__render
// 出题、判分、积分、存档、定时器等全部业务逻辑与 WebView2 版共用同一份代码。
static bool g_engine = false;
static HWND g_ownerHwnd = nullptr;   // 另存为对话框的所有者窗口（Electron 主窗口）
static std::string g_rootOverride;   // 引擎模式：用户数据根目录（data.dat / game_saves / logs）
static std::string g_resOverride;    // 引擎模式：由外壳传入的根目录，用于定位 resources/ 与 ui/
#define WM_ENGINE_INPUT (WM_APP + 23)
// 上次下发给前端的系统主题（"light"/"dark"），用于检测系统主题变化并去重
static std::string g_lastSystemTheme;

// ---------- 工具 ----------
static std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    if (!w.empty() && w.back() == L'\0') w.pop_back(); // 去掉结尾 null，避免拼接时形成内嵌 \0
    return w;
}
static std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], n, nullptr, nullptr);
    if (!s.empty() && s.back() == '\0') s.pop_back();
    return s;
}
static std::string AppDir() {
    wchar_t path[MAX_PATH] = { 0 };
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring p(path);
    size_t pos = p.find_last_of(L"\\/");
    return WideToUtf8(p.substr(0, pos));
}

// ---------- 分类目录解析 ----------
// 默认布局：exe 在主文件夹（项目根目录），ui、resources、logs 为同目录下的分类文件夹。
// 兼容布局：exe 若放在 bin/ 子目录，则自动从上一级（项目根目录）查找这些文件夹。
static std::string RootDir() {
    if (!g_rootOverride.empty()) return g_rootOverride; // Electron 引擎模式：数据目录由外壳指定
    std::string exe = AppDir();
    size_t pos = exe.find_last_of("\\/");
    if (pos == std::string::npos) return exe;
    std::string folder = exe.substr(pos + 1);
    std::transform(folder.begin(), folder.end(), folder.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    if (folder == "bin") return exe.substr(0, pos);
    return exe;
}
static std::string DataDir(const std::string& sub) {
    // Electron 引擎模式：资源目录由外壳指定，其余（logs 等）仍落在数据目录
    if (!g_resOverride.empty() && (sub == "resources" || sub == "ui")) return g_resOverride + "/" + sub;
    std::string flat = AppDir() + "/" + sub;
    std::string classified = RootDir() + "/" + sub;
    std::error_code ec;
    if (fs::exists(fs::path(Utf8ToWide(flat)), ec)) return flat;
    if (fs::exists(fs::path(Utf8ToWide(classified)), ec)) return classified;
    return classified; // 默认在项目根目录下创建分类目录
}
static void EnsureDir(const std::string& dir) {
    std::error_code ec;
    fs::create_directories(fs::path(Utf8ToWide(dir)), ec);
}

static std::string JsonEscape(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: out += c;
        }
    }
    return out;
}

// ---------- 日志（覆盖模式，UTF-8 BOM） ----------
static void Log(const std::string& line) {
    std::ofstream f(fs::path(Utf8ToWide(DataDir("logs") + "/log.txt")), std::ios::app | std::ios::binary);
    if (f) f << line << "\n";
}
static void InitLog() {
    std::string dir = DataDir("logs");
    EnsureDir(dir);
    std::ofstream f(fs::path(Utf8ToWide(dir + "/log.txt")), std::ios::trunc | std::ios::binary);
    if (f) {
        f.write("\xEF\xBB\xBF", 3); // UTF-8 BOM，记事本可直接显示中文
        f << "##########################################\n";
        f << "#                                        #\n";
        f << "#      该副本不是正版，内部测试版本      #\n";
        f << "#                                        #\n";
        f << "##########################################\n";
        f << "Student-Nightmare-Neo WebView Edition 启动\n";
        Log("Dark");
        Log("Light");
        Log("新用户！");
        Log("Theme color: #000000");
    }
}

// ---------- 系统主题 ----------
static std::string SystemTheme() {
    HKEY hKey = nullptr;
    DWORD value = 1, size = sizeof(DWORD);
    if (RegOpenKeyExA(HKEY_CURRENT_USER,
        "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        RegGetValueA(hKey, nullptr, "AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size);
        RegCloseKey(hKey);
    }
    return value == 0 ? "dark" : "light";
}
static std::string AccentHex() {
    DWORD c = 0; BOOL opaque = FALSE;
    if (SUCCEEDED(DwmGetColorizationColor(&c, &opaque))) {
        int r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
        char buf[16];
        snprintf(buf, sizeof(buf), "#%02X%02X%02X", r, g, b);
        return buf;
    }
    return "#6ea8fe";
}

// =====================================================================
//  以下为全部业务逻辑（从原 SDL 版 main.cpp / TTF_NB.h 原样移植到 C++）
// =====================================================================

// 渲染指令前置声明（定义在下方，业务逻辑会调用）
static void RenderPage(const std::string& page);
static void RenderToast(const std::string& text);
static void RenderSmart(const std::string& text);
static void Render(const std::string& json);
static void EngineEmit(const std::string& json);
static void RenderGame24Meta();
static void RenderMoleMeta();
static void RenderSnakeMeta();
static void SnakeClearResume();
static void FsClearResume();

// 等级：由大闯关累计正确题数决定（与积分解耦），升级阈值沿用原积分阈值，与原程序 Lv() 一致
static std::string Lv(int64_t correctCount) {
    if (correctCount < 50) return "Lv1";
    if (correctCount < 100) return "Lv2";
    if (correctCount < 200) return "Lv3";
    if (correctCount < 500) return "Lv4";
    return "Lv5";
}
static std::string LevelName(const std::string& level) {
    if (level == "Lv1") return "加法";
    if (level == "Lv2") return "加减法";
    if (level == "Lv3") return "加减乘除";
    if (level == "Lv4") return "进阶";
    return "大师";
}
// 等级进度：当前等级区间内的完成百分比 + 文字提示，供主页/大闯关进度条显示
static void LevelProgress(int64_t correct, int& percent, std::string& tip) {
    static const int64_t thresholds[] = { 0, 50, 100, 200, 500 };
    static const char* names[] = { "Lv1", "Lv2", "Lv3", "Lv4", "Lv5" };
    int idx = 0;
    for (int i = 4; i >= 0; --i) if (correct >= thresholds[i]) { idx = i; break; }
    if (idx >= 4) { percent = 100; tip = "大闯关正确 " + std::to_string(correct) + " 题 · 已达最高等级 Lv5"; return; }
    int64_t lo = thresholds[idx], hi = thresholds[idx + 1];
    percent = (int)((correct - lo) * 100 / (hi - lo));
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    tip = "大闯关正确 " + std::to_string(correct) + " 题 · 距 " + names[idx + 1] +
          " 还差 " + std::to_string(hi - correct) + " 题";
}

// 随机函数 someTime()：生成 0..finally-1 的数。
// 原实现把系统时间各字段相乘（wDay*wHour*wYear*wMinute*wMilliseconds 必然超出 int），
// 溢出成负数后会进入重试循环；而循环内从不重新取时间、跳出条件 get>0 永远为假，
// 导致出题时永久卡死。入口已用 srand(time(nullptr)) 按时间播种，这里直接用 rand()
// 取模，保留「按时间 + 随机取值」语义，同时杜绝整数溢出与死循环。
static int SomeTime(int finally) {
    if (finally <= 1) return 0;
    return rand() % finally;
}

struct Question {
    int one = 0, two = 0;
    double da = 0;          // 答案用双精度，允许有限小数结果（如 1÷2=0.5）
    char symbol = '+';
};

// ---------- 题目可解性校验 ----------
// 所有模块（大闯关 / 测试 / 作业）生成的题目都必须通过本校验：
//   1. 除法的除数不能为 0；
//   2. 除法结果必须是有限小数：分数化简后分母的质因数只能含 2 和 5，
//      否则就是无限循环小数（如 1÷3）——判分无法精确比对，视为不可解；
//   3. 减法结果不能为负；
//   4. 运算结果与记录的答案一致。
// 校验在出题后立即执行，不合格就重新生成，避免展示不可解的题。
static bool IsFiniteDecimal(int numer, int denom) {
    if (denom == 0) return false;
    int g = std::gcd(std::abs(numer), std::abs(denom));
    int d = std::abs(denom) / g;          // 约分后的分母
    while (d % 2 == 0) d /= 2;            // 去掉所有质因子 2
    while (d % 5 == 0) d /= 5;            // 去掉所有质因子 5
    return d == 1;                        // 只剩 1 → 可表示为有限小数
}
static bool IsQuestionSolvable(const Question& q) {
    if (q.symbol == '/') {
        if (q.two == 0) return false;                        // 除数不能为 0
        if (!IsFiniteDecimal(q.one, q.two)) return false;    // 不能是无限循环小数
    }
    if (q.symbol == '-' && q.one < q.two) return false;      // 结果不出现负数

    double expect = 0;
    if      (q.symbol == '+') expect = (double)q.one + q.two;
    else if (q.symbol == '-') expect = (double)q.one - q.two;
    else if (q.symbol == '*') expect = (double)q.one * q.two;
    else if (q.symbol == '/') expect = (double)q.one / q.two;
    else return false;                                       // 未知运算符

    return std::fabs(expect - q.da) < 1e-6;                  // 答案须与操作数一致
}
// 浮点答案比对（容差），供判分使用
static bool AnswerEqual(double a, double b) { return std::fabs(a - b) < 1e-6; }
// 数字格式化：整数不带小数点，小数去掉末尾多余的 0
static std::string FormatNumber(double v) {
    if (std::fabs(v - std::round(v)) < 1e-9) return std::to_string((long long)std::round(v));
    char buf[64];
    snprintf(buf, sizeof(buf), "%.10g", v);
    return buf;
}

// 等级允许的题型集合，与 LevelName 一一对应：
//   Lv1 加法 → +；Lv2 加减法 → + -；Lv3/Lv4/Lv5 四则混合/进阶/大师 → + - * /
// 大闯关与测试出题只允许使用本集合内的运算符，杜绝越级题型。
static std::string LevelOperators(const std::string& level) {
    if (level == "Lv1") return "+";
    if (level == "Lv2") return "+-";
    return "+-*/";
}

// 兜底题：保证一定可解，且题型与当前等级一致（避免极端情况下冒出与等级不符的题）
static Question SafeQuestion(const std::string& level) {
    Question q;
    if (level == "Lv1") {
        q.symbol = '+'; q.one = 2; q.two = 3; q.da = 5;
    } else if (level == "Lv2") {
        q.symbol = '-'; q.one = 3; q.two = 2; q.da = 1;
    } else {
        q.symbol = '*'; q.one = 2; q.two = 3; q.da = 6;
    }
    return q;
}

// 原始出题逻辑：与原程序大闯关 / 测试 / 作业三处一致（不含校验）
static Question MakeQuestionRaw(const std::string& level) {
    Question q;
    if (level == "Lv1") {
        q.one = SomeTime(50);
        q.two = SomeTime(50);
        q.da = q.one + q.two;
        q.symbol = '+';
    } else if (level == "Lv2") {
        int less = SomeTime(200);
        if (less % 2 == 0) {
            q.symbol = '+';
            q.one = SomeTime(100);
            q.two = SomeTime(100);
            q.da = q.one + q.two;
        } else {
            q.symbol = '-';
            q.one = SomeTime(150);
            q.two = SomeTime(100);
            if (q.one < q.two) std::swap(q.one, q.two);
            q.da = q.one - q.two;
        }
    } else {
        // Lv3 / Lv4 / Lv5 沿用原程序 Lv3 的四则混合出题
        int less = SomeTime(200);
        if (less % 4 == 0) {
            q.symbol = '+'; q.one = SomeTime(150); q.two = SomeTime(150); q.da = q.one + q.two;
        } else if (less % 4 == 1) {
            q.symbol = '-'; q.one = SomeTime(200); q.two = SomeTime(100);
            if (q.one < q.two) std::swap(q.one, q.two);
            q.da = q.one - q.two;
        } else if (less % 4 == 2) {
            q.symbol = '*'; q.one = SomeTime(30); q.two = SomeTime(20); q.da = q.one * q.two;
        } else {
            q.symbol = '/'; q.two = SomeTime(50); q.one = q.two * SomeTime(15);
            if (q.two == 0) q.two = 1;
            q.da = (double)q.one / q.two;
        }
    }
    return q;
}
// 出题入口：生成后统一做「题型符合等级」+「可解性」双重校验，不合格重出。
// 题型由 LevelOperators(level) 限定，确保高等级不会混进低等级题型、低等级不会越级出高等级题型。
static Question MakeQuestion(const std::string& level) {
    const std::string allowed = LevelOperators(level);  // 该等级允许的运算符集合
    for (int i = 0; i < 32; ++i) {
        Question q = MakeQuestionRaw(level);
        if (allowed.find(q.symbol) == std::string::npos) continue;  // 题型越级，重出
        if (IsQuestionSolvable(q)) return q;
    }
    Log("警告：大闯关/测试题目连续 32 次未通过题型/可解性校验，使用兜底题");
    return SafeQuestion(level);
}

static std::string SymbolText(char s) {
    if (s == '+') return "+";
    if (s == '-') return "−";
    if (s == '*') return "×";
    if (s == '/') return "÷";
    return std::string(1, s);
}
static std::string QuestionText(const Question& q) {
    return std::to_string(q.one) + " " + SymbolText(q.symbol) + " " + std::to_string(q.two) + " = ?";
}

// 作业专用出题：按指定题型与数据范围生成，操作数落在 [1, max]
// types 为包含 '+' '-' '*' '/' 的字符串；范围与题型由前端选项卡传入
static Question MakeHomeworkQuestionRaw(const std::string& types, int max, bool exact) {
    Question q;
    std::string ops;
    for (char c : std::string("+-*/")) {
        if (types.find(c) != std::string::npos) ops += c;
    }
    if (ops.empty()) ops = "+";

    int m = max < 1 ? 50 : max;
    if (m > 100000) m = 100000;
    char op = ops[(size_t)(rand() % (int)ops.size())];
    int a = 1 + rand() % m;
    int b = 1 + rand() % m;
    q.symbol = op;

    if (op == '+') {
        q.one = a; q.two = b; q.da = a + b;
    } else if (op == '-') {
        q.one = std::max(a, b); q.two = std::min(a, b);
        q.da = q.one - q.two;
    } else if (op == '*') {
        // 乘法限制操作数规模，避免结果过大（int 内安全）
        if (m > 1000) { a = 1 + rand() % 1000; b = 1 + rand() % 1000; }
        q.one = a; q.two = b; q.da = a * b;
    } else if (exact) { // 整除模式：先定商与除数，再乘出被除数；避免 a÷a=1、÷1 这类平凡题
        int quot, maxDiv;
        if (m >= 4) {
            quot = 2 + rand() % (m / 2 - 1);   // 商至少为 2
            maxDiv = m / quot;                 // 保证被除数不超过 m
        } else {
            quot = 1; maxDiv = m;              // 数据范围过小时退化
        }
        q.two = maxDiv >= 2 ? 2 + rand() % (maxDiv - 1) : 1;
        q.one = q.two * quot;                  // 必然整除，且落在数据范围内
        q.da = (double)quot;
    } else { // 默认模式：除数取只含质因子 2、5 的数，结果必为有限小数（含整除）
        static const int denCandidates[] = { 2, 4, 5, 8, 10, 16, 20, 25, 40, 50, 80, 100 };
        std::vector<int> dens;
        for (int d : denCandidates) if (d <= m) dens.push_back(d);
        if (dens.empty()) dens.push_back(1); // 范围过小时退化为除数 1
        q.two = dens[(size_t)(rand() % (int)dens.size())];
        q.one = 1 + rand() % m;              // 被除数落在数据范围内
        q.da = (double)q.one / q.two;        // 有限小数，校验必过
    }
    return q;
}

// 作业出题入口：与闯关/测试共用同一套可解性校验
// exact=true 时除法题全部为整除题
static Question MakeHomeworkQuestion(const std::string& types, int max, bool exact) {
    for (int i = 0; i < 32; ++i) {
        Question q = MakeHomeworkQuestionRaw(types, max, exact);
        if (IsQuestionSolvable(q)) return q;
    }
    Log("警告：作业题目连续 32 次未通过可解性校验，使用兜底题");
    Question q; // 作业题型由用户自选，与等级无关，兜底沿用固定加法
    q.symbol = '+'; q.one = 1; q.two = 1; q.da = 2;
    return q;
}

// ---------- 游戏状态 ----------
static const int SNAKE_W = 20, SNAKE_H = 15; // 经典贪吃蛇棋盘列数/行数
static const int FS_W = 400, FS_H = 300;     // 跟随贪吃蛇自由活动区逻辑尺寸（SVG viewBox）
static const int MOLE_CELLS = 9;             // 口算打地鼠：3×3 地洞
static const int MOLE_TIME_MS = 5000;        // 每题限时 5 秒
static const int MOLE_TICK_MS = 100;         // 100ms 倒计时刷新

// 24点点击合并式牌面：精确有理数（约分后分母恒为正），除法结果直接显示分数
struct G24Tile { int64_t num = 0, den = 1; };
struct G24Snapshot {
    std::vector<G24Tile> tiles;
    int selected = -1;
    std::string op;
};

// 默认系统提示词（面向学生学习辅导，名字为小慧）；保留旧版文本仅用于读档自动升级
static const char* AI_PROMPT_DEFAULT = "你是本学习系统内的 AI 学习助手，名叫小慧，面向学生辅导数学口算、四则运算、应用题与基础学科问题。请用亲切、耐心、简洁清晰的中文分步骤讲解解题思路，先引导独立思考，再给出答案；遇到不确定的内容请如实说明，不编造答案。";
static const char* AI_PROMPT_V3 = "你是本学习系统内的 AI 学习助手，面向学生辅导数学口算、四则运算、应用题与基础学科问题。请用亲切、耐心、简洁清晰的中文分步骤讲解解题思路，先引导独立思考，再给出答案；遇到不确定的内容请如实说明，不编造答案。";
static const char* AI_PROMPT_V2 = "你是本学习系统内的 AI 学习助手，面向学生辅导数学口算、四则运算、应用题与基础学科问题。请用亲切、耐心、简洁清晰的中文分步骤讲解解题思路，先引导独立思考，再给出答案；数学公式用 LaTeX（行内 $...$、块级 $$...$$）书写，重点用 Markdown 标注。遇到不确定的内容请如实说明，不编造答案。";
static const char* AI_PROMPT_LEGACY = "你是一位友善、耐心的AI助手，请用简洁清晰的中文回答问题。";

struct GameState {
    int64_t score = 0; // 高精度积分，避免累计加减分溢出
    int64_t challengeCorrect = 0; // 大闯关累计正确题数（决定等级，只增不减）
    std::string currentPage = "home";
    Question challenge;
    // 测试
    int testLeft = 0, testCorrect = 0, testWrong = 0;
    std::chrono::steady_clock::time_point testStart; // 高精度计时，支持 0.1 秒显示
    bool testTimingStarted = false; // 计时是否已经开始（第一次提交时才启动）
    std::string testLevel = "Lv1"; // 进入测试时锁定的等级，整场出题与等级显示都以它为准
    Question testQ;
    bool testActive = false;
    // 用户设置（与进度一起集中存进 data.dat，重启后恢复）
    std::string theme = "auto";       // auto/light/dark/green/blue
    bool dynBg = false;               // 动态背景开关（打开后光斑随机流动，关闭暂停在当前画面）
    bool liquidGlass = false;         // BetaUI 液态玻璃开关（所有卡片折射+镜面高光）
    int glassStrength = 65;           // 液态玻璃效果强度 0~100
    int hwCount = 100;                // 作业题目数量
    std::string hwTypes = "+-*/";     // 作业题型
    int hwMax = 50;                   // 作业数字范围（难度）
    bool hwExact = false;             // 除法仅出整除题
    bool hwAnswers = true;            // 附带参考答案
    // 人工智能对话：OpenAI 兼容 API 配置（仅本地存档，由前端发起请求）
    std::string aiKey = "";                           // API Key
    std::string aiBase = "https://api.openai.com/v1"; // API Base URL
    std::string aiModel = "gpt-4o-mini";              // 模型名
    std::string aiPrompt = AI_PROMPT_DEFAULT; // 系统提示词
    std::string aiExtra = "";                         // 扩展配置（base64 编码的 Provider/模型 JSON）
    // 24点（增加积分区首发小游戏；记录独立存 game_saves/game24.dat）
    int g24Cards[4] = { 1, 2, 3, 4 };
    int64_t g24Streak = 0;      // 当前连胜
    int64_t g24BestStreak = 0;  // 最高连胜
    int64_t g24Solved = 0;      // 累计解出题数
    bool g24HintUsed = false;   // 本题是否使用过提示（得分减半）
    std::string g24Hint;        // 本题提示（首步运算）
    bool g24Active = false;     // 24点页面是否打开
    std::vector<G24Tile> g24Tiles;        // 当前牌面（合并后数量递减）
    int g24Selected = -1;                 // 已点选的第一张牌下标
    std::string g24Op;                    // 已点选的运算符（+ − × ÷）
    std::vector<G24Snapshot> g24History;  // 撤回栈（保存每步操作前的快照）
    // 贪吃蛇（消耗积分区首发小游戏；1 积分 = 1 秒；记录独立存 game_saves/gamesnake.dat）
    std::vector<std::pair<int, int>> snakeBody; // [0] 为蛇头
    std::pair<int, int> snakeFood = { -1, -1 };
    int snakeDir = 1;           // 0上 1右 2下 3左
    int snakePendingDir = 1;    // 输入缓冲，下一步生效
    int snakeScore = 0;         // 本局游戏内得分（吃到的食物数，不返还积分）
    int snakeStepAcc = 0;       // 步进累计毫秒
    int snakeSecAcc = 0;        // 扣费累计毫秒
    int64_t snakeSpentSec = 0;  // 本局已消耗积分/秒数
    int64_t snakeStartScore = 0;// 本局开局时的积分（用于剩余时间条比例）
    int64_t snakeBestScore = 0; // 历史最高游戏内得分
    int64_t snakeBestLen = 0;   // 历史最长蛇身
    int64_t snakeGames = 0;     // 累计开局数
    bool snakeActive = false;   // 本局进行中（定时器开启）
    bool snakePaused = false;   // 本局暂停中（停表）
    bool snakeOver = false;     // 本局已结算
    std::string snakeOverReason;
    std::string snakeResumeData; // 未死亡残局（序列化后存 game_saves/gamesnake.dat，空表示无残局）
    // 跟随贪吃蛇（消耗积分区第二款；鼠标引导自由移动；1 积分 = 1 秒；残局存 game_saves/gamesnakemouse.dat）
    std::vector<std::pair<double, double>> fsTrail; // 蛇头轨迹（[0] 为蛇头）
    std::vector<std::pair<double, double>> fsBody;  // 按弧长采样的蛇身节点（[0] 为蛇头）
    std::pair<double, double> fsTarget = { FS_W / 2.0, FS_H / 2.0 };
    std::pair<double, double> fsDir = { 1.0, 0.0 }; // 恒定前进方向（单位向量，永不停止）
    bool fsTurningBack = false;    // 越过鼠标后锁定一侧完成半圈掉头（不被鼠标抖动打断）
    double fsTurnAcc = 0.0;        // 本次掉头已累计转角
    int fsTurnSide = 1;            // 掉头旋转侧（+1 / -1，一旦锁定不再改变）
    std::pair<double, double> fsFood = { -1, -1 };
    int fsScore = 0;            // 本局吃到的食物数（不返还积分）
    int fsBodyLen = 4;          // 目标蛇身节点数（初始 4 节，吃到食物后每颗 +1，不设上限）
    int fsAccMs = 0;            // 整秒扣费累加毫秒
    int64_t fsSpentSec = 0;     // 本局已消耗积分/秒数
    int64_t fsStartScore = 0;   // 本局开局积分（时间条比例）
    int64_t fsBestScore = 0;    // 历史最高本局得分
    int64_t fsBestLen = 0;      // 历史最长蛇身
    int64_t fsGames = 0;        // 累计开局数
    bool fsActive = false;
    bool fsPaused = false;
    bool fsOver = false;
    std::string fsOverReason;
    std::string fsResumeData;   // 未结束残局（空表示无残局）
    // 口算打地鼠（增加积分区第二款；每题一次机会，无论对错直接下一题；存档 game_saves/gamewhack.dat）
    Question moleQ;
    std::vector<std::string> moleOptions; // 9 个地洞的候选答案（空串表示没有冒出）
    int moleCorrectCell = -1;
    int moleUpCount = 5;        // 每题冒出的候选数（含 1 个正确答案）
    int moleStreak = 0;         // 当前连胜
    int moleHits = 0;           // 本局打中题数
    int moleLeftMs = MOLE_TIME_MS;
    int moleRound = 0;          // 题号（前端据此识别新题）
    int moleHitCell = -1;       // 最近点击的洞口（-1 表示无）
    bool moleLastOk = false;
    int moleLastReward = 0;
    int64_t moleBestStreak = 0;
    int64_t moleBestHits = 0;
    int64_t moleTotalHits = 0;
    bool moleActive = false;
    bool moleOver = false;
    std::string moleOverReason;
};
static GameState g;

// ---------- 统一用户数据存储 data.dat（加密 + 校验，可扩展）----------
// 所有用户设置与进度集中保存在单个文件 data.dat：积分、大闯关正确题数（等级依据）、
// 界面主题、作业偏好（数量/题型/难度/整除/答案）、人工智能 API 配置（密钥/接口/模型/提示词/扩展配置）。
// 与「每次启动覆盖」的日志分开保存。
// 整数用 64 位高精度存储与运算，避免累计加减时的整数溢出。
// 文件格式（小端）：magic("SNDT") + version + count + 记录×count + 64 位 FNV-1a 校验。
// 每条记录：[key:1][type:1][len:4][payload:len]；int 用高低半字混淆，字符串用按位置派生的流异或。
// 校验覆盖全部记录字节，直接改字节或用记事本编辑都会被识别为篡改并回退到默认值。
// 新增设置只需加一个 key 与读写分支，无需改文件格式。
// 说明：这是防「随意更改」的轻量保护，不是用于对抗逆向工程的强加密。
static const uint32_t SCORE_MAGIC = 0x534E524Bu; // "SNRK" 文件标识
static const uint32_t SCORE_VERSION = 3u; // v3：积分 + 大闯关正确题数（同一存档、同一加密方式）
static const uint32_t SCORE_VERSION_V2 = 2u; // v2：仅积分的旧格式（24 字节）
static const uint32_t SCORE_KEY_A = 0x5A17C3E9u; // 硬编码密钥（混淆用）
static const uint32_t SCORE_KEY_B = 0x1B6D8F23u;
static const uint32_t SCORE_KEY_C = 0x7E4A9D51u;
static const uint32_t SCORE_KEY_D = 0x3F9A2C67u;

static uint32_t RotL32(uint32_t x, unsigned n) { return (x << n) | (x >> (32 - n)); }
static uint32_t RotR32(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

// 单个 32 位半字的可逆混淆：移位 + 异或 + 加法（全程无符号、显式取模）
static uint32_t MixHalf(uint32_t v, uint32_t k) {
    uint32_t x = v ^ k;
    x = RotL32(x, 5);
    x = (x + (k ^ SCORE_KEY_B)) & 0xFFFFFFFFu;
    x ^= SCORE_KEY_C;
    x = RotL32(x, 11);
    return x;
}
static uint32_t UnmixHalf(uint32_t x, uint32_t k) {
    x = RotR32(x, 11);
    x ^= SCORE_KEY_C;
    x = (x - (k ^ SCORE_KEY_B)) & 0xFFFFFFFFu;
    x = RotR32(x, 5);
    return x ^ k;
}
static void EncryptScore(int64_t value, uint32_t& lo, uint32_t& hi) {
    uint64_t u = (uint64_t)value;
    lo = MixHalf((uint32_t)(u & 0xFFFFFFFFull), SCORE_KEY_A);
    hi = MixHalf((uint32_t)(u >> 32), SCORE_KEY_D);
}
static int64_t DecryptScore(uint32_t lo, uint32_t hi) {
    uint64_t u = ((uint64_t)UnmixHalf(hi, SCORE_KEY_D) << 32) | UnmixHalf(lo, SCORE_KEY_A);
    return (int64_t)u;
}
// FNV-1a 64 位校验和（比 32 位更难碰撞）
static uint64_t Fnv1a64(const uint8_t* p, size_t n) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

static std::string DataPath() {
    return RootDir() + "/data.dat";
}

// ---------- data.dat 记录型存档 ----------
// 键：一个字节的枚举；类型：0=64 位整数，1=字符串。
// 每条记录： [key:1][type:1][len:4][payload:len]
// 文件整体： magic(4) + version(4) + count(4) + 记录×count + FNV-1a 校验(8)
static const uint32_t DATA_MAGIC = 0x54444E53u; // "SNDT"
static const uint32_t DATA_VERSION = 1u;
enum DataKey : uint8_t {
    DK_SCORE = 1,
    DK_CORRECT = 2,
    DK_THEME = 3,
    DK_HW_COUNT = 4,
    DK_HW_TYPES = 5,
    DK_HW_MAX = 6,
    DK_HW_EXACT = 7,
    DK_HW_ANSWERS = 8,
    DK_AI_KEY = 9,
    DK_AI_BASE = 10,
    DK_AI_MODEL = 11,
    DK_AI_PROMPT = 12,
    DK_AI_EXTRA = 13,
    DK_DYN_BG = 14,
    DK_LIQUID_GLASS = 15,
    DK_GLASS_STRENGTH = 16
};
enum DataType : uint8_t { DT_INT = 0, DT_STR = 1 };

static void PutU32(std::string& s, uint32_t v) {
    s.push_back((char)(v & 0xFF));
    s.push_back((char)((v >> 8) & 0xFF));
    s.push_back((char)((v >> 16) & 0xFF));
    s.push_back((char)((v >> 24) & 0xFF));
}
static uint32_t GetU32(const std::string& s, size_t p) {
    if (p + 4 > s.size()) return 0;
    return (uint32_t)(uint8_t)s[p] | ((uint32_t)(uint8_t)s[p + 1] << 8) |
           ((uint32_t)(uint8_t)s[p + 2] << 16) | ((uint32_t)(uint8_t)s[p + 3] << 24);
}

// 字符串按位置派生流异或：对称可逆，避免明文直读；整体仍受 FNV 校验保护
static std::string StrObfuscate(const std::string& in) {
    std::string out(in.size(), 0);
    for (size_t i = 0; i < in.size(); ++i) {
        uint32_t k = MixHalf((uint32_t)i ^ SCORE_KEY_A, SCORE_KEY_C);
        out[i] = (char)((uint8_t)in[i] ^ (uint8_t)(k & 0xFF) ^ (uint8_t)((k >> 11) & 0xFF));
    }
    return out;
}

static void AppendIntRec(std::string& rec, DataKey key, int64_t value) {
    uint32_t lo = 0, hi = 0;
    EncryptScore(value, lo, hi);
    rec.push_back((char)key);
    rec.push_back((char)DT_INT);
    PutU32(rec, 8);
    PutU32(rec, lo);
    PutU32(rec, hi);
}
static void AppendStrRec(std::string& rec, DataKey key, const std::string& value) {
    std::string enc = StrObfuscate(value);
    rec.push_back((char)key);
    rec.push_back((char)DT_STR);
    PutU32(rec, (uint32_t)enc.size());
    rec += enc;
}

// 把全部用户数据写入 data.dat（任何积分/设置变动都会调用，立即落盘）
static void SaveData() {
    std::string rec;
    AppendIntRec(rec, DK_SCORE, g.score);
    AppendIntRec(rec, DK_CORRECT, g.challengeCorrect);
    AppendStrRec(rec, DK_THEME, g.theme);
    AppendIntRec(rec, DK_DYN_BG, g.dynBg ? 1 : 0);
    AppendIntRec(rec, DK_LIQUID_GLASS, g.liquidGlass ? 1 : 0);
    AppendIntRec(rec, DK_GLASS_STRENGTH, g.glassStrength);
    AppendIntRec(rec, DK_HW_COUNT, g.hwCount);
    AppendStrRec(rec, DK_HW_TYPES, g.hwTypes);
    AppendIntRec(rec, DK_HW_MAX, g.hwMax);
    AppendIntRec(rec, DK_HW_EXACT, g.hwExact ? 1 : 0);
    AppendIntRec(rec, DK_HW_ANSWERS, g.hwAnswers ? 1 : 0);
    AppendStrRec(rec, DK_AI_KEY, g.aiKey);
    AppendStrRec(rec, DK_AI_BASE, g.aiBase);
    AppendStrRec(rec, DK_AI_MODEL, g.aiModel);
    AppendStrRec(rec, DK_AI_PROMPT, g.aiPrompt);
    AppendStrRec(rec, DK_AI_EXTRA, g.aiExtra);

    const int REC_COUNT = 16;
    std::string body;
    PutU32(body, DATA_MAGIC);
    PutU32(body, DATA_VERSION);
    PutU32(body, REC_COUNT);
    body += rec;
    uint64_t check = Fnv1a64((const uint8_t*)body.data(), body.size());

    std::ofstream f(fs::path(Utf8ToWide(DataPath())), std::ios::trunc | std::ios::binary);
    if (f) {
        f.write(body.data(), body.size());
        f.write((const char*)&check, sizeof(check));
        f.flush();
    } else {
        Log("警告：无法保存用户数据到 data.dat");
    }
}

// 从旧 score.dat（v2/v3）或更旧的 score.txt 迁移积分与正确题数。
// 返回 true 表示迁移成功；其余设置保持默认值。
static bool MigrateLegacyScore() {
    std::error_code ec;
    std::string path = RootDir() + "/score.dat";
    if (!fs::exists(fs::path(Utf8ToWide(path)), ec)) {
        std::string legacy = RootDir() + "/score.txt";
        if (fs::exists(fs::path(Utf8ToWide(legacy)), ec)) {
            std::ifstream lf(fs::path(Utf8ToWide(legacy)), std::ios::binary);
            std::string line;
            if (lf && std::getline(lf, line)) {
                try {
                    g.score = (int64_t)std::stoll(line);
                    Log("已从旧版明文存档迁移积分: " + std::to_string(g.score));
                    return true;
                } catch (...) {}
            }
        }
        return false;
    }
    uint64_t size = fs::file_size(fs::path(Utf8ToWide(path)), ec);
    if (ec) return false;
    std::ifstream f(fs::path(Utf8ToWide(path)), std::ios::binary);
    if (!f) return false;
    if (size == 32u) {
        uint32_t w[6] = { 0, 0, 0, 0, 0, 0 };
        uint64_t check = 0;
        f.read((char*)w, sizeof(w));
        f.read((char*)&check, sizeof(check));
        if (!f || w[0] != SCORE_MAGIC || w[1] != SCORE_VERSION ||
            Fnv1a64((const uint8_t*)w, 24) != check) {
            Log("旧积分存档校验失败，按初始值开始"); return false;
        }
        g.score = (int64_t)DecryptScore(w[2], w[3]);
        g.challengeCorrect = (int64_t)DecryptScore(w[4], w[5]);
        Log("已从旧 score.dat 迁移积分与等级");
        return true;
    }
    if (size == 24u) {
        uint32_t w[4] = { 0, 0, 0, 0 };
        uint64_t check = 0;
        f.read((char*)w, sizeof(w));
        f.read((char*)&check, sizeof(check));
        if (!f || w[0] != SCORE_MAGIC || w[1] != SCORE_VERSION_V2 ||
            Fnv1a64((const uint8_t*)w, 16) != check) {
            Log("旧积分存档校验失败，按初始值开始"); return false;
        }
        g.score = (int64_t)DecryptScore(w[2], w[3]);
        g.challengeCorrect = 0;
        Log("已从旧 score.dat 迁移积分，正确题数按 0 计");
        return true;
    }
    return false;
}

// 读取 data.dat。成功返回 true；文件不存在时尝试迁移旧存档。
static bool LoadData() {
    std::error_code ec;
    std::string path = DataPath();
    if (!fs::exists(fs::path(Utf8ToWide(path)), ec)) {
        if (MigrateLegacyScore()) {
            SaveData(); // 迁移后立即写成 data.dat，之后只认这个文件
            // 迁移完成后删除旧存档，确保用户数据只集中存放在 data.dat
            std::error_code rEc;
            fs::remove(fs::path(Utf8ToWide(RootDir() + "/score.dat")), rEc);
            fs::remove(fs::path(Utf8ToWide(RootDir() + "/score.txt")), rEc);
            Log("旧存档已清理，用户数据现统一存放于 data.dat");
            return true;
        }
        return false;
    }
    uint64_t size = fs::file_size(fs::path(Utf8ToWide(path)), ec);
    if (ec || size < 16u) { Log("用户数据存档长度异常，按初始值开始"); return false; }
    std::ifstream f(fs::path(Utf8ToWide(path)), std::ios::binary);
    if (!f) return false;
    std::string body((size_t)size - 8, 0);
    uint64_t check = 0;
    f.read(&body[0], body.size());
    f.read((char*)&check, sizeof(check));
    if (!f) { Log("用户数据存档读取失败"); return false; }
    if (GetU32(body, 0) != DATA_MAGIC || GetU32(body, 4) != DATA_VERSION) {
        Log("用户数据存档格式不符，按初始值开始"); return false;
    }
    if (Fnv1a64((const uint8_t*)body.data(), body.size()) != check) {
        Log("用户数据存档校验失败（疑似篡改），按初始值开始"); return false;
    }
    uint32_t count = GetU32(body, 8);
    size_t p = 12;
    for (uint32_t i = 0; i < count && p + 6 <= body.size(); ++i) {
        uint8_t key = (uint8_t)body[p];
        uint8_t type = (uint8_t)body[p + 1];
        uint32_t len = GetU32(body, p + 2);
        p += 6;
        if (p + len > body.size()) break;
        std::string payload = body.substr(p, len);
        p += len;
        if (type == DT_INT && len == 8) {
            int64_t v = (int64_t)DecryptScore(GetU32(payload, 0), GetU32(payload, 4));
            switch (key) {
            case DK_SCORE: g.score = v; break;
            case DK_CORRECT: g.challengeCorrect = v; break;
            case DK_DYN_BG: g.dynBg = (v != 0); break;
            case DK_LIQUID_GLASS: g.liquidGlass = (v != 0); break;
            case DK_GLASS_STRENGTH: g.glassStrength = (int)std::max<int64_t>(0, std::min<int64_t>(100, v)); break;
            case DK_HW_COUNT: g.hwCount = (int)v; break;
            case DK_HW_MAX: g.hwMax = (int)v; break;
            case DK_HW_EXACT: g.hwExact = (v != 0); break;
            case DK_HW_ANSWERS: g.hwAnswers = (v != 0); break;
            default: break;
            }
        } else if (type == DT_STR) {
            std::string v = StrObfuscate(payload);
            if (key == DK_THEME) {
                if (v == "auto" || v == "light" || v == "dark" || v == "green" || v == "blue")
                    g.theme = v;
            } else if (key == DK_HW_TYPES) {
                if (!v.empty()) g.hwTypes = v;
            } else if (key == DK_AI_KEY) {
                g.aiKey = v;
            } else if (key == DK_AI_BASE) {
                if (!v.empty()) g.aiBase = v;
            } else if (key == DK_AI_MODEL) {
                if (!v.empty()) g.aiModel = v;
            } else if (key == DK_AI_PROMPT) {
                g.aiPrompt = v;
            } else if (key == DK_AI_EXTRA) {
                g.aiExtra = v;
            }
        }
    }
    // 旧版默认提示词自动升级为带名字的学习辅导版并立即落盘；用户自定义内容保持原样
    if (g.aiPrompt == AI_PROMPT_LEGACY || g.aiPrompt == AI_PROMPT_V2 || g.aiPrompt == AI_PROMPT_V3) {
        g.aiPrompt = AI_PROMPT_DEFAULT;
        SaveData();
    }
    return true;
}

// ---------- 原生能力 ----------
static void OpenWithShell(const std::string& target) {
    ShellExecuteA(NULL, "open", target.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

// ---------- DOCX 生成（纯标准库：store 模式 ZIP + 最小 OOXML 部件）----------
// Word 文档本质是 ZIP 包。这里不引入任何第三方压缩库，用不压缩的 store 方式
// 打包几个最小 OOXML 部件，即可生成能被 Word / WPS 正常打开的 .docx。
static void Put16(std::string& s, uint16_t v) {
    s.push_back((char)(v & 0xFF)); s.push_back((char)(v >> 8));
}
static void Put32(std::string& s, uint32_t v) {
    for (int i = 0; i < 4; ++i) s.push_back((char)((v >> (8 * i)) & 0xFF));
}
static uint32_t Crc32(const std::string& d) {
    static uint32_t table[256]; static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char b : d) crc = table[(crc ^ b) & 0xFFu] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}
struct ZipPart { std::string name, data; };
static std::string PackZip(const std::vector<ZipPart>& parts) {
    std::string local, central;
    for (const ZipPart& p : parts) {
        uint32_t off = (uint32_t)local.size();
        uint32_t crc = Crc32(p.data), sz = (uint32_t)p.data.size();
        Put32(local, 0x04034b50u); Put16(local, 20); Put16(local, 0);
        Put16(local, 0); Put16(local, 0); Put16(local, 0x21); // store, 1980-01-01
        Put32(local, crc); Put32(local, sz); Put32(local, sz);
        Put16(local, (uint16_t)p.name.size()); Put16(local, 0);
        local += p.name; local += p.data;
        Put32(central, 0x02014b50u);
        Put16(central, 20); Put16(central, 20); Put16(central, 0); Put16(central, 0);
        Put16(central, 0); Put16(central, 0x21);
        Put32(central, crc); Put32(central, sz); Put32(central, sz);
        Put16(central, (uint16_t)p.name.size());
        Put16(central, 0); Put16(central, 0); Put16(central, 0); Put16(central, 0);
        Put32(central, 0); Put32(central, off);
        central += p.name;
    }
    std::string out = local + central;
    uint32_t cdOff = (uint32_t)local.size(), cdSize = (uint32_t)central.size();
    Put32(out, 0x06054b50u); Put16(out, 0); Put16(out, 0);
    Put16(out, (uint16_t)parts.size()); Put16(out, (uint16_t)parts.size());
    Put32(out, cdSize); Put32(out, cdOff); Put16(out, 0);
    return out;
}
static std::string XmlEsc(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        switch (c) {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"': o += "&quot;"; break;
        case '\'': o += "&apos;"; break;
        default: o += c;
        }
    }
    return o;
}
// 生成作业 Word 文档：教辅风格——居中标题、姓名/班级/日期/用时/得分栏、
// 按题型分组、连续编号 + 答题横线、题目双栏；withAnswers=true 时末尾另起一页附参考答案。
static std::string BuildHomeworkDocx(int count, const std::string& types, int max,
                                     bool exact, bool withAnswers,
                                     std::vector<Question>* outQs = nullptr) {
    std::vector<Question> qs;
    qs.reserve(count);
    for (int i = 0; i < count; ++i) qs.push_back(MakeHomeworkQuestion(types, max, exact));
    // 按 + - * / 顺序稳定排序，使同题型相邻，题号与答案顺序一致
    auto rank = [](char c) { switch (c) { case '+': return 0; case '-': return 1; case '*': return 2; default: return 3; } };
    std::stable_sort(qs.begin(), qs.end(),
        [&](const Question& a, const Question& b) { return rank(a.symbol) < rank(b.symbol); });
    if (outQs) *outQs = qs; // 同一批题目供 UI 预览使用，保证预览与文档一致

    std::string doc = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";
    doc += "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:body>";
    // 标题
    doc += "<w:p><w:pPr><w:jc w:val=\"center\"/><w:spacing w:after=\"60\"/></w:pPr>"
           "<w:r><w:rPr><w:rFonts w:eastAsia=\"微软雅黑\"/><w:b/><w:sz w:val=\"36\"/><w:szCs w:val=\"36\"/></w:rPr>"
           "<w:t>数学口算题卡</w:t></w:r></w:p>";
    // 副标题：参数摘要
    std::string typeText;
    for (char c : std::string("+-*/")) if (types.find(c) != std::string::npos) {
        if (!typeText.empty()) typeText += " ";
        typeText += SymbolText(c);
    }
    std::string sub = "共 " + std::to_string(count) + " 题　·　数据范围 1–" +
        std::to_string(max) + "　·　" + (typeText.empty() ? "+" : typeText);
    if (exact && types.find('/') != std::string::npos) sub += "　·　除法整除";
    doc += "<w:p><w:pPr><w:jc w:val=\"center\"/><w:spacing w:after=\"100\"/></w:pPr>"
           "<w:r><w:rPr><w:sz w:val=\"18\"/><w:color w:val=\"666666\"/></w:rPr>"
           "<w:t xml:space=\"preserve\">" + XmlEsc(sub) + "</w:t></w:r></w:p>";
    // 信息栏
    doc += "<w:p><w:pPr><w:spacing w:after=\"120\"/></w:pPr><w:r><w:rPr><w:sz w:val=\"21\"/></w:rPr>"
           "<w:t xml:space=\"preserve\">姓名：____________　班级：________　日期：________　用时：________　得分：________</w:t></w:r></w:p>";
    // 第 1 节（单栏）结束
    doc += "<w:p><w:pPr><w:sectPr>"
           "<w:pgSz w:w=\"11906\" w:h=\"16838\"/>"
           "<w:pgMar w:top=\"1134\" w:right=\"1134\" w:bottom=\"1134\" w:left=\"1134\" w:header=\"709\" w:footer=\"709\" w:gutter=\"0\"/>"
           "<w:cols w:num=\"1\"/></w:sectPr></w:pPr></w:p>";
    // 题目（按题型分组，双栏）
    static const char* kCn[] = { "一", "二", "三", "四" };
    static const char* kOpName[] = { "加法运算", "减法运算", "乘法运算", "除法运算" };
    int groupCount[4] = { 0, 0, 0, 0 };
    for (const Question& q : qs) groupCount[rank(q.symbol)]++;
    int idx = 0, gi = 0;
    for (int op = 0; op < 4; ++op) {
        if (groupCount[op] == 0) continue;
        std::string head = std::string(kCn[gi++]) + "、" + kOpName[op] +
            "（共 " + std::to_string(groupCount[op]) + " 题）";
        doc += "<w:p><w:pPr><w:spacing w:before=\"140\" w:after=\"60\"/></w:pPr>"
               "<w:r><w:rPr><w:b/><w:sz w:val=\"24\"/></w:rPr><w:t>" + XmlEsc(head) + "</w:t></w:r></w:p>";
        for (const Question& q : qs) {
            if (rank(q.symbol) != op) continue;
            std::string line = std::to_string(++idx) + ". " + std::to_string(q.one) + " " +
                SymbolText(q.symbol) + " " + std::to_string(q.two) + " = ________";
            doc += "<w:p><w:pPr><w:spacing w:after=\"40\"/></w:pPr>"
                   "<w:r><w:rPr><w:sz w:val=\"22\"/></w:rPr>"
                   "<w:t xml:space=\"preserve\">" + XmlEsc(line) + "</w:t></w:r></w:p>";
        }
    }
    if (withAnswers) {
        // 第 2 节（双栏）结束：连续分节
        doc += "<w:p><w:pPr><w:sectPr><w:type w:val=\"continuous\"/>"
               "<w:pgSz w:w=\"11906\" w:h=\"16838\"/>"
               "<w:pgMar w:top=\"1134\" w:right=\"1134\" w:bottom=\"1134\" w:left=\"1134\" w:header=\"709\" w:footer=\"709\" w:gutter=\"0\"/>"
               "<w:cols w:num=\"2\" w:space=\"425\"/></w:sectPr></w:pPr></w:p>";
        // 参考答案（第 3 节，单栏，另起一页）
        doc += "<w:p><w:pPr><w:jc w:val=\"center\"/><w:spacing w:after=\"120\"/></w:pPr>"
               "<w:r><w:rPr><w:rFonts w:eastAsia=\"微软雅黑\"/><w:b/><w:sz w:val=\"32\"/></w:rPr>"
               "<w:t>参考答案</w:t></w:r></w:p>";
        std::string ansLine; int perLine = 0;
        auto flushAns = [&]() {
            if (ansLine.empty()) return;
            doc += "<w:p><w:pPr><w:spacing w:after=\"40\"/></w:pPr>"
                   "<w:r><w:rPr><w:sz w:val=\"20\"/></w:rPr>"
                   "<w:t xml:space=\"preserve\">" + XmlEsc(ansLine) + "</w:t></w:r></w:p>";
            ansLine.clear();
        };
        for (size_t i = 0; i < qs.size(); ++i) {
            std::string item = std::to_string(i + 1) + ". " + FormatNumber(qs[i].da);
            ansLine += (ansLine.empty() ? "" : "　　") + item;
            if (++perLine >= 8) { flushAns(); perLine = 0; }
        }
        flushAns();
        // 第 3 节（单栏，答案页）
        doc += "<w:sectPr><w:type w:val=\"nextPage\"/>"
               "<w:pgSz w:w=\"11906\" w:h=\"16838\"/>"
               "<w:pgMar w:top=\"1134\" w:right=\"1134\" w:bottom=\"1134\" w:left=\"1134\" w:header=\"709\" w:footer=\"709\" w:gutter=\"0\"/>"
               "<w:cols w:num=\"1\"/></w:sectPr>";
    } else {
        // 无答案：题目区为最后一节，需 continuous 才能紧接标题同页（默认 nextPage 会强制换页）
        doc += "<w:sectPr><w:type w:val=\"continuous\"/>"
               "<w:pgSz w:w=\"11906\" w:h=\"16838\"/>"
               "<w:pgMar w:top=\"1134\" w:right=\"1134\" w:bottom=\"1134\" w:left=\"1134\" w:header=\"709\" w:footer=\"709\" w:gutter=\"0\"/>"
               "<w:cols w:num=\"2\" w:space=\"425\"/></w:sectPr>";
    }
    doc += "</w:body></w:document>";

    std::vector<ZipPart> parts;
    parts.push_back({ "[Content_Types].xml",
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
        "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
        "</Types>" });
    parts.push_back({ "_rels/.rels",
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
        "</Relationships>" });
    parts.push_back({ "word/_rels/document.xml.rels",
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
        "</Relationships>" });
    parts.push_back({ "word/styles.xml",
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:docDefaults><w:rPrDefault><w:rPr>"
        "<w:rFonts w:ascii=\"Calibri\" w:hAnsi=\"Calibri\" w:eastAsia=\"宋体\"/>"
        "<w:sz w:val=\"21\"/><w:szCs w:val=\"21\"/></w:rPr></w:rPrDefault></w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/></w:style>"
        "</w:styles>" });
    parts.push_back({ "word/document.xml", doc });
    return PackZip(parts);
}

// 生成作业预览用的默认文件名：数学口算答题卡_年月日_时分秒.docx
static std::string HomeworkDefaultFileName() {
    std::time_t t = std::time(nullptr);
    std::tm tmNow = {};
    localtime_s(&tmNow, &t);
    char buf[64];
    snprintf(buf, sizeof(buf), "数学口算答题卡_%04d%02d%02d_%02d%02d%02d.docx",
             tmNow.tm_year + 1900, tmNow.tm_mon + 1, tmNow.tm_mday,
             tmNow.tm_hour, tmNow.tm_min, tmNow.tm_sec);
    return std::string(buf);
}

// 把一批题目序列化成预览 JSON（题目数组 + 参数摘要 + 是否含答案）
static std::string HomeworkPreviewJson(const std::vector<Question>& qs, int count,
                                       const std::string& types, int max,
                                       bool exact, bool withAnswers) {
    std::string typeText;
    for (char c : std::string("+-*/")) if (types.find(c) != std::string::npos) {
        if (!typeText.empty()) typeText += " ";
        typeText += SymbolText(c);
    }
    std::string meta = "共 " + std::to_string(count) + " 题　·　数据范围 1–" +
        std::to_string(max) + "　·　" + (typeText.empty() ? "+" : typeText);
    if (exact && types.find('/') != std::string::npos) meta += "　·　除法整除";

    std::string json = "{\"cmd\":\"hwPreview\",\"withAnswers\":" +
        std::string(withAnswers ? "true" : "false") +
        ",\"meta\":\"" + JsonEscape(meta) + "\",\"qs\":[";
    for (size_t i = 0; i < qs.size(); ++i) {
        if (i) json += ",";
        const Question& q = qs[i];
        json += "{\"n\":" + std::to_string(i + 1) +
                ",\"o\":" + std::to_string(q.one) +
                ",\"s\":\"" + JsonEscape(SymbolText(q.symbol)) + "\"" +
                ",\"t\":" + std::to_string(q.two) +
                ",\"a\":\"" + JsonEscape(FormatNumber(q.da)) + "\"}";
    }
    json += "]}";
    return json;
}

// 生成作业：数量、题型、数据范围由前端选项卡传入（全部在 C++ 出题）
// 生成后写入 resources/HomeWork.docx（每次覆盖），并在 UI 内预览，不自动打开外部程序。
static void GenerateHomework(int count, const std::string& types, int max,
                             bool exact, bool withAnswers) {
    if (count < 1) count = 1;
    if (count > 500) count = 500;
    std::string dir = DataDir("resources");
    EnsureDir(dir);
    std::string path = dir + "/HomeWork.docx";
    std::vector<Question> qs;
    std::string content = BuildHomeworkDocx(count, types, max, exact, withAnswers, &qs);
    std::ofstream f(fs::path(Utf8ToWide(path)), std::ios::binary | std::ios::trunc);
    if (f) {
        f.write(content.data(), (std::streamsize)content.size());
        f.close();
        Log("文件已成功写入 resources/HomeWork.docx（覆盖旧文件）");
        Log("别急！！！在开了在开了！！！");
        Log("作业参数：数量 " + std::to_string(count) + "，题型 " + types +
            "，数据范围 1-" + std::to_string(max) + (exact ? "，除法整除模式" : "") +
            (withAnswers ? "，含参考答案" : "，无参考答案"));
        // 下发到 UI 预览（同一批题目），等待用户确认后再保存
        Render(HomeworkPreviewJson(qs, count, types, max, exact, withAnswers));
        RenderToast("已生成 " + std::to_string(count) + " 道题，请在下方预览后决定是否保存");
    } else {
        Log("我操了！无法创建或写入文件！");
        RenderToast("无法写入 HomeWork.docx");
    }
}

// 另存为：把预览用的 HomeWork.docx 复制到用户选定路径。
// 默认文件名带时间戳；用户取消则不做任何事。
static void SaveHomeworkAs() {
    std::string src = DataDir("resources") + "/HomeWork.docx";
    std::error_code ec;
    if (!fs::exists(fs::path(Utf8ToWide(src)), ec)) {
        RenderToast("尚无预览作业，请先生成");
        return;
    }
    std::wstring srcWide = fs::path(Utf8ToWide(src)).wstring();
    std::wstring defWide = Utf8ToWide(HomeworkDefaultFileName());
    wchar_t fileBuf[1024] = { 0 };
    wcsncpy(fileBuf, defWide.c_str(), 1023);

    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_ownerHwnd ? g_ownerHwnd : g_hwnd; // 引擎模式下以 Electron 窗口为所有者，保证对话框置顶
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = 1024;
    ofn.lpstrFilter = L"Word 文档 (*.docx)\0*.docx\0所有文件 (*.*)\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.lpstrDefExt = L"docx";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;

#ifdef WV2_E2E_TEST
    // E2E 无头环境不弹对话框：直接以默认文件名保存到 resources 目录验证链路
    std::wstring target = fs::path(Utf8ToWide(DataDir("resources"))).wstring() + L"\\" + defWide;
    BOOL ok = CopyFileW(srcWide.c_str(), target.c_str(), FALSE);
    if (ok) {
        Log("E2E 作业已另存为: " + WideToUtf8(target));
        RenderToast("已保存到 " + WideToUtf8(target));
    } else {
        Log("E2E 另存失败, err=" + std::to_string(GetLastError()));
        RenderToast("保存失败");
    }
#else
    if (GetSaveFileNameW(&ofn)) {
        std::wstring target(fileBuf);
        BOOL ok = CopyFileW(srcWide.c_str(), target.c_str(), FALSE);
        if (ok) {
            Log("作业已另存为: " + WideToUtf8(target));
            RenderToast("已保存到 " + WideToUtf8(target));
        } else {
            Log("另存失败: " + WideToUtf8(target) + " err=" + std::to_string(GetLastError()));
            RenderToast("保存失败，请检查路径是否可写");
        }
    } else {
        Log("用户取消保存作业");
    }
#endif
}

// 隐藏交互（原程序智能模块逻辑；算式不再输出计算结果）
static void SmartRun(const std::string& input) {
    Log(input);
    std::string out;
    if (input == "Esc" || input == "esc" || input == "ESC") {
        RenderPage("home");
        return;
    }
    if (input.find("名字") != std::string::npos) {
        out = "小慧";
    } else if (input.find("Francis") != std::string::npos || input.find("francis") != std::string::npos) {
        out = "这是我牛逼的作者";
        OpenWithShell("https://francis442024.github.io/Francis_442024.github.io/");
    } else if (input.find("钟震宇") != std::string::npos) {
        out = "钟震宇最帅";
    } else if (input.find("LHQ") != std::string::npos) {
        out = "I_See_You";
    } else {
        // 输入算式（及其他未匹配内容）不再输出计算结果
        return;
    }
    RenderSmart(out);
}

// =====================================================================
//  C++ → JS 渲染指令（通过 ExecuteScript 调用 window.__render）
// =====================================================================
#ifdef WV2_E2E_TEST
// 端到端测试：注入脚本驱动界面，并把 DOM 结果写回日志。仅在测试构建中启用。
class ResultHandler : public ICoreWebView2ExecuteScriptCompletedHandler {
    ULONG ref = 1;
public:
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override { return --ref; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** pp) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2ExecuteScriptCompletedHandler)) {
            *pp = this; AddRef(); return S_OK;
        }
        *pp = nullptr; return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR result) override {
        Log("[E2E] hr=" + std::to_string(hr) + " result=[" + WideToUtf8(result) + "]");
        return S_OK;
    }
};
static void E2EScript(const std::string& js) {
    if (g_webview) g_webview->ExecuteScript(Utf8ToWide(js).c_str(), new ResultHandler());
}
static int g_e2eStep = 0;
static void E2ENext() {
    g_e2eStep++;
    switch (g_e2eStep) {
    case 1: E2EScript("'(init) score='+document.getElementById('home-score').textContent+' level='+document.getElementById('home-level').textContent"); break;
    case 2: E2EScript("document.querySelector('[data-go=challenge]').click(); 'clicked-challenge'"); break;
    case 3: E2EScript("'active='+document.querySelector('.page.active').id+' q='+document.getElementById('ch-question').textContent"); break;
    case 4: E2EScript("document.getElementById('ch-input').value='1000000';document.getElementById('ch-submit').click();'submitted-wrong'"); break;
    case 5: E2EScript("'feedback='+document.getElementById('ch-feedback').textContent+' score='+document.getElementById('ch-score').textContent"); break;
    case 6: E2EScript("document.querySelector('[data-go=smart]').click();document.getElementById('smart-input').value='12+8';document.getElementById('smart-run').click();'ran-smart'"); break;
    // 注：提交后 900ms 定时器会出新题；此处步骤间隔 600ms，反馈应仍可见
    case 7: E2EScript("'smart='+document.getElementById('smart-result').textContent"); break;
    case 8: E2EScript("document.getElementById('smart-input').value='LHQ';document.getElementById('smart-run').click();'ran-egg'"); break;
    case 9: E2EScript("'egg='+document.getElementById('smart-result').textContent"); break;
    case 10: E2EScript("document.querySelector('[data-go=homework]').click();document.getElementById('hw-generate').click();'clicked-generate'"); break;
    case 11: E2EScript("'previewVisible='+!document.getElementById('hw-preview').classList.contains('hidden')+' rows='+document.querySelectorAll('#hw-preview-questions .hw-pv-row').length+' meta='+document.getElementById('hw-preview-meta').textContent"); break;
    case 12: E2EScript("document.getElementById('hw-preview-save').click();'clicked-save'"); break;
    case 13: E2EScript("'done'"); break;
    default: break;
    }
}
#endif

class NoopHandler : public ICoreWebView2ExecuteScriptCompletedHandler {
    ULONG ref = 1;
public:
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override { return --ref; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** pp) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2ExecuteScriptCompletedHandler)) {
            *pp = this; AddRef(); return S_OK;
        }
        *pp = nullptr; return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT, LPCWSTR) override { return S_OK; }
};

// 引擎模式：把一条渲染指令（JSON）作为一行写入 stdout，由 Electron 转发给页面 window.__render。
static void EngineEmit(const std::string& json) {
    static std::mutex mu;
    std::string line = json + "\n";
    std::lock_guard<std::mutex> lk(mu);
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), line.data(), (DWORD)line.size(), &written, nullptr);
}
// 引擎模式：后台线程逐块读取 stdin，按行切分后投递到 UI 线程处理（业务逻辑非线程安全，
// 与 WebView2 版的 WebMessage 一样统一在 UI 线程执行 HandleMessage）。
static DWORD WINAPI EngineInputThread(LPVOID) {
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    std::string buf;
    char chunk[65536];
    for (;;) {
        DWORD n = 0;
        if (!ReadFile(hIn, chunk, sizeof(chunk), &n, nullptr) || n == 0) break; // 管道关闭：外壳已退出
        buf.append(chunk, n);
        size_t pos;
        while ((pos = buf.find('\n')) != std::string::npos) {
            std::string* line = new std::string(buf.substr(0, pos));
            buf.erase(0, pos + 1);
            if (!line->empty() && (*line)[line->size() - 1] == '\r') line->pop_back();
            if (line->empty()) { delete line; continue; }
            if (!PostMessageW(g_hwnd, WM_ENGINE_INPUT, 0, (LPARAM)line)) { delete line; }
        }
    }
    PostMessageW(g_hwnd, WM_CLOSE, 0, 0); // 与关闭窗口一致：保存未结束残局后退出
    return 0;
}
static void Render(const std::string& json) {
    if (g_engine) { EngineEmit(json); return; } // 引擎模式：渲染指令写入 stdout，由 Electron 转发
    if (!g_webview) return;
    std::string script = "window.__render && window.__render(" + json + ");";
    g_webview->ExecuteScript(Utf8ToWide(script).c_str(), new NoopHandler());
}
// 下发当前系统明暗主题与强调色；前端在 auto 模式下据此切换 light/dark。
// 启动时（ready）、系统主题变化（WM_SETTINGCHANGE）与定时轮询时都会调用。
// 只有主题真正变化时才下发，避免重复刷新前端。
static void PushSystemTheme() {
    std::string cur = SystemTheme();
    if (cur == g_lastSystemTheme) return;
    g_lastSystemTheme = cur;
    Log("系统主题下发: " + cur);
    Render("{\"cmd\":\"theme\",\"system\":\"" + cur +
        "\",\"accent\":\"" + AccentHex() + "\"}");
}
static void RenderPage(const std::string& page) {
    Render("{\"cmd\":\"page\",\"page\":\"" + JsonEscape(page) + "\"}");
}
static void RenderToast(const std::string& text) {
    Render("{\"cmd\":\"toast\",\"text\":\"" + JsonEscape(text) + "\"}");
}
// 下发已保存的用户设置（主题 + 作业偏好 + 人工智能 API 配置），前端据此恢复界面状态
static void RenderSettings() {
    Render("{\"cmd\":\"settings\",\"theme\":\"" + JsonEscape(g.theme) +
        "\",\"dynBg\":" + std::string(g.dynBg ? "true" : "false") +
        ",\"liquidGlass\":" + std::string(g.liquidGlass ? "true" : "false") +
        ",\"glassStrength\":" + std::to_string(g.glassStrength) +
        ",\"hwCount\":" + std::to_string(g.hwCount) +
        ",\"hwTypes\":\"" + JsonEscape(g.hwTypes) + "\"" +
        ",\"hwMax\":" + std::to_string(g.hwMax) +
        ",\"hwExact\":" + std::string(g.hwExact ? "true" : "false") +
        ",\"hwAnswers\":" + std::string(g.hwAnswers ? "true" : "false") +
        ",\"aiKey\":\"" + JsonEscape(g.aiKey) + "\"" +
        ",\"aiBase\":\"" + JsonEscape(g.aiBase) + "\"" +
        ",\"aiModel\":\"" + JsonEscape(g.aiModel) + "\"" +
        ",\"aiPrompt\":\"" + JsonEscape(g.aiPrompt) + "\"" +
        ",\"aiExtra\":\"" + JsonEscape(g.aiExtra) + "\"}");
}
static void RenderScore() {
    SaveData(); // 积分或设置变动都经过这里，变动后立即落盘（关闭程序或崩溃都不丢失）
    if (g.score <= 0) {
        if (!g.snakeResumeData.empty()) SnakeClearResume(); // 无积分则残局作废
        if (!g.fsResumeData.empty()) FsClearResume();
    }
    if (!g_webview && !g_engine) return;
    int percent = 0;
    std::string tip;
    LevelProgress(g.challengeCorrect, percent, tip);
    Render("{\"cmd\":\"score\",\"score\":" + std::to_string(g.score) +
        ",\"correct\":" + std::to_string(g.challengeCorrect) +
        ",\"progress\":" + std::to_string(percent) +
        ",\"progressTip\":\"" + JsonEscape(tip) + "\"" +
        ",\"level\":\"" + Lv(g.challengeCorrect) + "\"}");
    RenderSnakeMeta(); // 消耗积分区入口的可用状态随积分实时变化
}
static void RenderChallenge() {
    std::string level = Lv(g.challengeCorrect);
    Render("{\"cmd\":\"challenge\",\"level\":\"" + level + "\",\"levelName\":\"" +
        LevelName(level) + "\",\"question\":\"" + JsonEscape(QuestionText(g.challenge)) + "\"}");
    RenderScore();
}
static void RenderFeedback(const std::string& zone, bool ok, const std::string& text) {
    Render("{\"cmd\":\"feedback\",\"zone\":\"" + zone + "\",\"ok\":" +
        std::string(ok ? "true" : "false") + ",\"text\":\"" + JsonEscape(text) + "\"}");
}
static void RenderTestQuestion() {
    Render("{\"cmd\":\"testQuestion\",\"left\":" + std::to_string(g.testLeft) +
        ",\"level\":\"" + g.testLevel + "\",\"question\":\"" +
        JsonEscape(QuestionText(g.testQ)) + "\"}");
    RenderScore();
}
// 做题页实时计时：由 timer 5 每 100ms 驱动下发，单位秒、精确到 0.1 秒
static void RenderTestTimer() {
    if (!g.testActive) return;
    // 计时从第一次提交开始；未开始前固定显示 0.0 秒
    double usedSec = 0.0;
    if (g.testTimingStarted) {
        usedSec = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - g.testStart).count();
    }
    char buf[32];
    snprintf(buf, sizeof(buf), "%.1f", usedSec);
    Render("{\"cmd\":\"testTimer\",\"text\":\"用时 " + std::string(buf) + " 秒\"}");
}
static void RenderSmart(const std::string& text) {
    Render("{\"cmd\":\"smartResult\",\"text\":\"" + JsonEscape(text) + "\"}");
}

// ---------- 读取 UI 文件 ----------
static std::string ReadTextFile(const std::string& path) {
    std::ifstream f(fs::path(Utf8ToWide(path)), std::ios::binary);
    if (!f) return "";
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
        s.erase(0, 3);
    return s;
}
static std::string BuildInlineHtml() {
    std::string dir = DataDir("ui");
    std::string html = ReadTextFile(dir + "/index.html");
    std::string css = ReadTextFile(dir + "/style.css");
    std::string js = ReadTextFile(dir + "/app.js");
    if (html.empty()) return "<h1>UI 文件缺失</h1>";
    size_t lp = html.find("<link rel=\"stylesheet\" href=\"style.css\">");
    if (lp != std::string::npos)
        html.replace(lp, std::string("<link rel=\"stylesheet\" href=\"style.css\">").size(), "<style>\n" + css + "\n</style>");
    size_t sp = html.find("<script src=\"app.js\"></script>");
    if (sp != std::string::npos)
        html.replace(sp, std::string("<script src=\"app.js\"></script>").size(), "<script>\n" + js + "\n</script>");
    return html;
}

// ---------- JS → C++ 消息解析 ----------
static std::string ExtractStr(const std::string& json, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t p = json.find(pat);
    if (p == std::string::npos) return "";
    p = json.find(':', p + pat.size());
    if (p == std::string::npos) return "";
    p++;
    while (p < json.size() && (json[p] == ' ' || json[p] == '\t')) p++;
    if (p >= json.size() || json[p] != '"') return "";
    p++;
    std::string out;
    while (p < json.size()) {
        char c = json[p++];
        if (c == '"') break;
        if (c == '\\' && p < json.size()) {
            char n = json[p++];
            if (n == 'n') out += '\n';
            else if (n == 't') out += '\t';
            else if (n == 'r') out += '\r';
            else out += n;
        } else out += c;
    }
    return out;
}

// 解析 JSON 中的整数参数，缺失或非法时返回默认值
static int ExtractInt(const std::string& json, const std::string& key, int def) {
    std::string pat = "\"" + key + "\"";
    size_t p = json.find(pat);
    if (p == std::string::npos) return def;
    p = json.find(':', p + pat.size());
    if (p == std::string::npos) return def;
    ++p;
    while (p < json.size() && (json[p] == ' ' || json[p] == '\t')) ++p;
    if (p >= json.size()) return def;
    bool neg = false;
    if (json[p] == '-') { neg = true; ++p; }
    if (p >= json.size() || !std::isdigit((unsigned char)json[p])) return def;
    long long v = 0;
    while (p < json.size() && std::isdigit((unsigned char)json[p])) {
        v = v * 10 + (json[p] - '0');
        ++p;
        if (v > 10000000) break;
    }
    return (int)(neg ? -v : v);
}
static double ExtractDouble(const std::string& json, const std::string& key, double def) {
    std::string pat = "\"" + key + "\"";
    size_t p = json.find(pat);
    if (p == std::string::npos) return def;
    p = json.find(':', p + pat.size());
    if (p == std::string::npos) return def;
    ++p;
    while (p < json.size() && (json[p] == ' ' || json[p] == '\t')) ++p;
    if (p >= json.size()) return def;
    try {
        size_t used = 0;
        double v = std::stod(json.substr(p), &used);
        return used > 0 ? v : def;
    } catch (...) { return def; }
}

// ---------- AI HTTP 代发桥（WinHTTP） ----------
// WebView2 通过 NavigateToString 注入界面，页面处于 opaque origin，直连本地/自建接口
// 常被 CORS 拦截（如 LM Studio 不返回 Access-Control-Allow-Origin）。由宿主直接用
// WinHTTP 发请求，再把结果以 aiResponse 消息回传前端，彻底绕开浏览器同源策略。
#define WM_AI_RESPONSE (WM_APP + 21)
#define WM_AI_CHUNK    (WM_APP + 22)

struct AiHttpResult {
    std::string reqId;
    std::string method;
    std::string url;
    std::string headers;
    std::string body;
    int status = 0;
    std::string error;
};

struct AiChunkMsg {
    std::string reqId;
    std::string b64;
};

// 流式输出时可按 reqId 取消后台 WinHTTP 请求（用户点「停止」）
static std::mutex g_aiCancelMu;
static std::set<std::string> g_aiCancelled;

static bool AiIsCancelled(const std::string& reqId) {
    std::lock_guard<std::mutex> lk(g_aiCancelMu);
    return g_aiCancelled.count(reqId) > 0;
}
static void AiClearCancelled(const std::string& reqId) {
    std::lock_guard<std::mutex> lk(g_aiCancelMu);
    g_aiCancelled.erase(reqId);
}

// 请求体里是否要求 SSE 流式输出
static bool AiBodyWantsStream(const std::string& body) {
    size_t p = body.find("\"stream\"");
    if (p == std::string::npos) return false;
    p = body.find(':', p + 8);
    if (p == std::string::npos) return false;
    ++p;
    while (p < body.size() && (body[p] == ' ' || body[p] == '\t')) ++p;
    return p + 4 <= body.size() && body.compare(p, 4, "true") == 0;
}

static std::string AiBase64(const std::string& in) {
    static const char* tab = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((in.size() + 2) / 3) * 4);
    for (size_t i = 0; i < in.size(); i += 3) {
        unsigned b0 = (unsigned char)in[i];
        unsigned b1 = (i + 1 < in.size()) ? (unsigned char)in[i + 1] : 0;
        unsigned b2 = (i + 2 < in.size()) ? (unsigned char)in[i + 2] : 0;
        out.push_back(tab[b0 >> 2]);
        out.push_back(tab[((b0 & 3) << 4) | (b1 >> 4)]);
        out.push_back(i + 1 < in.size() ? tab[((b1 & 15) << 2) | (b2 >> 6)] : '=');
        out.push_back(i + 2 < in.size() ? tab[b2 & 63] : '=');
    }
    return out;
}

// 逐块通知前端：Base64 编码保证被拆开的 UTF-8 多字节字符也能在前端无损还原
static void AiPostChunk(const std::string& reqId, const char* data, DWORD len) {
    if (!g_hwnd || len == 0) return;
    AiChunkMsg* cm = new AiChunkMsg();
    cm->reqId = reqId;
    cm->b64 = AiBase64(std::string(data, len));
    if (!PostMessageW(g_hwnd, WM_AI_CHUNK, 0, (LPARAM)cm)) delete cm;
}

static std::string AiHttpDo(const AiHttpResult& r, int& status, std::string& err) {
    status = 0;
    URL_COMPONENTSW uc = {};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[512] = {}, pathBuf[4096] = {};
    uc.lpszHostName = hostBuf; uc.dwHostNameLength = 512;
    uc.lpszUrlPath = pathBuf;  uc.dwUrlPathLength = 4096;
    std::wstring wurl = Utf8ToWide(r.url);
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
        err = "接口地址格式无效：" + r.url;
        return "";
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS) {
        err = "仅支持 http/https 接口地址";
        return "";
    }
    HINTERNET hSession = WinHttpOpen(L"Student-Nightmare-Neo/1.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) { err = "网络初始化失败"; return ""; }
    HINTERNET hConnect = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
    HINTERNET hReq = nullptr;
    if (hConnect) {
        std::wstring wpath = pathBuf;
        if (uc.lpszExtraInfo && uc.dwExtraInfoLength) wpath += uc.lpszExtraInfo;
        hReq = WinHttpOpenRequest(hConnect, Utf8ToWide(r.method).c_str(), wpath.c_str(),
            nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
            uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    }
    if (!hReq) {
        err = "无法连接接口：" + r.url;
        if (hConnect) WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return "";
    }
    DWORD connTo = 15000, sendTo = 30000, recvTo = 180000;
    WinHttpSetOption(hReq, WINHTTP_OPTION_CONNECT_TIMEOUT, &connTo, sizeof(connTo));
    WinHttpSetOption(hReq, WINHTTP_OPTION_SEND_TIMEOUT, &sendTo, sizeof(sendTo));
    WinHttpSetOption(hReq, WINHTTP_OPTION_RECEIVE_TIMEOUT, &recvTo, sizeof(recvTo));

    // headers 为 JSON 字符串（{"Authorization":"Bearer ...","Content-Type":"application/json"}）
    std::wstring hdrs;
    if (!r.headers.empty()) {
        size_t p = 0;
        while ((p = r.headers.find('"', p)) != std::string::npos) {
            size_t q = r.headers.find('"', p + 1);
            if (q == std::string::npos) break;
            std::string k = r.headers.substr(p + 1, q - p - 1);
            size_t c = r.headers.find(':', q + 1);
            if (c == std::string::npos) break;
            size_t v1 = r.headers.find('"', c + 1);
            if (v1 == std::string::npos) break;
            size_t v2 = r.headers.find('"', v1 + 1);
            if (v2 == std::string::npos) break;
            std::string v = r.headers.substr(v1 + 1, v2 - v1 - 1);
            if (!hdrs.empty()) hdrs += L"\r\n";
            hdrs += Utf8ToWide(k) + L": " + Utf8ToWide(v);
            p = v2 + 1;
        }
    }
    if (!hdrs.empty())
        WinHttpAddRequestHeaders(hReq, hdrs.c_str(), (DWORD)-1,
            WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

    LPVOID reqData = r.body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)r.body.data();
    DWORD reqLen = (DWORD)r.body.size();
    BOOL ok = WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
        reqData, reqLen, reqLen, 0);
    if (ok) ok = WinHttpReceiveResponse(hReq, nullptr);
    std::string out;
    if (!ok) {
        err = "无法连接接口，请检查地址、网络或代理设置（" + r.url + "）";
    } else {
        DWORD code = 0, sz = sizeof(code);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
        status = (int)code;
        bool streaming = AiBodyWantsStream(r.body) && status >= 200 && status < 300;
        for (;;) {
            if (AiIsCancelled(r.reqId)) break;
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(hReq, &avail) || avail == 0) break;
            std::vector<char> buf(avail + 1);
            DWORD got = 0;
            if (!WinHttpReadData(hReq, buf.data(), avail, &got) || got == 0) break;
            if (streaming) AiPostChunk(r.reqId, buf.data(), got);
            out.append(buf.data(), got);
            if (out.size() > 16 * 1024 * 1024) break; // 防止异常超大响应
        }
    }
    AiClearCancelled(r.reqId);
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return out;
}

static DWORD WINAPI AiHttpThread(LPVOID param) {
    AiHttpResult* r = (AiHttpResult*)param;
    std::string body = AiHttpDo(*r, r->status, r->error);
    r->body = body;
    if (g_hwnd) PostMessageW(g_hwnd, WM_AI_RESPONSE, 0, (LPARAM)r);
    else delete r;
    return 0;
}

// 测试得分：不逐题累加，整场结束后按「正确题数 + 实际用时」一次性结算并取整。
// 权重设计：正确数是主导因素（每题基础 5 分，沿用原单题分值，保证分数量级不变）；
// 用时只做加成——6 分钟（50 题的正常速度）内完成最多 +50%，超过 6 分钟不加成但也不倒扣。
// 加成与正确数相乘，避免「乱答但快」刷分超过「全对但慢」；全错得 0 分。
//   speed  = clamp((360 - usedSec) / 360, 0, 1)
//   earned = round(correct * 5 * (1 + 0.5 * speed))
static int64_t TestScore(int correct, double usedSec) {
    if (correct <= 0) return 0;
    const double kRefSec = 360.0; // 50 题约 6 分钟
    double speed = (kRefSec - usedSec) / kRefSec;
    if (speed < 0.0) speed = 0.0;
    if (speed > 1.0) speed = 1.0;
    return (int64_t)std::llround((double)correct * 5.0 * (1.0 + 0.5 * speed));
}

// 判分：答对 +5 / 答错 -8（原程序规则）
static void Judge(const Question& q, const std::string& answer, const std::string& zone) {
    double val = std::atof(answer.c_str());
    if (AnswerEqual(val, q.da)) {
        g.score += 5;
        g.challengeCorrect++; // 等级只绑定大闯关正确题数，与积分解耦
        Log("Ture!!!");
        RenderFeedback(zone, true, "✓ 正确！+5 分");
    } else {
        g.score -= 8;
        Log("False!!!");
        RenderFeedback(zone, false, "✗ 错误，正确答案 " + FormatNumber(q.da) + "，-8 分");
    }
    RenderScore();
}

// ---------- 游戏存档 game_saves/（与 data.dat 相同记录型加密格式） ----------
// 主文件夹 game_saves/ 下每款游戏一个独立存档文件；复用 data.dat 的
// magic/version、[key:1][type:1][len:4][payload] 记录、整数高低半字混淆、
// 字符串按位置派生流异或与 64 位 FNV-1a 校验。校验失败回退该游戏初始值。
static std::string GameSaveDir() { return RootDir() + "/game_saves"; }
static std::string GameSavePath(const std::string& fileName) { return GameSaveDir() + "/" + fileName; }

static bool WriteGameSave(const std::string& fileName,
                          const std::vector<std::pair<uint8_t, int64_t>>& ints,
                          const std::vector<std::pair<uint8_t, std::string>>& strs) {
    std::string rec;
    for (const auto& kv : ints) AppendIntRec(rec, (DataKey)kv.first, kv.second);
    for (const auto& kv : strs) AppendStrRec(rec, (DataKey)kv.first, kv.second);
    std::string body;
    PutU32(body, DATA_MAGIC);
    PutU32(body, DATA_VERSION);
    PutU32(body, (uint32_t)(ints.size() + strs.size()));
    body += rec;
    uint64_t check = Fnv1a64((const uint8_t*)body.data(), body.size());
    EnsureDir(GameSaveDir());
    std::ofstream f(fs::path(Utf8ToWide(GameSavePath(fileName))), std::ios::trunc | std::ios::binary);
    if (!f) { Log("警告：无法保存游戏存档 " + fileName); return false; }
    f.write(body.data(), body.size());
    f.write((const char*)&check, sizeof(check));
    f.flush();
    return true;
}
static bool ReadGameSave(const std::string& fileName,
                         std::vector<std::pair<uint8_t, int64_t>>& ints,
                         std::vector<std::pair<uint8_t, std::string>>& strs) {
    ints.clear(); strs.clear();
    std::error_code ec;
    std::string path = GameSavePath(fileName);
    if (!fs::exists(fs::path(Utf8ToWide(path)), ec)) return false;
    uint64_t size = fs::file_size(fs::path(Utf8ToWide(path)), ec);
    if (ec || size < 16u) { Log("游戏存档长度异常：" + fileName); return false; }
    std::ifstream f(fs::path(Utf8ToWide(path)), std::ios::binary);
    if (!f) return false;
    std::string body((size_t)size - 8, 0);
    uint64_t check = 0;
    f.read(&body[0], body.size());
    f.read((char*)&check, sizeof(check));
    if (!f) return false;
    if (GetU32(body, 0) != DATA_MAGIC || GetU32(body, 4) != DATA_VERSION ||
        Fnv1a64((const uint8_t*)body.data(), body.size()) != check) {
        Log("游戏存档校验失败（疑似篡改），回退初始值：" + fileName);
        return false;
    }
    uint32_t count = GetU32(body, 8);
    size_t p = 12;
    for (uint32_t i = 0; i < count && p + 6 <= body.size(); ++i) {
        uint8_t key = (uint8_t)body[p], type = (uint8_t)body[p + 1];
        uint32_t len = GetU32(body, p + 2); p += 6;
        if (p + len > body.size()) break;
        std::string payload = body.substr(p, len); p += len;
        if (type == DT_INT && len == 8)
            ints.push_back({ key, (int64_t)DecryptScore(GetU32(payload, 0), GetU32(payload, 4)) });
        else if (type == DT_STR)
            strs.push_back({ key, StrObfuscate(payload) }); // 流异或对称可逆
    }
    return true;
}

// ---------- 计算器历史独立存档 calc_history.dat（与 data.dat 同格式 + LZSS 轻度压缩） ----------
// 与主存档同目录，外层格式与 data.dat 完全一致：
// magic("SNDT") + version + count(3) + 记录×3 + 64 位 FNV-1a 校验；
// 记录 [key:1][type:1][len:4][payload:len]，整数高低半字混淆、字符串位置派生流异或。
// 历史 JSON 先做 LZSS 轻度压缩（窗口 2048、匹配 3–34 字节），压缩不划算时原样存储；
// 解压后长度需与原始长度记录一致，且整体仍受 FNV 校验保护。
static std::string CalcHistoryPath() { return RootDir() + "/calc_history.dat"; }
enum CalcHistKey : uint8_t { CHK_RAW_SIZE = 1, CHK_METHOD = 2, CHK_DATA = 3 };

static bool LzssCompress(const std::string& in, std::string& out) {
    static const int WIN = 2048, MINM = 3, MAXM = 34, HSIZE = 4096;
    const int n = (int)in.size();
    out.clear();
    if (n >= (2 * 1024 * 1024)) return false;
    std::vector<int> head(HSIZE, -1), prev(n, -1);
    auto hash3 = [&](int i) -> int {
        return (((unsigned char)in[i] * 257u + (unsigned char)in[i + 1] * 31u +
                 (unsigned char)in[i + 2]) & (HSIZE - 1));
    };
    std::string tokens;
    size_t flagPos = 0;
    int bit = 0;
    out.push_back(0); // 首个标志位占位
    for (int i = 0; i < n; ) {
        int bestLen = 0, bestDist = 0;
        if (i + MINM <= n) {
            int h = hash3(i);
            int cand = head[h], tries = 0;
            while (cand >= 0 && i - cand <= WIN && tries < 32) {
                int lim = std::min(MAXM, n - i);
                int l = 0;
                while (l < lim && in[cand + l] == in[i + l]) ++l;
                if (l > bestLen && l >= MINM) { bestLen = l; bestDist = i - cand; }
                cand = prev[cand]; ++tries;
            }
        }
        if (i + MINM <= n) {
            int h = hash3(i);
            prev[i] = head[h]; head[h] = i;
        }
        if (bestLen >= MINM) {
            out[flagPos] = (char)((uint8_t)out[flagPos] | (1 << bit));
            uint16_t code = (uint16_t)(((bestDist - 1) << 5) | (bestLen - MINM));
            out.push_back((char)(code & 0xFF));
            out.push_back((char)((code >> 8) & 0xFF));
            i += bestLen;
        } else {
            out.push_back(in[i++]);
        }
        if (++bit == 8) { bit = 0; flagPos = out.size(); out.push_back(0); }
    }
    return out.size() < in.size();
}

static bool LzssDecompress(const std::string& in, size_t rawSize, std::string& out) {
    static const int MINM = 3;
    out.clear();
    out.reserve(rawSize);
    size_t p = 0;
    while (p < in.size()) {
        uint8_t flags = (uint8_t)in[p++];
        for (int b = 0; b < 8 && p < in.size(); ++b) {
            if (flags & (1 << b)) {
                if (p + 2 > in.size()) return false;
                uint16_t code = (uint16_t)(uint8_t)in[p] | ((uint16_t)(uint8_t)in[p + 1] << 8);
                p += 2;
                size_t dist = (size_t)(code >> 5) + 1;
                size_t len = (size_t)(code & 31) + MINM;
                if (dist > out.size() || out.size() + len > rawSize) return false;
                for (size_t k = 0; k < len; ++k) out.push_back(out[out.size() - dist]);
            } else {
                out.push_back(in[p++]);
            }
            if (out.size() > rawSize) return false;
        }
    }
    return out.size() == rawSize;
}

static void SaveCalcHistoryJson(const std::string& json) {
    std::string payload;
    int64_t method = 0;
    if (LzssCompress(json, payload)) method = 1;
    else payload = json;
    std::string rec;
    AppendIntRec(rec, (DataKey)CHK_RAW_SIZE, (int64_t)json.size());
    AppendIntRec(rec, (DataKey)CHK_METHOD, method);
    AppendStrRec(rec, (DataKey)CHK_DATA, payload);
    std::string body;
    PutU32(body, DATA_MAGIC);
    PutU32(body, DATA_VERSION);
    PutU32(body, 3);
    body += rec;
    uint64_t check = Fnv1a64((const uint8_t*)body.data(), body.size());
    std::ofstream f(fs::path(Utf8ToWide(CalcHistoryPath())), std::ios::trunc | std::ios::binary);
    if (!f) { Log("警告：无法保存计算器历史到 calc_history.dat"); return; }
    f.write(body.data(), body.size());
    f.write((const char*)&check, sizeof(check));
    f.flush();
}

static std::string LoadCalcHistoryJson() {
    std::error_code ec;
    std::string path = CalcHistoryPath();
    if (!fs::exists(fs::path(Utf8ToWide(path)), ec)) return "";
    uint64_t size = fs::file_size(fs::path(Utf8ToWide(path)), ec);
    if (ec || size < 16u) { Log("计算器历史存档长度异常，回退空历史"); return ""; }
    std::ifstream f(fs::path(Utf8ToWide(path)), std::ios::binary);
    if (!f) return "";
    std::string body((size_t)size - 8, 0);
    uint64_t check = 0;
    f.read(&body[0], body.size());
    f.read((char*)&check, sizeof(check));
    if (!f) return "";
    if (GetU32(body, 0) != DATA_MAGIC || GetU32(body, 4) != DATA_VERSION ||
        Fnv1a64((const uint8_t*)body.data(), body.size()) != check) {
        Log("计算器历史存档校验失败（疑似篡改），回退空历史");
        return "";
    }
    uint32_t count = GetU32(body, 8);
    size_t p = 12;
    int64_t rawSize = -1, method = -1;
    std::string payload;
    bool hasData = false;
    for (uint32_t i = 0; i < count && p + 6 <= body.size(); ++i) {
        uint8_t key = (uint8_t)body[p], type = (uint8_t)body[p + 1];
        uint32_t len = GetU32(body, p + 2); p += 6;
        if (p + len > body.size()) break;
        std::string v = body.substr(p, len); p += len;
        if (key == CHK_RAW_SIZE && type == DT_INT && len == 8)
            rawSize = (int64_t)DecryptScore(GetU32(v, 0), GetU32(v, 4));
        else if (key == CHK_METHOD && type == DT_INT && len == 8)
            method = (int64_t)DecryptScore(GetU32(v, 0), GetU32(v, 4));
        else if (key == CHK_DATA && type == DT_STR) {
            payload = StrObfuscate(v); hasData = true;
        }
    }
    if (!hasData || rawSize < 0 || (size_t)rawSize > (2 * 1024 * 1024)) return "";
    std::string out;
    if (method == 1) {
        if (!LzssDecompress(payload, (size_t)rawSize, out)) {
            Log("计算器历史解压失败，回退空历史");
            return "";
        }
    } else if (method == 0) {
        if (payload.size() != (size_t)rawSize) return "";
        out = payload;
    } else return "";
    return out;
}

// ---------- 24点：有解出题 + 括号表达式求值 + 存档 ----------
enum Game24Key : uint8_t { G24_BEST_STREAK = 1, G24_SOLVED = 2 };

static void LoadGame24Save() {
    std::vector<std::pair<uint8_t, int64_t>> ints;
    std::vector<std::pair<uint8_t, std::string>> strs;
    if (!ReadGameSave("game24.dat", ints, strs)) return;
    for (const auto& kv : ints) {
        if (kv.first == G24_BEST_STREAK && kv.second >= 0) g.g24BestStreak = kv.second;
        else if (kv.first == G24_SOLVED && kv.second >= 0) g.g24Solved = kv.second;
    }
}
static void SaveGame24Save() {
    WriteGameSave("game24.dat",
        { { (uint8_t)G24_BEST_STREAK, g.g24BestStreak }, { (uint8_t)G24_SOLVED, g.g24Solved } }, {});
}

struct G24Node { double v; std::string expr; };
static bool Solve24Rec(const std::vector<G24Node>& nodes, std::string& firstOp, std::string& fullExpr) {
    if (nodes.size() == 1) return std::fabs(nodes[0].v - 24.0) < 1e-6;
    int n = (int)nodes.size();
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            if (i == j) continue;
            std::vector<G24Node> rest;
            for (int k = 0; k < n; ++k) if (k != i && k != j) rest.push_back(nodes[k]);
            double a = nodes[i].v, b = nodes[j].v;
            std::string ae = nodes[i].expr, be = nodes[j].expr;
            auto tryOp = [&](double val, const std::string& e) {
                if (!std::isfinite(val)) return false;
                if (n == 2) {
                    if (std::fabs(val - 24.0) < 1e-6) { firstOp = e; fullExpr = e; return true; }
                    return false;
                }
                rest.push_back({ val, e });
                std::string fo = firstOp, fe = fullExpr;
                bool ok = Solve24Rec(rest, fo, fe);
                rest.pop_back();
                if (ok) { firstOp = fo; fullExpr = fe; }
                return ok;
            };
            if (tryOp(a + b, "(" + ae + "+" + be + ")")) return true;
            if (tryOp(a - b, "(" + ae + "-" + be + ")")) return true;
            if (tryOp(a * b, "(" + ae + "*" + be + ")")) return true;
            if (std::fabs(b) > 1e-9 && tryOp(a / b, "(" + ae + "/" + be + ")")) return true;
        }
    }
    return false;
}
static bool Solve24(const int cards[4], std::string& firstOp, std::string& fullExpr) {
    std::vector<G24Node> nodes;
    for (int i = 0; i < 4; ++i) nodes.push_back({ (double)cards[i], std::to_string(cards[i]) });
    firstOp.clear(); fullExpr.clear();
    return Solve24Rec(nodes, firstOp, fullExpr);
}
static void Make24Cards(int cards[4], std::string& firstOp) {
    std::string full;
    for (int t = 0; t < 400; ++t) {
        for (int i = 0; i < 4; ++i) cards[i] = 1 + (rand() % 13);
        if (Solve24(cards, firstOp, full)) return;
    }
    cards[0] = 3; cards[1] = 3; cards[2] = 8; cards[3] = 4; // 3*8*(4-3) 兜底
    Solve24(cards, firstOp, full);
}

static std::string Norm24Expr(const std::string& in) {
    std::string s;
    for (size_t i = 0; i < in.size(); ++i) {
        unsigned char c = (unsigned char)in[i];
        if (c == 0xC3 && i + 1 < in.size()) { // UTF-8 × / ÷
            unsigned char d = (unsigned char)in[i + 1];
            if (d == 0x97) { s += '*'; ++i; continue; }
            if (d == 0xB7) { s += '/'; ++i; continue; }
        }
        if (c == 0xE2 && i + 2 < in.size() &&
            (unsigned char)in[i + 1] == 0x88 && (unsigned char)in[i + 2] == 0x92) {
            s += '-'; i += 2; continue; // UTF-8 −
        }
        if (c == ' ' || c == '\t') continue;
        s.push_back((char)c);
    }
    return s;
}
struct G24Eval {
    const std::string& s;
    size_t p = 0;
    std::vector<double> nums;
    bool bad = false;
    bool parseExpr(double& out) {
        double a = 0, b = 0;
        if (!parseTerm(a)) return false;
        while (!bad && p < s.size() && (s[p] == '+' || s[p] == '-')) {
            char op = s[p++];
            if (!parseTerm(b)) return false;
            a = (op == '+') ? (a + b) : (a - b);
        }
        out = a; return !bad;
    }
    bool parseTerm(double& out) {
        double a = 0, b = 0;
        if (!parseFactor(a)) return false;
        while (!bad && p < s.size() && (s[p] == '*' || s[p] == '/')) {
            char op = s[p++];
            if (!parseFactor(b)) return false;
            if (op == '/' && std::fabs(b) < 1e-12) { bad = true; return false; }
            a = (op == '*') ? (a * b) : (a / b);
        }
        out = a; return !bad;
    }
    bool parseFactor(double& out) {
        if (p >= s.size()) { bad = true; return false; }
        if (s[p] == '(') {
            ++p;
            if (!parseExpr(out)) return false;
            if (p >= s.size() || s[p] != ')') { bad = true; return false; }
            ++p;
            return true;
        }
        size_t start = p;
        while (p < s.size() && (std::isdigit((unsigned char)s[p]) || s[p] == '.')) ++p;
        if (p == start) { bad = true; return false; }
        std::string num = s.substr(start, p - start);
        double v = std::atof(num.c_str());
        if (!std::isfinite(v)) { bad = true; return false; }
        nums.push_back(v);
        out = v; return true;
    }
};
static bool Same24Cards(const std::vector<double>& nums, const int cards[4]) {
    if (nums.size() != 4) return false;
    std::vector<double> a = nums, b;
    for (int i = 0; i < 4; ++i) b.push_back((double)cards[i]);
    std::sort(a.begin(), a.end()); std::sort(b.begin(), b.end());
    for (int i = 0; i < 4; ++i) if (std::fabs(a[i] - b[i]) > 1e-6) return false;
    return true;
}
static bool Eval24Expr(const std::string& raw, const int cards[4], double& result, std::string& why) {
    std::string s = Norm24Expr(raw);
    if (s.empty()) { why = "请输入算式"; return false; }
    for (char c : s) {
        if (!std::isdigit((unsigned char)c) && c != '.' && c != '+' && c != '-' &&
            c != '*' && c != '/' && c != '(' && c != ')') { why = "算式含无法识别的字符"; return false; }
    }
    G24Eval ev{ s };
    if (!ev.parseExpr(result) || ev.bad || ev.p != s.size()) { why = "算式格式不正确"; return false; }
    if (!Same24Cards(ev.nums, cards)) { why = "必须用完且仅用一次这 4 张牌"; return false; }
    return true;
}
// ---------- 24点：点击牌 → 点运算符 → 点牌，两张合一（精确分数运算） ----------
static int64_t G24Gcd(int64_t a, int64_t b) {
    if (a < 0) a = -a;
    if (b < 0) b = -b;
    while (b) { int64_t t = a % b; a = b; b = t; }
    return a ? a : 1;
}
static G24Tile G24Reduce(int64_t n, int64_t d) {
    if (d < 0) { n = -n; d = -d; }
    int64_t g = G24Gcd(n, d);
    return { n / g, d / g };
}
static std::string G24TileText(const G24Tile& t) {
    return t.den == 1 ? std::to_string(t.num) : (std::to_string(t.num) + "/" + std::to_string(t.den));
}
static std::string G24NormOp(const std::string& op) {
    if (op == "+") return "+";
    if (op == "-" || op == "−") return "−";
    if (op == "*" || op == "×") return "×";
    if (op == "/" || op == "÷") return "÷";
    return "";
}
static bool G24Combine(const G24Tile& a, const G24Tile& b, const std::string& op, G24Tile& out, std::string& why) {
    if (op == "+") out = G24Reduce(a.num * b.den + b.num * a.den, a.den * b.den);
    else if (op == "−") out = G24Reduce(a.num * b.den - b.num * a.den, a.den * b.den);
    else if (op == "×") out = G24Reduce(a.num * b.num, a.den * b.den);
    else if (op == "÷") {
        if (b.num == 0) { why = "不能除以 0"; return false; }
        out = G24Reduce(a.num * b.den, a.den * b.num);
    } else { why = "未知运算符"; return false; }
    return true;
}
static void RenderGame24(const std::string& feedback, bool ok, const std::string& hint, bool deal = false) {
    std::string tiles = "[";
    for (size_t i = 0; i < g.g24Tiles.size(); ++i) {
        if (i) tiles += ",";
        tiles += "{\"n\":" + std::to_string(g.g24Tiles[i].num) +
            ",\"d\":" + std::to_string(g.g24Tiles[i].den) +
            ",\"t\":\"" + G24TileText(g.g24Tiles[i]) + "\"}";
    }
    tiles += "]";
    Render("{\"cmd\":\"game24\",\"tiles\":" + tiles +
        ",\"selected\":" + std::to_string(g.g24Selected) +
        ",\"op\":\"" + JsonEscape(g.g24Op) + "\"" +
        ",\"canSubmit\":" + std::string(g.g24Tiles.size() == 1 ? "true" : "false") +
        ",\"deal\":" + std::string(deal ? "true" : "false") +
        ",\"streak\":" + std::to_string(g.g24Streak) +
        ",\"bestStreak\":" + std::to_string(g.g24BestStreak) +
        ",\"solved\":" + std::to_string(g.g24Solved) +
        ",\"feedback\":\"" + JsonEscape(feedback) + "\"" +
        ",\"ok\":" + std::string(ok ? "true" : "false") +
        ",\"hint\":\"" + JsonEscape(hint) + "\"}");
}
// 主窗口游戏入口卡片同步 24点 存档摘要
static void RenderGame24Meta() {
    Render("{\"cmd\":\"game24Meta\",\"bestStreak\":" + std::to_string(g.g24BestStreak) +
        ",\"solved\":" + std::to_string(g.g24Solved) + "}");
}
static void G24PushHistory() {
    g.g24History.push_back({ g.g24Tiles, g.g24Selected, g.g24Op });
    if (g.g24History.size() > 100) g.g24History.erase(g.g24History.begin());
}
static void Game24InitTiles() {
    g.g24Tiles.clear();
    for (int i = 0; i < 4; ++i) g.g24Tiles.push_back({ g.g24Cards[i], 1 });
    g.g24Selected = -1;
    g.g24Op.clear();
    g.g24History.clear();
}
// 点牌：选第一张 / 换第一张 / 与运算符配对后合并两张牌
static void Game24Pick(int idx) {
    if (!g.g24Active || idx < 0 || idx >= (int)g.g24Tiles.size()) return;
    if (g.g24Selected == -1 || g.g24Op.empty()) {
        G24PushHistory();
        g.g24Selected = (g.g24Selected == idx) ? -1 : idx; // 再次点击同一张牌取消选中
        g.g24Op.clear();
        RenderGame24("", false, g.g24Hint);
        return;
    }
    int a = g.g24Selected, b = idx;
    if (a == b) { RenderGame24("✗ 请点选另一张牌进行运算", false, g.g24Hint); return; }
    G24Tile res;
    std::string why;
    if (!G24Combine(g.g24Tiles[a], g.g24Tiles[b], g.g24Op, res, why)) {
        RenderGame24("✗ " + why, false, g.g24Hint);
        return;
    }
    G24PushHistory();
    int hi = std::max(a, b), lo = std::min(a, b);
    g.g24Tiles.erase(g.g24Tiles.begin() + hi);
    g.g24Tiles.erase(g.g24Tiles.begin() + lo);
    g.g24Tiles.insert(g.g24Tiles.begin() + lo, res);
    g.g24Selected = -1;
    g.g24Op.clear();
    // 不显示计算过程；合并结果直接在结果牌上呈现
    RenderGame24(g.g24Tiles.size() == 1 ? "已合并为 1 张，点「提交」判定" : "", false, g.g24Hint);
}
static void Game24SetOp(const std::string& rawOp) {
    if (!g.g24Active) return;
    std::string op = G24NormOp(rawOp);
    if (op.empty()) return;
    if (g.g24Selected < 0 || g.g24Selected >= (int)g.g24Tiles.size()) {
        RenderGame24("✗ 请先点选第一张牌", false, g.g24Hint);
        return;
    }
    G24PushHistory();
    g.g24Op = op;
    RenderGame24("", false, g.g24Hint);
}
static void Game24Undo() {
    if (!g.g24Active) return;
    if (g.g24History.empty()) { RenderGame24("没有可撤回的操作", false, g.g24Hint); return; }
    G24Snapshot s = g.g24History.back();
    g.g24History.pop_back();
    g.g24Tiles = s.tiles; g.g24Selected = s.selected; g.g24Op = s.op;
    RenderGame24("已撤回上一步", false, g.g24Hint);
}
static void Game24Reset() {
    if (!g.g24Active) return;
    Game24InitTiles();
    RenderGame24("已复位到初始牌面", false, g.g24Hint);
}
static bool Game24IsSolved() {
    // 用 num == 24 * den 判定，兼容尚未约分的有理数结果
    return g.g24Tiles.size() == 1 && g.g24Tiles[0].num == 24 * g.g24Tiles[0].den;
}
static void Game24NewRound(const std::string& feedback, bool ok) {
    std::string firstOp;
    Make24Cards(g.g24Cards, firstOp);
    g.g24Hint = "";
    g.g24HintUsed = false;
    Game24InitTiles();
    RenderGame24(feedback, ok, "", true); // 仅新一局发牌时播放入场动效
}

// ---------- 贪吃蛇：消耗积分区首发，按 1 积分 = 1 秒扣费 ----------
// 逻辑、碰撞、扣费与存档全在 C++；前端只按 snake 指令增量渲染棋盘。
// 存档 game_saves/gamesnake.dat 与 data.dat / game24.dat 完全同格式；
// 除历史纪录外，还以字符串记录保存「未死亡残局」，供退出/离开页面后恢复。
enum SnakeKey : uint8_t {
    SNAKE_BEST_SCORE = 1, SNAKE_BEST_LEN = 2, SNAKE_GAMES = 3,
    SNAKE_RESUME = 20 // 字符串记录：未死亡残局序列化
};
static const int SNAKE_TIMER = 7; // 100ms：同时驱动步进与整秒扣费（避开 2/3/4/5/6）
static const int SNAKE_TICK_MS = 100;

static bool SnakeParseInt(const std::string& s, int64_t& out) {
    if (s.empty()) return false;
    try {
        size_t pos = 0;
        long long v = std::stoll(s, &pos);
        if (pos != s.size()) return false;
        out = (int64_t)v;
        return true;
    } catch (...) { return false; }
}
// 残局序列化：v1|dir|pendingDir|score|spentSec|startScore|stepAcc|secAcc|foodX|foodY|paused|x,y;x,y;...
static std::string SnakeEncodeResume() {
    std::string s = "1|" + std::to_string(g.snakeDir) + "|" + std::to_string(g.snakePendingDir) +
        "|" + std::to_string(g.snakeScore) + "|" + std::to_string(g.snakeSpentSec) +
        "|" + std::to_string(g.snakeStartScore) + "|" + std::to_string(g.snakeStepAcc) +
        "|" + std::to_string(g.snakeSecAcc) + "|" + std::to_string(g.snakeFood.first) +
        "|" + std::to_string(g.snakeFood.second) + "|" + (g.snakePaused ? "1" : "0") + "|";
    for (size_t i = 0; i < g.snakeBody.size(); ++i) {
        if (i) s += ";";
        s += std::to_string(g.snakeBody[i].first) + "," + std::to_string(g.snakeBody[i].second);
    }
    return s;
}
struct SnakeResume {
    int dir = 1, pendingDir = 1, score = 0, stepAcc = 0, secAcc = 0;
    int64_t spentSec = 0, startScore = 0;
    std::pair<int, int> food = { -1, -1 };
    bool paused = false;
    std::vector<std::pair<int, int>> body;
};
static bool SnakeDecodeResume(const std::string& raw, SnakeResume& r) {
    std::vector<std::string> f;
    size_t p = 0;
    while (true) {
        size_t q = raw.find('|', p);
        if (q == std::string::npos) { f.push_back(raw.substr(p)); break; }
        f.push_back(raw.substr(p, q - p)); p = q + 1;
    }
    if (f.size() != 12 || f[0] != "1") return false;
    int64_t vDir, vPend, vScore, vSpent, vStart, vStepAcc, vSecAcc, vFx, vFy, vPaused;
    if (!SnakeParseInt(f[1], vDir) || !SnakeParseInt(f[2], vPend) ||
        !SnakeParseInt(f[3], vScore) || !SnakeParseInt(f[4], vSpent) ||
        !SnakeParseInt(f[5], vStart) || !SnakeParseInt(f[6], vStepAcc) ||
        !SnakeParseInt(f[7], vSecAcc) || !SnakeParseInt(f[8], vFx) ||
        !SnakeParseInt(f[9], vFy) || !SnakeParseInt(f[10], vPaused)) return false;
    if (vDir < 0 || vDir > 3 || vPend < 0 || vPend > 3) return false;
    if (vScore < 0 || vScore > SNAKE_W * SNAKE_H || vSpent < 0 || vStart < 1) return false;
    if (vStepAcc < 0 || vStepAcc >= 160 || vSecAcc < 0 || vSecAcc >= 1000) return false;
    if (vPaused != 0 && vPaused != 1) return false;
    if (vFx == -1 || vFy == -1) {
        if (vFx != -1 || vFy != -1) return false;
    } else if (vFx < 0 || vFx >= SNAKE_W || vFy < 0 || vFy >= SNAKE_H) return false;
    size_t bp = 0;
    if (f[11].empty()) return false;
    while (bp <= f[11].size()) {
        size_t q = f[11].find(';', bp);
        std::string item = (q == std::string::npos) ? f[11].substr(bp) : f[11].substr(bp, q - bp);
        size_t comma = item.find(',');
        if (comma == std::string::npos) return false;
        int64_t x, y;
        if (!SnakeParseInt(item.substr(0, comma), x) || !SnakeParseInt(item.substr(comma + 1), y)) return false;
        if (x < 0 || x >= SNAKE_W || y < 0 || y >= SNAKE_H) return false;
        for (const auto& c : r.body) if (c.first == x && c.second == y) return false;
        r.body.push_back({ (int)x, (int)y });
        if (q == std::string::npos) break;
        bp = q + 1;
    }
    if (r.body.size() > (size_t)(SNAKE_W * SNAKE_H)) return false;
    for (size_t i = 1; i < r.body.size(); ++i) {
        if (std::abs(r.body[i].first - r.body[i - 1].first) +
            std::abs(r.body[i].second - r.body[i - 1].second) != 1) return false;
    }
    if (vFx >= 0) {
        for (const auto& c : r.body) if (c.first == vFx && c.second == vFy) return false;
    }
    r.dir = (int)vDir; r.pendingDir = (int)vPend; r.score = (int)vScore;
    r.spentSec = vSpent; r.startScore = vStart; r.stepAcc = (int)vStepAcc; r.secAcc = (int)vSecAcc;
    r.food = { (int)vFx, (int)vFy }; r.paused = (vPaused == 1);
    return true;
}
static void LoadSnakeSave() {
    std::vector<std::pair<uint8_t, int64_t>> ints;
    std::vector<std::pair<uint8_t, std::string>> strs;
    g.snakeResumeData.clear();
    if (!ReadGameSave("gamesnake.dat", ints, strs)) return;
    for (const auto& kv : ints) {
        if (kv.first == SNAKE_BEST_SCORE && kv.second >= 0) g.snakeBestScore = kv.second;
        else if (kv.first == SNAKE_BEST_LEN && kv.second >= 0) g.snakeBestLen = kv.second;
        else if (kv.first == SNAKE_GAMES && kv.second >= 0) g.snakeGames = kv.second;
    }
    for (const auto& kv : strs) if (kv.first == SNAKE_RESUME) g.snakeResumeData = kv.second;
}
static void SaveSnakeSave() {
    std::vector<std::pair<uint8_t, std::string>> strs;
    if (!g.snakeResumeData.empty()) strs.push_back({ (uint8_t)SNAKE_RESUME, g.snakeResumeData });
    WriteGameSave("gamesnake.dat",
        { { (uint8_t)SNAKE_BEST_SCORE, g.snakeBestScore },
          { (uint8_t)SNAKE_BEST_LEN, g.snakeBestLen },
          { (uint8_t)SNAKE_GAMES, g.snakeGames } }, strs);
}
// 保存未死亡残局；死亡/积分耗尽时清空，game_saves/gamesnake.dat 中不再保留残局记录
static void SnakeSaveResume() {
    if (g.snakeOver || !g.snakeActive || g.score <= 0 || g.snakeBody.empty()) {
        g.snakeResumeData.clear();
        SaveSnakeSave();
        return;
    }
    g.snakeResumeData = SnakeEncodeResume();
    SaveSnakeSave();
}
static void SnakeClearResume() {
    if (g.snakeResumeData.empty()) return;
    g.snakeResumeData.clear();
    SaveSnakeSave();
}
static void SnakeValidateResumeOnLoad() {
    if (g.snakeResumeData.empty()) return;
    SnakeResume r;
    if (g.score <= 0 || !SnakeDecodeResume(g.snakeResumeData, r)) {
        Log("贪吃蛇：残局无效或积分不足，已清除");
        SnakeClearResume();
    }
}
// 入口卡片摘要与「积分 > 0 才能开始」状态
static void RenderSnakeMeta() {
    Render("{\"cmd\":\"snakeMeta\",\"bestScore\":" + std::to_string(g.snakeBestScore) +
        ",\"bestLen\":" + std::to_string(g.snakeBestLen) +
        ",\"hasResume\":" + std::string(!g.snakeResumeData.empty() ? "true" : "false") +
        ",\"canStart\":" + std::string(g.score > 0 ? "true" : "false") + "}");
}
static std::string SnakeStateName() {
    if (g.snakeOver) return "over";
    if (g.snakePaused) return "paused";
    if (g.snakeActive) return "playing";
    return "nofunds";
}
static void RenderSnake() {
    std::string body = "[";
    for (size_t i = 0; i < g.snakeBody.size(); ++i) {
        if (i) body += ",";
        body += "[" + std::to_string(g.snakeBody[i].first) + "," + std::to_string(g.snakeBody[i].second) + "]";
    }
    body += "]";
    std::string food = "[" + std::to_string(g.snakeFood.first) + "," + std::to_string(g.snakeFood.second) + "]";
    Render("{\"cmd\":\"snake\",\"w\":" + std::to_string(SNAKE_W) +
        ",\"h\":" + std::to_string(SNAKE_H) +
        ",\"body\":" + body +
        ",\"food\":" + food +
        ",\"score\":" + std::to_string(g.snakeScore) +
        ",\"len\":" + std::to_string(g.snakeBody.size()) +
        ",\"time\":" + std::to_string(g.score > 0 ? g.score : 0) +
        ",\"startScore\":" + std::to_string(g.snakeStartScore) +
        ",\"spent\":" + std::to_string(g.snakeSpentSec) +
        ",\"bestScore\":" + std::to_string(g.snakeBestScore) +
        ",\"bestLen\":" + std::to_string(g.snakeBestLen) +
        ",\"state\":\"" + SnakeStateName() + "\"" +
        ",\"reason\":\"" + JsonEscape(g.snakeOverReason) + "\"}");
}
static void SnakeSpawnFood() {
    std::vector<std::pair<int, int>> freeCells;
    for (int y = 0; y < SNAKE_H; ++y) {
        for (int x = 0; x < SNAKE_W; ++x) {
            bool used = false;
            for (const auto& c : g.snakeBody) if (c.first == x && c.second == y) { used = true; break; }
            if (!used) freeCells.push_back({ x, y });
        }
    }
    if (freeCells.empty()) { g.snakeFood = { -1, -1 }; return; }
    g.snakeFood = freeCells[rand() % (int)freeCells.size()];
}
static void SnakeStop() {
    if (g_hwnd) KillTimer(g_hwnd, SNAKE_TIMER);
    g.snakeActive = false;
    g.snakePaused = false;
}
static void SnakeEnd(const std::string& reason) {
    SnakeStop();
    g.snakeOver = true;
    g.snakeOverReason = reason;
    if (g.snakeScore > g.snakeBestScore) g.snakeBestScore = g.snakeScore;
    if ((int64_t)g.snakeBody.size() > g.snakeBestLen) g.snakeBestLen = (int64_t)g.snakeBody.size();
    g.snakeResumeData.clear(); // 已死亡/结算，清除未死亡残局
    SaveSnakeSave();
    Log("贪吃蛇：本局结束（" + reason + "），得分 " + std::to_string(g.snakeScore) +
        "，消耗 " + std::to_string(g.snakeSpentSec) + " 积分，剩余 " + std::to_string(g.score));
    RenderSnake();
    RenderSnakeMeta();
}
static void SnakeStep() {
    if (!g.snakeActive || g.snakePaused) return;
    // 应用缓冲方向（禁止 180° 掉头）
    if (g.snakePendingDir != g.snakeDir && (g.snakePendingDir + 2) % 4 != g.snakeDir)
        g.snakeDir = g.snakePendingDir;
    static const int dx[4] = { 0, 1, 0, -1 };
    static const int dy[4] = { -1, 0, 1, 0 };
    std::pair<int, int> head = { g.snakeBody[0].first + dx[g.snakeDir],
                                 g.snakeBody[0].second + dy[g.snakeDir] };
    if (head.first < 0 || head.first >= SNAKE_W || head.second < 0 || head.second >= SNAKE_H) {
        SnakeEnd("撞到边界，本局结束");
        return;
    }
    bool eat = (head.first == g.snakeFood.first && head.second == g.snakeFood.second);
    // 未吃到食物时蛇尾会同步腾空，不算撞到自己
    size_t limit = eat ? g.snakeBody.size() : (g.snakeBody.size() > 1 ? g.snakeBody.size() - 1 : 0);
    for (size_t i = 0; i < limit; ++i) {
        if (g.snakeBody[i] == head) { SnakeEnd("撞到自己，本局结束"); return; }
    }
    g.snakeBody.insert(g.snakeBody.begin(), head);
    if (eat) {
        g.snakeScore++;
        if (g.snakeScore > g.snakeBestScore) g.snakeBestScore = g.snakeScore;
        if ((int64_t)g.snakeBody.size() > g.snakeBestLen) g.snakeBestLen = (int64_t)g.snakeBody.size();
        SnakeSpawnFood();
        if (g.snakeFood.first < 0) { SnakeEnd("填满棋盘，完美通关！"); return; }
    } else {
        g.snakeBody.pop_back();
    }
    SnakeSaveResume(); // 未死亡残局实时落盘 game_saves/gamesnake.dat
    RenderSnake();
}
static void SnakeTick() {
    if (!g.snakeActive || g.snakePaused || g.currentPage != "game-snake") { SnakeStop(); return; }
    // 整秒扣费：1 积分 = 1 秒；扣到 0 立即结束，绝不倒扣成负数
    g.snakeSecAcc += SNAKE_TICK_MS;
    while (g.snakeSecAcc >= 1000) {
        g.snakeSecAcc -= 1000;
        if (g.score > 0) { g.score -= 1; g.snakeSpentSec++; RenderScore(); }
        if (g.score <= 0) { SnakeEnd("积分已耗尽，本局结束"); return; }
    }
    if (g.snakeSecAcc == 0) SnakeSaveResume(); // 整秒扣费后立即同步残局，保证与 data.dat 一致
    // 步进间隔随吃到的食物略微加快，下限 80ms
    int stepMs = std::max(80, 160 - g.snakeScore * 6);
    g.snakeStepAcc += SNAKE_TICK_MS;
    if (g.snakeStepAcc >= stepMs) {
        g.snakeStepAcc = 0;
        SnakeStep();
    } else {
        RenderSnake(); // 仅刷新倒计时
    }
}
static void SnakeStart() {
    if (g.score <= 0) {
        SnakeStop();
        g.snakeOver = true;
        g.snakeOverReason = "积分不足，无法开始游戏（需要积分 > 0）";
        RenderSnake();
        RenderSnakeMeta();
        return;
    }
    SnakeStop();
    g.snakeBody.clear();
    int cy = SNAKE_H / 2, cx = SNAKE_W / 2;
    g.snakeBody.push_back({ cx, cy });
    g.snakeBody.push_back({ cx - 1, cy });
    g.snakeBody.push_back({ cx - 2, cy });
    g.snakeDir = 1; g.snakePendingDir = 1;
    g.snakeScore = 0; g.snakeStepAcc = 0; g.snakeSecAcc = 0; g.snakeSpentSec = 0;
    g.snakeStartScore = g.score;
    g.snakeOver = false; g.snakeOverReason.clear();
    g.snakeGames++;
    SnakeSpawnFood();
    g.snakeActive = true;
    g.snakePaused = false;
    if (g_hwnd) SetTimer(g_hwnd, SNAKE_TIMER, SNAKE_TICK_MS, nullptr);
    SnakeSaveResume();
    Log("贪吃蛇：开始新一局，当前积分 " + std::to_string(g.score) + "（可玩 " + std::to_string(g.score) + " 秒）");
    RenderSnake();
    RenderSnakeMeta();
}
// 从 game_saves/gamesnake.dat 恢复上次未死亡残局（按 1 积分 = 1 秒继续扣费，不重复开局计数）
static bool SnakeRestoreResume() {
    SnakeResume r;
    if (g.score <= 0 || !SnakeDecodeResume(g.snakeResumeData, r)) {
        SnakeClearResume();
        return false;
    }
    SnakeStop();
    g.snakeBody = r.body;
    g.snakeFood = r.food;
    g.snakeDir = r.dir;
    g.snakePendingDir = r.pendingDir;
    g.snakeScore = r.score;
    g.snakeSpentSec = r.spentSec;
    g.snakeStartScore = r.startScore;
    g.snakeStepAcc = r.stepAcc;
    g.snakeSecAcc = r.secAcc;
    g.snakeOver = false;
    g.snakeOverReason.clear();
    g.snakeActive = true;
    g.snakePaused = r.paused;
    if (!g.snakePaused && g_hwnd) SetTimer(g_hwnd, SNAKE_TIMER, SNAKE_TICK_MS, nullptr);
    Log("贪吃蛇：恢复未死亡残局，得分 " + std::to_string(g.snakeScore) +
        "，已消耗 " + std::to_string(g.snakeSpentSec) + " 积分，剩余 " + std::to_string(g.score) + " 秒" +
        (g.snakePaused ? "（保持暂停）" : ""));
    RenderSnake();
    RenderSnakeMeta();
    return true;
}
static void SnakeSetDir(const std::string& dir) {
    if (!g.snakeActive || g.snakePaused || g.snakeOver) return;
    int nd = -1;
    if (dir == "up") nd = 0;
    else if (dir == "right") nd = 1;
    else if (dir == "down") nd = 2;
    else if (dir == "left") nd = 3;
    if (nd < 0) return;
    // 与当前行进方向相反的输入直接忽略，避免原地掉头自杀
    if ((nd + 2) % 4 != g.snakeDir) g.snakePendingDir = nd;
}
static void SnakeTogglePause() {
    if (!g.snakeActive || g.snakeOver) return;
    if (g.snakePaused) {
        g.snakePaused = false;
        if (g_hwnd) SetTimer(g_hwnd, SNAKE_TIMER, SNAKE_TICK_MS, nullptr);
        Log("贪吃蛇：继续（恢复计时）");
    } else {
        g.snakePaused = true;
        if (g_hwnd) KillTimer(g_hwnd, SNAKE_TIMER); // 暂停立即停表，不扣积分
        Log("贪吃蛇：暂停（已停表）");
    }
    SnakeSaveResume(); // 暂停/继续状态也写入残局，重启后保持一致
    RenderSnake();
}

// ---------- 跟随贪吃蛇：消耗积分区第二款，鼠标引导蛇头持续前进 ----------
// 与经典贪吃蛇同样按 1 积分 = 1 秒扣费、积分 ≤ 0 不可开始、吃食物不返还积分不加时；
// 蛇恒速前进不吸附停顿，越过鼠标即平滑掉头，边界反弹，咬到自己判负；
// 残局（未结束且积分 > 0）存 game_saves/gamesnakemouse.dat。
enum FsKey : uint8_t { FS_BEST_SCORE = 1, FS_BEST_LEN = 2, FS_GAMES = 3, FS_RESUME = 20 };
static const int FS_TIMER = 8; // 50ms：驱动平滑跟随与整秒扣费（避开既有定时器 ID）
static const int FS_TICK_MS = 50;
static const double FS_GAP = 12.0;    // 蛇身节点间距
static const double FS_SPEED = 145.0;     // 恒定前进速度 px/s（随本局得分略增，绝不为 0）
static const double FS_TURN_SEEK = 5.0;   // 追击转向角速度 rad/s（转弯半径约 29px）
static const double FS_TURN_BACK = 10.0;  // 掉头角速度 rad/s（紧凑 U 型，半径约 14.5px）
static const double FS_OVER = 18.0;       // 越过鼠标的判定距离
static const double FS_MARGIN = 9.0;      // 边界反弹边距（与蛇头半径相当）
static const double FS_SELF_R = 11.0;     // 自撞判定距离
static const int FS_SELF_SKIP = 5;        // 自撞判定时跳过紧邻蛇头的前几节

static std::string FsNum(double v) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%.2f", v);
    return std::string(buf);
}
static bool FsParseNum(const std::string& s, double& out) {
    if (s.empty()) return false;
    try {
        size_t pos = 0;
        double v = std::stod(s, &pos);
        if (pos != s.size() || !std::isfinite(v)) return false;
        out = v;
        return true;
    } catch (...) { return false; }
}
static void FsSampleBody() {
    g.fsBody.clear();
    if (g.fsTrail.empty()) return;
    g.fsBody.push_back(g.fsTrail[0]);
    double acc = 0.0;
    for (size_t i = 1; i < g.fsTrail.size() && (int)g.fsBody.size() < g.fsBodyLen; ++i) {
        double dx = g.fsTrail[i].first - g.fsTrail[i - 1].first;
        double dy = g.fsTrail[i].second - g.fsTrail[i - 1].second;
        double d = std::sqrt(dx * dx + dy * dy);
        if (d < 1e-6) continue;
        double pos = FS_GAP - acc;
        while (pos <= d && (int)g.fsBody.size() < g.fsBodyLen) {
            double t = pos / d;
            g.fsBody.push_back({ g.fsTrail[i - 1].first + dx * t,
                                 g.fsTrail[i - 1].second + dy * t });
            pos += FS_GAP;
        }
        acc = std::max(0.0, d - (pos - FS_GAP));
    }
    while ((int)g.fsBody.size() < g.fsBodyLen) g.fsBody.push_back(g.fsBody.back());
}
static void FsInitTrail() {
    g.fsTrail.clear();
    for (int i = 0; i < 40; ++i)
        g.fsTrail.push_back({ FS_W / 2.0 - i * 4.0, FS_H / 2.0 });
    FsSampleBody();
}
static void FsSpawnFood() {
    for (int tries = 0; tries < 200; ++tries) {
        double x = 24 + (double)(rand() % (FS_W - 48));
        double y = 24 + (double)(rand() % (FS_H - 48));
        bool ok = true;
        for (const auto& c : g.fsBody) {
            double dx = c.first - x, dy = c.second - y;
            if (dx * dx + dy * dy < 24 * 24) { ok = false; break; }
        }
        if (ok) { g.fsFood = { x, y }; return; }
    }
    g.fsFood = { 24 + (double)(rand() % (FS_W - 48)), 24 + (double)(rand() % (FS_H - 48)) };
}
static void LoadFsSave() {
    std::vector<std::pair<uint8_t, int64_t>> ints;
    std::vector<std::pair<uint8_t, std::string>> strs;
    g.fsResumeData.clear();
    if (!ReadGameSave("gamesnakemouse.dat", ints, strs)) return;
    for (const auto& kv : ints) {
        if (kv.first == FS_BEST_SCORE && kv.second >= 0) g.fsBestScore = kv.second;
        else if (kv.first == FS_BEST_LEN && kv.second >= 0) g.fsBestLen = kv.second;
        else if (kv.first == FS_GAMES && kv.second >= 0) g.fsGames = kv.second;
    }
    for (const auto& kv : strs) if (kv.first == FS_RESUME) g.fsResumeData = kv.second;
}
static void SaveFsSave() {
    std::vector<std::pair<uint8_t, std::string>> strs;
    if (!g.fsResumeData.empty()) strs.push_back({ (uint8_t)FS_RESUME, g.fsResumeData });
    WriteGameSave("gamesnakemouse.dat",
        { { (uint8_t)FS_BEST_SCORE, g.fsBestScore },
          { (uint8_t)FS_BEST_LEN, g.fsBestLen },
          { (uint8_t)FS_GAMES, g.fsGames } }, strs);
}
// 残局格式：1|tx,ty|fx,fy|score|bodyLen|spent|start|acc|paused|n|x,y;x,y;...
static std::string FsEncodeResume() {
    std::string s = "1|" + FsNum(g.fsTarget.first) + "," + FsNum(g.fsTarget.second) +
        "|" + FsNum(g.fsFood.first) + "," + FsNum(g.fsFood.second) +
        "|" + std::to_string(g.fsScore) + "|" + std::to_string(g.fsBodyLen) +
        "|" + std::to_string(g.fsSpentSec) + "|" + std::to_string(g.fsStartScore) +
        "|" + std::to_string(g.fsAccMs) + "|" + (g.fsPaused ? "1" : "0") +
        "|" + std::to_string(g.fsTrail.size()) + "|";
    for (size_t i = 0; i < g.fsTrail.size(); ++i) {
        if (i) s += ";";
        s += FsNum(g.fsTrail[i].first) + "," + FsNum(g.fsTrail[i].second);
    }
    return s;
}
static bool FsDecodeResume(const std::string& raw) {
    std::vector<std::string> f;
    size_t p = 0;
    while (true) {
        size_t q = raw.find('|', p);
        if (q == std::string::npos) { f.push_back(raw.substr(p)); break; }
        f.push_back(raw.substr(p, q - p)); p = q + 1;
    }
    if (f.size() != 11 || f[0] != "1") return false;
    double tx, ty, fx, fy;
    size_t c1 = f[1].find(','), c2 = f[2].find(',');
    if (c1 == std::string::npos || c2 == std::string::npos) return false;
    if (!FsParseNum(f[1].substr(0, c1), tx) || !FsParseNum(f[1].substr(c1 + 1), ty)) return false;
    if (!FsParseNum(f[2].substr(0, c2), fx) || !FsParseNum(f[2].substr(c2 + 1), fy)) return false;
    if (tx < 0 || tx > FS_W || ty < 0 || ty > FS_H) return false;
    if (!(fx == -1 && fy == -1) && (fx < 0 || fx > FS_W || fy < 0 || fy > FS_H)) return false;
    int64_t score, len, spent, start, acc, paused, count;
    if (!SnakeParseInt(f[3], score) || !SnakeParseInt(f[4], len) ||
        !SnakeParseInt(f[5], spent) || !SnakeParseInt(f[6], start) ||
        !SnakeParseInt(f[7], acc) || !SnakeParseInt(f[8], paused) ||
        !SnakeParseInt(f[9], count)) return false;
    if (score < 0 || score > 100000 || len < 1 || len > 20000 || spent < 0 || start < 1 ||
        acc < 0 || acc >= 1000 || (paused != 0 && paused != 1) || count < 1 || count > 100000) return false;
    std::vector<std::pair<double, double>> trail;
    size_t bp = 0;
    if (f[10].empty()) return false;
    while (bp <= f[10].size()) {
        size_t q = f[10].find(';', bp);
        std::string item = (q == std::string::npos) ? f[10].substr(bp) : f[10].substr(bp, q - bp);
        size_t comma = item.find(',');
        if (comma == std::string::npos) return false;
        double x, y;
        if (!FsParseNum(item.substr(0, comma), x) || !FsParseNum(item.substr(comma + 1), y)) return false;
        if (x < 0 || x > FS_W || y < 0 || y > FS_H) return false;
        trail.push_back({ x, y });
        if (q == std::string::npos) break;
        bp = q + 1;
    }
    if ((int64_t)trail.size() != count) return false;
    g.fsTarget = { tx, ty }; g.fsFood = { fx, fy };
    g.fsScore = (int)score; g.fsBodyLen = (int)len;
    g.fsSpentSec = spent; g.fsStartScore = start; g.fsAccMs = (int)acc;
    g.fsPaused = (paused == 1);
    g.fsTrail = trail;
    FsSampleBody();
    return true;
}
static void FsSaveResume() {
    if (g.fsOver || !g.fsActive || g.score <= 0 || g.fsTrail.empty()) {
        g.fsResumeData.clear();
        SaveFsSave();
        return;
    }
    g.fsResumeData = FsEncodeResume();
    SaveFsSave();
}
static void FsClearResume() {
    if (g.fsResumeData.empty()) return;
    g.fsResumeData.clear();
    SaveFsSave();
}
static void FsValidateResumeOnLoad() {
    if (g.fsResumeData.empty()) return;
    if (g.score <= 0 || !FsDecodeResume(g.fsResumeData)) {
        Log("跟随贪吃蛇：残局无效或积分不足，已清除");
        FsClearResume();
    }
}
static void RenderFsMeta() {
    Render("{\"cmd\":\"fsMeta\",\"bestScore\":" + std::to_string(g.fsBestScore) +
        ",\"bestLen\":" + std::to_string(g.fsBestLen) +
        ",\"hasResume\":" + std::string(!g.fsResumeData.empty() ? "true" : "false") +
        ",\"canStart\":" + std::string(g.score > 0 ? "true" : "false") + "}");
}
static std::string FsStateName() {
    if (g.fsOver) return "over";
    if (g.fsPaused) return "paused";
    if (g.fsActive) return "playing";
    return "nofunds";
}
static void RenderFollowSnake() {
    std::string body = "[";
    for (size_t i = 0; i < g.fsBody.size(); ++i) {
        if (i) body += ",";
        body += "[" + FsNum(g.fsBody[i].first) + "," + FsNum(g.fsBody[i].second) + "]";
    }
    body += "]";
    Render("{\"cmd\":\"followSnake\",\"w\":" + std::to_string(FS_W) +
        ",\"h\":" + std::to_string(FS_H) +
        ",\"body\":" + body +
        ",\"food\":[" + FsNum(g.fsFood.first) + "," + FsNum(g.fsFood.second) + "]" +
        ",\"score\":" + std::to_string(g.fsScore) +
        ",\"len\":" + std::to_string(g.fsBodyLen) +
        ",\"time\":" + std::to_string(g.score > 0 ? g.score : 0) +
        ",\"startScore\":" + std::to_string(g.fsStartScore) +
        ",\"spent\":" + std::to_string(g.fsSpentSec) +
        ",\"bestScore\":" + std::to_string(g.fsBestScore) +
        ",\"bestLen\":" + std::to_string(g.fsBestLen) +
        ",\"state\":\"" + FsStateName() + "\"" +
        ",\"reason\":\"" + JsonEscape(g.fsOverReason) + "\"}");
}
static void FsStop() {
    if (g_hwnd) KillTimer(g_hwnd, FS_TIMER);
    g.fsActive = false;
    g.fsPaused = false;
    g.fsTurningBack = false;
    g.fsTurnAcc = 0.0;
}
static void FsEnd(const std::string& reason) {
    FsStop();
    g.fsOver = true;
    g.fsOverReason = reason;
    if ((int64_t)g.fsScore > g.fsBestScore) g.fsBestScore = g.fsScore;
    if ((int64_t)g.fsBodyLen > g.fsBestLen) g.fsBestLen = g.fsBodyLen;
    g.fsResumeData.clear(); // 本局已结束，清除残局
    SaveFsSave();
    Log("跟随贪吃蛇：本局结束（" + reason + "），得分 " + std::to_string(g.fsScore) +
        "，消耗 " + std::to_string(g.fsSpentSec) + " 积分，剩余 " + std::to_string(g.score));
    RenderFollowSnake();
    RenderFsMeta();
}
static void FsStepPhysics(int dtMs) {
    if (!g.fsActive || g.fsPaused || g.fsTrail.empty()) return;
    double dt = std::max(1, dtMs) / 1000.0;
    double speed = std::min(240.0, FS_SPEED + g.fsScore * 4.0);
    double step = speed * dt; // 恒定步长：蛇一直前进，绝不吸附到鼠标后停下
    double hx = g.fsTrail[0].first, hy = g.fsTrail[0].second;
    double dx = g.fsTarget.first - hx, dy = g.fsTarget.second - hy;
    double dist = std::sqrt(dx * dx + dy * dy);
    double ux = g.fsDir.first, uy = g.fsDir.second;

    // 越过鼠标即锁定一侧完成紧凑半圈掉头，期间不受鼠标微动干扰（彻底消除转向抽搐）
    double ang = 0.0;
    if (dist > 1e-6) {
        double tx = dx / dist, ty = dy / dist;
        double dot = ux * tx + uy * ty;
        double cross = ux * ty - uy * tx;
        if (!g.fsTurningBack && dot < -0.15 && dist > FS_OVER) {
            g.fsTurningBack = true;
            g.fsTurnAcc = 0.0;
            g.fsTurnSide = (cross >= 0.0) ? 1 : -1;
        }
        if (g.fsTurningBack) {
            double dAng = FS_TURN_BACK * dt;
            ang = g.fsTurnSide * dAng;
            g.fsTurnAcc += dAng;
            if (g.fsTurnAcc >= 3.14159265359) {
                g.fsTurningBack = false;
                g.fsTurnAcc = 0.0;
            }
        } else {
            double maxTurn = FS_TURN_SEEK * dt;
            ang = std::atan2(cross, dot);
            if (ang > maxTurn) ang = maxTurn;
            if (ang < -maxTurn) ang = -maxTurn;
        }
    }
    if (std::fabs(ang) > 1e-9) {
        double c = std::cos(ang), s = std::sin(ang);
        double nux = ux * c - uy * s;
        double nuy = ux * s + uy * c;
        ux = nux; uy = nuy;
    }

    double nx = hx + ux * step, ny = hy + uy * step;
    // 边界镜面反弹，保持恒速前进，不在边缘停住；反弹时结束掉头状态交给追击逻辑
    bool bounced = false;
    if (nx < FS_MARGIN) { nx = FS_MARGIN + (FS_MARGIN - nx); ux = std::fabs(ux); bounced = true; }
    else if (nx > FS_W - FS_MARGIN) { nx = (FS_W - FS_MARGIN) - (nx - (FS_W - FS_MARGIN)); ux = -std::fabs(ux); bounced = true; }
    if (ny < FS_MARGIN) { ny = FS_MARGIN + (FS_MARGIN - ny); uy = std::fabs(uy); bounced = true; }
    else if (ny > FS_H - FS_MARGIN) { ny = (FS_H - FS_MARGIN) - (ny - (FS_H - FS_MARGIN)); uy = -std::fabs(uy); bounced = true; }
    nx = std::max(FS_MARGIN, std::min((double)FS_W - FS_MARGIN, nx));
    ny = std::max(FS_MARGIN, std::min((double)FS_H - FS_MARGIN, ny));
    if (bounced) { g.fsTurningBack = false; g.fsTurnAcc = 0.0; }
    double ulen = std::sqrt(ux * ux + uy * uy);
    g.fsDir = (ulen > 1e-6) ? std::make_pair(ux / ulen, uy / ulen) : std::make_pair(1.0, 0.0);

    g.fsTrail.insert(g.fsTrail.begin(), { nx, ny });
    size_t trailCap = std::max<size_t>(600, (size_t)g.fsBodyLen * 3 + 40); // 随蛇长自适应，保证长蛇尾部不堆点
    if (g.fsTrail.size() > trailCap) g.fsTrail.resize(trailCap);
    FsSampleBody();

    // 咬到自己判负（跳过紧邻蛇头的前几节，避免正常回转误判）
    for (size_t i = FS_SELF_SKIP; i < g.fsBody.size(); ++i) {
        double bdx = nx - g.fsBody[i].first, bdy = ny - g.fsBody[i].second;
        if (bdx * bdx + bdy * bdy <= FS_SELF_R * FS_SELF_R) {
            FsEnd("咬到自己，本局结束");
            return;
        }
    }
    if (g.fsFood.first >= 0) {
        double fdx = nx - g.fsFood.first, fdy = ny - g.fsFood.second;
        if (fdx * fdx + fdy * fdy <= 16.0 * 16.0) {
            g.fsScore++;
            g.fsBodyLen += 1; // 每次 +1 节，不设上限
            if ((int64_t)g.fsScore > g.fsBestScore) g.fsBestScore = g.fsScore;
            if ((int64_t)g.fsBodyLen > g.fsBestLen) g.fsBestLen = g.fsBodyLen;
            FsSampleBody();
            FsSpawnFood();
            FsSaveResume();
            RenderFsMeta();
        }
    }
}
static void FsTick() {
    if (!g.fsActive || g.fsPaused || g.currentPage != "game-snake-follow") { FsStop(); return; }
    g.fsAccMs += FS_TICK_MS;
    while (g.fsAccMs >= 1000) {
        g.fsAccMs -= 1000;
        if (g.score > 0) { g.score -= 1; g.fsSpentSec++; RenderScore(); }
        if (g.score <= 0) { FsEnd("积分已耗尽，本局结束"); return; }
    }
    FsStepPhysics(FS_TICK_MS);
    if (!g.fsActive) return; // 本步咬到自己已结算
    static int saveTicks = 0;
    if (g.fsAccMs == 0 || ++saveTicks >= 4) { saveTicks = 0; FsSaveResume(); }
    RenderFollowSnake();
}
static void FsStart() {
    if (g.score <= 0) {
        FsStop();
        g.fsOver = true;
        g.fsOverReason = "积分不足，无法开始游戏（需要积分 > 0）";
        RenderFollowSnake();
        RenderFsMeta();
        return;
    }
    FsStop();
    g.fsDir = { 1.0, 0.0 };
    g.fsTurningBack = false; g.fsTurnAcc = 0.0; g.fsTurnSide = 1;
    g.fsTarget = { FS_W / 2.0 + 60.0, FS_H / 2.0 };
    g.fsBodyLen = 4;
    g.fsScore = 0; g.fsAccMs = 0; g.fsSpentSec = 0; g.fsStartScore = g.score;
    g.fsOver = false; g.fsOverReason.clear();
    g.fsGames++;
    FsInitTrail();
    FsSpawnFood();
    g.fsActive = true;
    g.fsPaused = false;
    if (g_hwnd) SetTimer(g_hwnd, FS_TIMER, FS_TICK_MS, nullptr);
    FsSaveResume();
    Log("跟随贪吃蛇：开始新一局，当前积分 " + std::to_string(g.score) + "（可玩 " + std::to_string(g.score) + " 秒）");
    RenderFollowSnake();
    RenderFsMeta();
}
static bool FsRestoreResume() {
    FsStop(); // 先停表，避免随后解码出的暂停状态被清掉
    if (g.score <= 0 || !FsDecodeResume(g.fsResumeData)) {
        FsClearResume();
        return false;
    }
    // 由轨迹切线恢复前进方向，残局格式无需改动
    size_t k = std::min((size_t)2, g.fsTrail.size() - 1);
    double dx = g.fsTrail[0].first - g.fsTrail[k].first;
    double dy = g.fsTrail[0].second - g.fsTrail[k].second;
    double d = std::sqrt(dx * dx + dy * dy);
    g.fsDir = (d > 1e-6) ? std::make_pair(dx / d, dy / d) : std::make_pair(1.0, 0.0);
    g.fsOver = false; g.fsOverReason.clear();
    g.fsActive = true;
    if (!g.fsPaused && g_hwnd) SetTimer(g_hwnd, FS_TIMER, FS_TICK_MS, nullptr);
    Log("跟随贪吃蛇：恢复未结束残局，得分 " + std::to_string(g.fsScore) +
        "，已消耗 " + std::to_string(g.fsSpentSec) + " 积分，剩余 " + std::to_string(g.score) + " 秒" +
        (g.fsPaused ? "（保持暂停）" : ""));
    RenderFollowSnake();
    RenderFsMeta();
    return true;
}
static void FsSetPos(double x, double y) {
    if (!g.fsActive || g.fsPaused || g.fsOver) return;
    double tx = std::max(FS_MARGIN, std::min((double)FS_W - FS_MARGIN, x));
    double ty = std::max(FS_MARGIN, std::min((double)FS_H - FS_MARGIN, y));
    // 轻度低通平滑，过滤鼠标微抖，避免跟随目标抽搐
    g.fsTarget = { g.fsTarget.first * 0.55 + tx * 0.45,
                   g.fsTarget.second * 0.55 + ty * 0.45 };
}
static void FsTogglePause() {
    if (!g.fsActive || g.fsOver) return;
    if (g.fsPaused) {
        g.fsPaused = false;
        if (g_hwnd) SetTimer(g_hwnd, FS_TIMER, FS_TICK_MS, nullptr);
        Log("跟随贪吃蛇：继续（恢复计时）");
    } else {
        g.fsPaused = true;
        if (g_hwnd) KillTimer(g_hwnd, FS_TIMER); // 暂停立即停表，不扣积分
        Log("跟随贪吃蛇：暂停（已停表）");
    }
    FsSaveResume();
    RenderFollowSnake();
}

// ---------- 口算打地鼠：增加积分区第二款，一题一次机会，无论对错直接下一题 ----------
// 出题/候选/判分/计时/存档全在 C++；前端仅按 mole 指令渲染 3×3 地洞。
// 存档 game_saves/gamewhack.dat 与 data.dat / 其余游戏存档同格式。
enum MoleKey : uint8_t { MOLE_BEST_STREAK = 1, MOLE_BEST_HITS = 2, MOLE_TOTAL_HITS = 3 };
static const int MOLE_TIMER = 9; // 100ms：驱动每题倒计时（避开既有定时器 ID）

static void LoadMoleSave() {
    std::vector<std::pair<uint8_t, int64_t>> ints;
    std::vector<std::pair<uint8_t, std::string>> strs;
    if (!ReadGameSave("gamewhack.dat", ints, strs)) return;
    for (const auto& kv : ints) {
        if (kv.first == MOLE_BEST_STREAK && kv.second >= 0) g.moleBestStreak = kv.second;
        else if (kv.first == MOLE_BEST_HITS && kv.second >= 0) g.moleBestHits = kv.second;
        else if (kv.first == MOLE_TOTAL_HITS && kv.second >= 0) g.moleTotalHits = kv.second;
    }
}
static void SaveMoleSave() {
    WriteGameSave("gamewhack.dat",
        { { (uint8_t)MOLE_BEST_STREAK, g.moleBestStreak },
          { (uint8_t)MOLE_BEST_HITS, g.moleBestHits },
          { (uint8_t)MOLE_TOTAL_HITS, g.moleTotalHits } }, {});
}
static std::string MoleAnswerText(double v) {
    if (std::fabs(v - std::round(v)) < 1e-6) return std::to_string((int64_t)std::llround(v));
    char buf[48];
    snprintf(buf, sizeof(buf), "%.4f", v);
    std::string s(buf);
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}
// 在 9 个地洞中随机挑 5 个冒出候选答案，恰有 1 个正确且全部互不重复
static std::vector<std::string> MoleMakeOptions(const Question& q, int& correctCell) {
    std::vector<int> slots(MOLE_CELLS);
    for (int i = 0; i < MOLE_CELLS; ++i) slots[i] = i;
    for (int i = MOLE_CELLS - 1; i > 0; --i) std::swap(slots[i], slots[SomeTime(i + 1)]);
    correctCell = slots[0];
    std::vector<std::string> opts(MOLE_CELLS, "");
    opts[correctCell] = MoleAnswerText(q.da);
    std::vector<double> vals = { q.da };
    static const double OFFS[] = { -10,-5,-3,-2,-1,1,2,3,5,10,20,-20,4,-4,6,-6,7,-7,8,-8 };
    const int nOff = (int)(sizeof(OFFS) / sizeof(OFFS[0]));
    for (int k = 1; k < g.moleUpCount; ++k) {
        double cand = 0.0;
        bool ok = false;
        for (int t = 0; t < 120 && !ok; ++t) {
            cand = q.da + OFFS[SomeTime(nOff)];
            if (cand < 0 || std::fabs(cand - q.da) < 1e-6) continue;
            ok = true;
            for (double v : vals) if (std::fabs(v - cand) < 1e-6) { ok = false; break; }
        }
        if (!ok) cand = q.da + k + 1;
        vals.push_back(cand);
        opts[slots[k]] = MoleAnswerText(cand);
    }
    return opts;
}
static void RenderMoleMeta() {
    Render("{\"cmd\":\"moleMeta\",\"bestStreak\":" + std::to_string(g.moleBestStreak) +
        ",\"bestHits\":" + std::to_string(g.moleBestHits) +
        ",\"totalHits\":" + std::to_string(g.moleTotalHits) + "}");
}
static void RenderMole(const std::string& feedback = "") {
    std::string opts = "[";
    for (int i = 0; i < MOLE_CELLS; ++i) {
        if (i) opts += ",";
        opts += "\"" + JsonEscape(g.moleOptions.empty() ? "" : g.moleOptions[i]) + "\"";
    }
    opts += "]";
    Render("{\"cmd\":\"mole\",\"round\":" + std::to_string(g.moleRound) +
        ",\"question\":\"" + JsonEscape(QuestionText(g.moleQ)) + "\"" +
        ",\"answer\":\"" + JsonEscape(g.moleOver ? MoleAnswerText(g.moleQ.da) : "") + "\"" +
        ",\"options\":" + opts +
        ",\"leftMs\":" + std::to_string(g.moleLeftMs) +
        ",\"timeMs\":" + std::to_string(MOLE_TIME_MS) +
        ",\"streak\":" + std::to_string(g.moleStreak) +
        ",\"hits\":" + std::to_string(g.moleHits) +
        ",\"bestStreak\":" + std::to_string(g.moleBestStreak) +
        ",\"bestHits\":" + std::to_string(g.moleBestHits) +
        ",\"totalHits\":" + std::to_string(g.moleTotalHits) +
        ",\"reward\":" + std::to_string(g.moleLastReward) +
        ",\"hitCell\":" + std::to_string(g.moleHitCell) +
        ",\"state\":\"" + std::string(g.moleOver ? "over" : (g.moleActive ? "playing" : "idle")) + "\"" +
        ",\"reason\":\"" + JsonEscape(g.moleOverReason) + "\"" +
        ",\"feedback\":\"" + JsonEscape(feedback) + "\"}");
}
static void MoleNextRound(const std::string& feedback) {
    g.moleQ = MakeQuestion(Lv(g.challengeCorrect));
    g.moleOptions = MoleMakeOptions(g.moleQ, g.moleCorrectCell);
    g.moleLeftMs = MOLE_TIME_MS;
    g.moleHitCell = -1;
    g.moleRound++;
    RenderMole(feedback);
}
static void MoleStop() {
    if (g_hwnd) KillTimer(g_hwnd, MOLE_TIMER);
    g.moleActive = false;
}
static void MoleStart() {
    MoleStop();
    g.moleOver = false; g.moleOverReason.clear();
    g.moleStreak = 0; g.moleHits = 0; g.moleLastReward = 0;
    g.moleActive = true;
    MoleNextRound("看准算式，打中正确答案！每题仅一次机会，答错或超时直接进入下一题");
    if (g_hwnd) SetTimer(g_hwnd, MOLE_TIMER, MOLE_TICK_MS, nullptr);
    Log("口算打地鼠：开始新一局，题目等级 " + Lv(g.challengeCorrect));
}
static void MoleEnd(const std::string& reason, int clickedCell) {
    MoleStop();
    g.moleOver = true;
    g.moleOverReason = reason;
    g.moleHitCell = clickedCell;
    if ((int64_t)g.moleStreak > g.moleBestStreak) g.moleBestStreak = g.moleStreak;
    if ((int64_t)g.moleHits > g.moleBestHits) g.moleBestHits = g.moleHits;
    SaveMoleSave();
    Log("口算打地鼠：本局结束（" + reason + "），打中 " + std::to_string(g.moleHits) +
        " 题，最高连胜 " + std::to_string(g.moleStreak));
    RenderMole(reason);
    RenderMoleMeta();
}
static void MoleHit(int cell) {
    if (!g.moleActive || g.moleOver) return;
    if (cell < 0 || cell >= MOLE_CELLS || g.moleOptions.empty() || g.moleOptions[cell].empty()) return;
    if (cell == g.moleCorrectCell) {
        g.moleStreak++;
        g.moleHits++;
        g.moleTotalHits++;
        int reward = 10 + std::min(10, (g.moleStreak - 1) * 2); // 连击加成，每题基础 +10
        g.moleLastReward = reward;
        if ((int64_t)g.moleStreak > g.moleBestStreak) g.moleBestStreak = g.moleStreak;
        if ((int64_t)g.moleHits > g.moleBestHits) g.moleBestHits = g.moleHits;
        g.score += reward;
        RenderScore(); // 积分立即落盘 data.dat
        SaveMoleSave();
        RenderMoleMeta();
        MoleNextRound("✓ 打中！+" + std::to_string(reward) + " 分 · 连胜 " + std::to_string(g.moleStreak));
    } else {
        g.moleStreak = 0;
        g.moleLastReward = 0;
        SaveMoleSave();
        RenderMoleMeta();
        MoleNextRound("✗ 打错了，正确答案是 " + MoleAnswerText(g.moleQ.da) + " · 连胜归零，下一题");
    }
}
static void MoleTick() {
    if (!g.moleActive || g.moleOver || g.currentPage != "game-whack") { MoleStop(); return; }
    g.moleLeftMs -= MOLE_TICK_MS;
    if (g.moleLeftMs <= 0) {
        g.moleStreak = 0;
        g.moleLastReward = 0;
        SaveMoleSave();
        RenderMoleMeta();
        MoleNextRound("⏱ 超时，正确答案是 " + MoleAnswerText(g.moleQ.da) + " · 连胜归零，下一题");
        return;
    }
    RenderMole();
}

// 处理前端动作
static void HandleMessage(const std::string& json) {
    std::string type = ExtractStr(json, "type");
    std::string name = ExtractStr(json, "name");

    if (type == "log") {
        Log(ExtractStr(json, "text"));
    } else if (type == "host") {
        // 仅 Electron 引擎模式使用：外壳登记主窗口句柄，供「另存为」对话框作为所有者置顶
        g_ownerHwnd = (HWND)(uintptr_t)_strtoui64(ExtractStr(json, "hwnd").c_str(), nullptr, 10);
    } else if (type == "ready") {
        RenderSettings();   // 先恢复主题与作业偏好，再下发系统主题与积分
        PushSystemTheme();
        RenderScore();
        RenderGame24Meta(); // 同步游戏入口卡片的最高连胜
        RenderMoleMeta();   // 同步口算打地鼠入口卡片纪录
        RenderSnakeMeta();  // 同步经典贪吃蛇入口卡片纪录与可用状态
        RenderFsMeta();     // 同步跟随贪吃蛇入口卡片纪录与可用状态
        // 计算器历史独立存档 calc_history.dat（与 data.dat 同格式 + LZSS 轻度压缩）
        Render("{\"cmd\":\"calcHistory\",\"json\":\"" + JsonEscape(LoadCalcHistoryJson()) + "\"}");
    } else if (type == "calcHistorySave") {
        // 历史变动时立即压缩落盘到 calc_history.dat，不再写入浏览器 localStorage
        SaveCalcHistoryJson(ExtractStr(json, "json"));
    } else if (type == "action") {
        if (name == "page") {
            std::string page = ExtractStr(json, "page");
            g.currentPage = page;
            if (g_hwnd) KillTimer(g_hwnd, 5); // 离开测试页时停止做题页计时
            if (page != "game-24") g.g24Active = false; // 离开 24点 页面即结束本局
            if (page != "game-whack") MoleStop();        // 离开口算打地鼠页面立即停表
            if (page != "game-snake") {
                // 离开页面先保存未死亡残局到 game_saves/gamesnake.dat，再停表
                if (g.snakeActive && !g.snakeOver && g.score > 0) SnakeSaveResume();
                SnakeStop();
            }
            if (page != "game-snake-follow") {
                // 离开页面先保存未结束残局到 game_saves/gamesnakemouse.dat，再停表
                if (g.fsActive && !g.fsOver && g.score > 0) FsSaveResume();
                FsStop();
            }
            RenderPage(page);
            if (page == "challenge") {
                g.challenge = MakeQuestion(Lv(g.challengeCorrect));
                RenderChallenge();
            } else if (page == "homework") {
                // 仅展示页面，等级由 score 指令下发（等级值已改为按大闯关正确题数计算）
            } else if (page == "test") {
                g.testLeft = 50; g.testCorrect = 0; g.testWrong = 0;
                g.testActive = true; g.testTimingStarted = false; // 计时从第一次提交开始
                // 进入测试时按当前等级锁定整场题型，题目与等级显示始终一致
                g.testLevel = Lv(g.challengeCorrect);
                g.testQ = MakeQuestion(g.testLevel);
                RenderTestQuestion();
                RenderTestTimer();
                if (g_hwnd) SetTimer(g_hwnd, 5, 100, nullptr); // 做题页每 100ms 刷新用时
            } else if (page == "help") {
                // 在软件界面内渲染 Markdown 帮助文档（纯界面行为，不触碰业务逻辑）
                std::string md = ReadTextFile(DataDir("resources") + "/Help.md");
                if (md.empty()) md = "# 帮助\n\n未能读取帮助文档，请确认 resources/Help.md 存在。";
                Log("下发帮助文档 Help.md，字节数 " + std::to_string(md.size()));
                Render("{\"cmd\":\"help\",\"md\":\"" + JsonEscape(md) + "\"}");
            } else if (page == "thanks") {
                // 鸣谢视频通过虚拟 host http://snn.local/Thanks.mp4 在前端全窗口播放，
                // 播放与退出均为界面行为，C++ 仅记录以便验证。
                Log("鸣谢：进入全窗口播放页");
            } else if (page == "game-24") {
                g.g24Active = true;
                g.g24Streak = 0;
                Game24NewRound("", false);
                Log("24点：进入新页面，开始新一局");
            } else if (page == "game-whack") {
                MoleStart();
            } else if (page == "game-snake") {
                // 有未死亡残局且积分 > 0 时自动恢复；否则按积分判断是否开新局
                if (!g.snakeResumeData.empty() && g.score > 0) SnakeRestoreResume();
                else SnakeStart();
            } else if (page == "game-snake-follow") {
                if (!g.fsResumeData.empty() && g.score > 0) FsRestoreResume();
                else FsStart();
            }
        } else if (name == "challengeNext") {
            g.challenge = MakeQuestion(Lv(g.challengeCorrect));
            RenderChallenge();
        } else if (name == "challengeSubmit") {
            Judge(g.challenge, ExtractStr(json, "answer"), "challenge");
            // 保留反馈约 900ms，再出下一题（与原程序一致）
            if (g_hwnd) SetTimer(g_hwnd, 3, 900, nullptr);
        } else if (name == "homeworkGenerate") {
            // 记住作业偏好并落盘，下次启动自动恢复
            g.hwCount = ExtractInt(json, "count", 100);
            g.hwTypes = ExtractStr(json, "types");
            g.hwMax = ExtractInt(json, "max", 50);
            g.hwExact = ExtractInt(json, "exact", 0) != 0;
            g.hwAnswers = ExtractInt(json, "answers", 1) != 0;
            SaveData();
            GenerateHomework(g.hwCount, g.hwTypes, g.hwMax, g.hwExact, g.hwAnswers);
        } else if (name == "homeworkSave") {
            SaveHomeworkAs();
        } else if (name == "testSubmit") {
            if (!g.testActive) return;
            // 计时从第一次提交开始：判分前先启动，确保最后一题也计入用时
            if (!g.testTimingStarted) {
                g.testStart = std::chrono::steady_clock::now();
                g.testTimingStarted = true;
            }
            double val = std::atof(ExtractStr(json, "answer").c_str());
            // 测试不再逐题加减积分，只统计正确/错误；得分在整场结束时一次性结算
            if (AnswerEqual(val, g.testQ.da)) { g.testCorrect++; Log("Ture!!!"); }
            else { g.testWrong++; Log("False!!!"); }
            g.testLeft--;
            if (g.testLeft > 0) {
                // 保留反馈约 250ms，再出下一题
                if (g_hwnd) SetTimer(g_hwnd, 4, 250, nullptr);
            } else {
                g.testActive = false;
                if (g_hwnd) KillTimer(g_hwnd, 5); // 测试结束，停止做题页计时
                double usedSec = std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - g.testStart).count();
                int64_t earned = TestScore(g.testCorrect, usedSec);
                g.score += earned; // 结算得分加入积分
                RenderScore();     // 立即落盘并更新积分显示
                char timeBuf[32];
                snprintf(timeBuf, sizeof(timeBuf), "%.1f 秒", usedSec);
                std::string timeText = timeBuf;
                Log("测试结算：正确 " + std::to_string(g.testCorrect) + " 题，用时 " +
                    timeText + "，得分 +" + std::to_string(earned));
                Render("{\"cmd\":\"testResult\",\"correct\":" + std::to_string(g.testCorrect) +
                    ",\"wrong\":" + std::to_string(g.testWrong) +
                    ",\"time\":\"" + timeText + "\"" +
                    ",\"earned\":" + std::to_string(earned) + "}");
            }
        } else if (name == "game24Pick") {
            Game24Pick(ExtractInt(json, "i", -1));
        } else if (name == "game24Op") {
            Game24SetOp(ExtractStr(json, "op"));
        } else if (name == "game24Undo") {
            Game24Undo();
        } else if (name == "game24Reset") {
            Game24Reset();
        } else if (name == "game24Submit") {
            if (!g.g24Active) return;
            if (g.g24Tiles.size() != 1) {
                RenderGame24("✗ 还需把卡牌合并到只剩 1 张再提交", false, g.g24Hint);
                return;
            }
            if (!Game24IsSolved()) {
                RenderGame24("✗ 当前结果为 " + G24TileText(g.g24Tiles[0]) + "，不是 24，可撤回或复位再试", false, g.g24Hint);
                return;
            }
            int64_t gain = g.g24HintUsed ? 5 : 10;
            g.score += gain;
            g.g24Streak++;
            g.g24Solved++;
            if (g.g24Streak > g.g24BestStreak) g.g24BestStreak = g.g24Streak;
            RenderScore();
            SaveGame24Save();
            RenderGame24Meta();
            Log("24点：解出 +" + std::to_string(gain) + " 分，连胜 " + std::to_string(g.g24Streak));
            Game24NewRound("✓ 正确！+" + std::to_string(gain) + " 分" +
                (g.g24HintUsed ? "（提示后减半）" : ""), true);
        } else if (name == "game24Hint") {
            if (!g.g24Active) return;
            if (g.g24Hint.empty()) {
                std::string firstOp, full;
                if (Solve24(g.g24Cards, firstOp, full))
                    g.g24Hint = "试试先算 " + firstOp + "（用提示本题仅 +5 分）";
                else
                    g.g24Hint = "本题暂无可用提示";
            }
            g.g24HintUsed = true;
            Render("{\"cmd\":\"game24Hint\",\"text\":\"" + JsonEscape(g.g24Hint) + "\"}");
        } else if (name == "game24Skip") {
            if (!g.g24Active) return;
            g.g24Streak = 0;
            Game24NewRound("已跳过，不扣分，连胜归零", false);
        } else if (name == "moleHit") {
            MoleHit(ExtractInt(json, "cell", -1));
        } else if (name == "moleEnd") {
            if (g.moleActive && !g.moleOver) MoleEnd("本局结束", -1);
        } else if (name == "snakeDir") {
            SnakeSetDir(ExtractStr(json, "dir"));
        } else if (name == "snakePause") {
            SnakeTogglePause();
        } else if (name == "snakeStart" || name == "snakeNew") {
            // snakeStart：结算后再来一局；snakeNew：主动放弃当前残局、开新一局
            SnakeStart();
        } else if (name == "fsPos") {
            FsSetPos(ExtractDouble(json, "x", FS_W / 2.0), ExtractDouble(json, "y", FS_H / 2.0));
        } else if (name == "fsPause") {
            FsTogglePause();
        } else if (name == "fsStart" || name == "fsNew") {
            FsStart();
        } else if (name == "smart") {
            SmartRun(ExtractStr(json, "input"));
        } else if (name == "aiRequest") {
            // 由宿主 WinHTTP 代发 OpenAI 兼容接口请求，规避 WebView2 opaque origin 的 CORS 限制
            std::string op = ExtractStr(json, "op");
            if (op == "abort") {
                std::string id = ExtractStr(json, "reqId");
                if (!id.empty()) {
                    std::lock_guard<std::mutex> lk(g_aiCancelMu);
                    g_aiCancelled.insert(id);
                }
                return;
            }
            AiHttpResult* r = new AiHttpResult();
            r->reqId = ExtractStr(json, "reqId");
            r->method = ExtractStr(json, "method");
            r->url = ExtractStr(json, "url");
            r->headers = ExtractStr(json, "headers");
            r->body = ExtractStr(json, "body");
            if (r->method.empty()) r->method = "GET";
            HANDLE th = CreateThread(nullptr, 0, AiHttpThread, r, 0, nullptr);
            if (th) CloseHandle(th);
            else {
                r->error = "无法创建网络请求线程";
                PostMessageW(g_hwnd, WM_AI_RESPONSE, 0, (LPARAM)r);
            }
        } else if (name == "aiConfig") {
            // 人工智能对话配置（OpenAI 兼容接口），立即落盘到 data.dat
            g.aiKey = ExtractStr(json, "key");
            std::string base = ExtractStr(json, "base");
            std::string model = ExtractStr(json, "model");
            g.aiBase = base.empty() ? "https://api.openai.com/v1" : base;
            g.aiModel = model.empty() ? "gpt-4o-mini" : model;
            g.aiPrompt = ExtractStr(json, "prompt");
            g.aiExtra = ExtractStr(json, "extra");
            SaveData();
            Log("AI 配置已保存（接口 " + g.aiBase + "，模型 " + g.aiModel + "，密钥已隐藏）");
        } else if (name == "theme") {
            g.theme = ExtractStr(json, "theme");
            SaveData(); // 主题选择立即落盘
            Log("主题切换: " + g.theme + "（已保存）");
        } else if (name == "dynBg") {
            g.dynBg = ExtractInt(json, "enabled", 0) != 0;
            SaveData(); // 动态背景开关立即落盘
            Log("动态背景: " + std::string(g.dynBg ? "开启" : "暂停") + "（已保存）");
        } else if (name == "liquidGlass") {
            g.liquidGlass = ExtractInt(json, "enabled", 0) != 0;
            SaveData(); // 液态玻璃开关立即落盘
            Log("液态玻璃(Beta): " + std::string(g.liquidGlass ? "开启" : "关闭") + "（已保存）");
        } else if (name == "glassStrength") {
            g.glassStrength = (int)std::max<int64_t>(0, std::min<int64_t>(100, ExtractInt(json, "value", 65)));
            SaveData(); // 效果强度立即落盘
            Log("液态玻璃强度: " + std::to_string(g.glassStrength) + "%（已保存）");
        } else if (name == "open") {
            std::string target = ExtractStr(json, "target");
            if (target == "help") Log("收到旧版 open help 请求，忽略（帮助已在软件内渲染）");
            else if (target == "thanks") Log("收到旧版 open thanks 请求，忽略（鸣谢已在软件内全窗口播放）");
            else if (target == "update")
                OpenWithShell("https://github.com/MJK-MJK/Student-Nightmare-Neo/releases");
            else if (target == "author")
                OpenWithShell("https://francis442024.github.io/Francis_442024.github.io/");
        }
    }
}

// ---------- WebMessage 接收 ----------
class MsgHandler : public ICoreWebView2WebMessageReceivedEventHandler {
    ULONG ref = 1;
public:
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override { return --ref; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** pp) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2WebMessageReceivedEventHandler)) {
            *pp = this; AddRef(); return S_OK;
        }
        *pp = nullptr; return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) override {
        LPWSTR raw = nullptr;
        if (FAILED(args->get_WebMessageAsJson(&raw)) || !raw) return S_OK;
        std::string json = WideToUtf8(raw);
        CoTaskMemFree(raw);
        HandleMessage(json);
        return S_OK;
    }
};

// ---------- Controller 完成回调 ----------
class CtlHandler : public ICoreWebView2CreateCoreWebView2ControllerCompletedHandler {
    ULONG ref = 1;
public:
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override { return --ref; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** pp) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler)) {
            *pp = this; AddRef(); return S_OK;
        }
        *pp = nullptr; return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Controller* ctl) override {
        if (FAILED(hr) || !ctl) { Log("Controller 创建失败"); return S_OK; }
        ctl->AddRef();
        g_controller = ctl;
        ctl->get_CoreWebView2(&g_webview);
        if (!g_webview) { Log("获取 WebView 失败"); return S_OK; }
        g_webview->AddRef();

        RECT r; GetClientRect(g_hwnd, &r);
        ctl->put_Bounds(r);
        ctl->put_IsVisible(TRUE);

        ICoreWebView2Settings* settings = nullptr;
        if (SUCCEEDED(g_webview->get_Settings(&settings)) && settings) {
            settings->put_IsWebMessageEnabled(TRUE);
            settings->put_IsScriptEnabled(TRUE);
            settings->Release();
        }
        // 把 resources 目录映射为虚拟 host，使内联 HTML（about:blank origin）
        // 能通过 http://snn.local/Thanks.mp4 播放本地鸣谢视频。
        ICoreWebView2_3* wv3 = nullptr;
        if (SUCCEEDED(g_webview->QueryInterface(IID_ICoreWebView2_3, (void**)&wv3)) && wv3) {
            std::wstring resDir = Utf8ToWide(DataDir("resources"));
            HRESULT hrmap = wv3->SetVirtualHostNameToFolderMapping(
                L"snn.local", resDir.c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
            Log("虚拟host映射 hr=" + std::to_string(hrmap) + " dir=" + DataDir("resources"));
            wv3->Release();
        }
        HRESULT hrm = g_webview->add_WebMessageReceived(new MsgHandler(), nullptr);
        Log("add_WebMessageReceived hr=" + std::to_string(hrm));

        std::string html = BuildInlineHtml();
        HRESULT hrn = g_webview->NavigateToString(Utf8ToWide(html).c_str());
        Log("NavigateToString hr=" + std::to_string(hrn) + "（内联 HTML，字节数 " + std::to_string(html.size()) + "）");
#ifdef WV2_E2E_TEST
        // 页面加载后逐步执行测试动作
        SetTimer(g_hwnd, 2, 600, nullptr);
#endif
        return S_OK;
    }
};

// ---------- Environment 完成回调 ----------
class EnvHandler : public ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler {
    ULONG ref = 1;
public:
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override { return --ref; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** pp) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler)) {
            *pp = this; AddRef(); return S_OK;
        }
        *pp = nullptr; return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Environment* env) override {
        if (FAILED(hr) || !env) { Log("WebView2 环境创建失败（可能缺少运行时）"); return S_OK; }
        env->CreateCoreWebView2Controller(g_hwnd, new CtlHandler());
        return S_OK;
    }
};

// ---------- 窗口过程 ----------
LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_ENGINE_INPUT) {
        // 引擎模式：UI 线程处理来自 Electron 的一条前端消息
        std::string* line = (std::string*)l;
        if (line) { HandleMessage(*line); delete line; }
        return 0;
    }
    if (m == WM_AI_CHUNK) {
        AiChunkMsg* cm = (AiChunkMsg*)l;
        std::string msg = "{\"cmd\":\"aiChunk\",\"reqId\":\"" + JsonEscape(cm->reqId) +
            "\",\"b64\":\"" + cm->b64 + "\"}";
        delete cm;
        Render(msg); // 必须回到 UI 线程执行 ExecuteScript
        return 0;
    }
    if (m == WM_AI_RESPONSE) {
        AiHttpResult* rp = (AiHttpResult*)l;
        std::string msg = "{\"cmd\":\"aiResponse\",\"reqId\":\"" + JsonEscape(rp->reqId) +
            "\",\"ok\":" + std::string(rp->error.empty() ? "true" : "false") +
            ",\"status\":" + std::to_string(rp->status) +
            ",\"body\":\"" + JsonEscape(rp->body) +
            "\",\"error\":\"" + JsonEscape(rp->error) + "\"}";
        delete rp;
        Render(msg); // 必须回到 UI 线程执行 ExecuteScript
        return 0;
    }
    if (m == WM_SIZE && g_controller) {
        RECT r; GetClientRect(h, &r);
        g_controller->put_Bounds(r);
    }
    // 系统切换浅色/深色应用主题时广播 WM_SETTINGCHANGE("ImmersiveColorSet")。
    // 不解析 lParam 字符串：跨进程/Unicode 下该指针不可靠，直接重读注册表即可，
    // PushSystemTheme 内部去重，重复触发无副作用。
    if (m == WM_SETTINGCHANGE) {
        PushSystemTheme();
    }
    // 定时器兜底：部分环境广播可能丢失，每 1.5 秒轮询一次注册表。
    // 用 6 号定时器，避开已有的 2/3/4/5。
    if (m == WM_TIMER && w == 6) {
        PushSystemTheme();
        return 0;
    }
    if (m == WM_TIMER && w == 3) {
        KillTimer(h, 3);
        if (g.currentPage == "challenge") {
            g.challenge = MakeQuestion(Lv(g.challengeCorrect));
            RenderChallenge();
        }
        return 0;
    }
    if (m == WM_TIMER && w == 4) {
        KillTimer(h, 4);
        if (g.testActive && g.currentPage == "test") {
            g.testQ = MakeQuestion(g.testLevel);
            RenderTestQuestion();
        }
        return 0;
    }
    if (m == WM_TIMER && w == 5) {
        if (g.testActive && g.currentPage == "test") RenderTestTimer();
        return 0;
    }
    if (m == WM_TIMER && w == SNAKE_TIMER) {
        SnakeTick();
        return 0;
    }
    if (m == WM_TIMER && w == FS_TIMER) {
        FsTick();
        return 0;
    }
    if (m == WM_TIMER && w == MOLE_TIMER) {
        MoleTick();
        return 0;
    }
#ifdef WV2_E2E_TEST
    if (m == WM_TIMER && w == 2) {
        E2ENext();
        if (g_e2eStep >= 13) { KillTimer(h, 2); PostQuitMessage(0); }
        return 0;
    }
#endif
    if (m == WM_CLOSE) {
        if (g.snakeActive && !g.snakeOver && g.score > 0) SnakeSaveResume();
        if (g.fsActive && !g.fsOver && g.score > 0) FsSaveResume();
        Log("只要开始了就会有离别的时候，");
        Log("只要开始了就会有结束的时刻，");
        Log("只要开始了就会有新的开始。");
        PostQuitMessage(0);
        return 0;
    }
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(h, m, w, l);
}

// ---------- 入口 ----------
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nShow) {
    // 解析启动参数（按宽字符解析，路径含中文也安全）：--engine 进入 Electron 引擎模式
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            std::wstring a = argv[i];
            if (a == L"--engine") g_engine = true;
            else if (a.rfind(L"--data-dir=", 0) == 0) g_rootOverride = WideToUtf8(a.substr(11));
            else if (a.rfind(L"--res-dir=", 0) == 0) g_resOverride = WideToUtf8(a.substr(10));
        }
        LocalFree(argv);
    }
    InitLog();
    if (g_engine) Log("Electron 引擎模式启动（无 WebView2，数据目录 " + RootDir() + "）");
    LoadData();
    LoadGame24Save();
    LoadMoleSave();
    LoadSnakeSave();
    SnakeValidateResumeOnLoad(); // 校验并清理失效残局（积分 ≤ 0 或数据被篡改）
    LoadFsSave();
    FsValidateResumeOnLoad();
    Log("已读取用户数据: 积分 " + std::to_string(g.score) + "，大闯关正确题数 " +
        std::to_string(g.challengeCorrect) + "，等级 " + Lv(g.challengeCorrect) +
        "，主题 " + g.theme + "，动态背景 " + (g.dynBg ? "开" : "关") +
        "，液态玻璃 " + (g.liquidGlass ? "开" : "关") + "(" + std::to_string(g.glassStrength) + "%)");
    CoInitialize(nullptr);
    srand((unsigned)time(nullptr));

    HMODULE mod = nullptr;
    if (!g_engine) { // 引擎模式不加载 WebView2
    mod = LoadLibraryA("WebView2Loader.dll");
    if (!mod) {
        Log("无法加载 WebView2Loader.dll");
        MessageBoxA(0, "缺少 WebView2Loader.dll，请确保与 exe 在同一目录。", "Student-Nightmare-Neo", MB_ICONERROR);
        return 1;
    }
    g_createEnv = (FnCreateEnv)GetProcAddress(mod, "CreateCoreWebView2EnvironmentWithOptions");
    if (!g_createEnv) {
        Log("无法定位 WebView2 入口");
        MessageBoxA(0, "WebView2Loader.dll 版本不兼容。", "Student-Nightmare-Neo", MB_ICONERROR);
        return 1;
    }
    auto fnVer = (FnGetVersion)GetProcAddress(mod, "GetAvailableCoreWebView2BrowserVersionString");
    if (fnVer) {
        LPWSTR ver = nullptr;
        if (SUCCEEDED(fnVer(nullptr, &ver)) && ver) {
            Log(std::string("WebView2 运行时: ") + WideToUtf8(ver));
            CoTaskMemFree(ver);
        } else {
            Log("警告：未检测到 WebView2 运行时");
        }
    }
    } // !g_engine

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"StudentNightmareWebView";
    // 使用编译进 exe 的图标资源（ID=1）
    wc.hIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    if (!RegisterClassW(&wc)) { Log("窗口类注册失败"); return 1; }

    std::wstring title = Utf8ToWide("Student-Nightmare-Neo");
    if (g_engine) {
        // 引擎模式：仅创建一个 message-only 消息窗口承载定时器与消息循环，不显示任何窗口
        g_hwnd = CreateWindowW(L"StudentNightmareWebView", title.c_str(), 0,
            0, 0, 0, 0, HWND_MESSAGE, nullptr, hInst, nullptr);
        if (!g_hwnd) { Log("引擎消息窗口创建失败"); return 1; }
        SetTimer(g_hwnd, 6, 1500, nullptr); // 轮询系统主题变化（与 WebView2 版一致）
        HANDLE th = CreateThread(nullptr, 0, EngineInputThread, nullptr, 0, nullptr);
        if (th) CloseHandle(th); else { Log("无法启动 stdin 读取线程"); return 1; }
    } else {
    g_hwnd = CreateWindowW(L"StudentNightmareWebView", title.c_str(),
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1040, 720,
        nullptr, nullptr, hInst, nullptr);
    if (!g_hwnd) { Log("窗口创建失败"); return 1; }
    ShowWindow(g_hwnd, nShow);
    UpdateWindow(g_hwnd);
    SetTimer(g_hwnd, 6, 1500, nullptr); // 轮询系统主题变化，兜底 WM_SETTINGCHANGE 广播

    HRESULT hr = g_createEnv(nullptr, nullptr, nullptr, new EnvHandler());
    if (FAILED(hr)) {
        Log("WebView2 环境初始化失败");
        MessageBoxA(0, "无法初始化 WebView2，请确认已安装 Edge WebView2 运行时。", "Student-Nightmare-Neo", MB_ICONERROR);
        return 1;
    }
    } // g_engine

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_controller) g_controller->Release();
    if (g_webview) g_webview->Release();
    CoUninitialize();
    return 0;
}
