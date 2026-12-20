// Copyright(c) 2026 Francis442024.All rights reserved.
// Licensed under the GNU General Public License v3.0
#pragma once
#include <SDL.h> // 包含SDL库的头文件
#include <SDL_image.h> // 包含SDL_image库的头文件
#include <SDL_ttf.h> // 包含SDL_ttf库的头文件
#include<iostream>
#include<windows.h>
#include <conio.h>
#include <stdio.h>
#include <sys/types.h>
#include<cstdlib>
#include<ctime>
#include <string>
#include <algorithm>
#include <vector>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <locale> // 添加locale头文件以支持std::wstring_convert
#include <codecvt> // 添加codecvt头文件以支持std::codecvt_utf8_utf16
#include <dwmapi.h>
#include <shellapi.h>
#pragma comment(lib, "dwmapi.lib")
#define WINDOW_W 1000
#define WINDOW_H 600

// 安全设置控制台文字颜色：GUI 子系统下没有控制台句柄时静默跳过
#define ColorText(b,q) do { HANDLE _cth = GetStdHandle(STD_OUTPUT_HANDLE); if (_cth != NULL && _cth != INVALID_HANDLE_VALUE) SetConsoleTextAttribute(_cth, (WORD)(b*16+q)); } while (0)
using namespace std;
namespace fs = std::filesystem;

// 初始化日志：把标准输出/错误输出重定向到 logs/log.txt。
// 以 "w" 模式打开，每次启动都会覆盖上一次的旧日志；
// 关闭调试控制台窗口后，所有调试输出（含启动横幅、结尾诗句等彩蛋）都会保留在这个文件里。
inline void InitLog() {
    std::error_code ec;
    fs::create_directories("logs", ec);
    FILE* f = std::freopen("logs/log.txt", "w", stdout);
    if (f) {
        // 源码中文为 GBK 字节，日志保持系统 ANSI 编码，记事本可直接正确显示
        std::freopen("logs/log.txt", "a", stderr);
        std::setvbuf(stdout, NULL, _IOLBF, 0);
        std::setvbuf(stderr, NULL, _IONBF, 0);
    }
}

// 用默认程序打开文件或网址。相比 system("start ...")，不会弹出临时控制台窗口。
inline bool OpenWithShell(const std::string& target) {
    HINSTANCE r = ShellExecuteA(NULL, "open", target.c_str(), NULL, NULL, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(r) > 32;
}

void TTF_QT(TTF_Font* ttffont) {
	TTF_CloseFont(ttffont);
	TTF_Quit(); // 退出SDL_ttf库
}
// 线性插值字节
static inline Uint8 LerpByte(float t, Uint8 a, Uint8 b) {
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    return static_cast<Uint8>(a + (b - a) * t + 0.5f);
}

// 绘制带 hover 动画的按钮：当 p=0 时为普通矩形；当 p=1 时显示叠加效果
inline void DrawHoverButton(SDL_Renderer* renderer, SDL_Rect rect, SDL_Color base, SDL_Color accent, float p) {
    if (!renderer) return;
    if (p < 0) p = 0; if (p > 1) p = 1;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    // 基础矩形
    SDL_SetRenderDrawColor(renderer, base.r, base.g, base.b, base.a);
    SDL_RenderFillRect(renderer, &rect);

    if (p > 0.001f) {
        // 叠加矩形偏移量与透明度随 p 变化
        int maxOffset = 14;
        int offset = static_cast<int>(maxOffset * p + 0.5f);

        // 叠加颜色在 base -> accent 之间插值
        Uint8 r = LerpByte(p, base.r, accent.r);
        Uint8 g = LerpByte(p, base.g, accent.g);
        Uint8 b = LerpByte(p, base.b, accent.b);
        Uint8 a = static_cast<Uint8>(base.a * (0.5f * p) + 0.5f * p * 255.0f);

        SDL_Rect over = rect;
        over.x -= offset/2; over.y -= offset/2;
        // 绘制两层叠加，营造“两个矩形重叠”的视觉
        SDL_SetRenderDrawColor(renderer, r, g, b, a);
        SDL_RenderFillRect(renderer, &over);

        SDL_Rect over2 = rect;
        over2.x += offset/2; over2.y += offset/2;
        SDL_SetRenderDrawColor(renderer, LerpByte(p, base.r, accent.r/2 + 128), LerpByte(p, base.g, accent.g/2 + 128), LerpByte(p, base.b, accent.b/2 + 128), static_cast<Uint8>(a*0.7f));
        SDL_RenderFillRect(renderer, &over2);
    }

    // 恢复到默认混合模式由调用方控制
}

auto out_TTF(SDL_Color TTF_color, SDL_Rect position, string s, SDL_Renderer* renderer, TTF_Font* ttffont) {
	SDL_Texture* TTF_texture = SDL_CreateTextureFromSurface(renderer, TTF_RenderUTF8_Blended(ttffont, s.c_str(), TTF_color));
	SDL_RenderCopy(renderer, TTF_texture, NULL, &position);
	SDL_RenderPresent(renderer);
}
//一：颜色 二：渲染器 三：字符串 四：字体 五：位置
auto ttf_nb(SDL_Color color, SDL_Renderer* renderer, string s, TTF_Font* font, SDL_Rect rect) {
	out_TTF(color, rect, s, renderer, font);
}

int someTime(int finally) {
	SYSTEMTIME time;
	GetLocalTime(&time); // 获取当前系统时间
	//printf("%04d-%02d-%02d %02d:%02d:%02d\n", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
	int get = 0;
	get = time.wDay * time.wHour * time.wYear * time.wMinute * time.wMilliseconds;
	int got = rand() % 1000, got2 = rand() % 100;
	get = (get + got) * got2;
	if (finally == 114514) {
		return get;
	}
	if (get > finally) {
		while (true) {
			get = get / 10;
			if (get < finally) {
				break;
			}
		}
	}
	if (get <= 0) {
		while (true) {
			get = time.wDay * time.wHour * time.wYear * time.wMinute * time.wMilliseconds;
			int got = rand() % 1000, got2 = rand() % 100;
			get = (get + got) * got2;
			if (get > finally) {
				while (true) {
					get = get / 10;
					if (get < finally) {
						break;
					}
				}
			}
			if ((get <= 0) == false) {
				break;
			}
		}
	}
	return get;
}

struct Circle {
	int x, y;        // 圆心坐标
	int radius;      // 半径
	SDL_Color color; // 颜色
	int value;      // 分值
};

// 纯SDL2绘制圆形
void drawCircle(SDL_Renderer* renderer, int centerX, int centerY, int radius, SDL_Color color) {
	SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
	for (int w = -radius; w <= radius; w++) {
		for (int h = -radius; h <= radius; h++) {
			if (w * w + h * h <= radius * radius) {
				SDL_RenderDrawPoint(renderer, centerX + w, centerY + h);
			}
		}
	}
}

// 圆形与矩形碰撞检测
bool checkCollision(int circleX, int circleY, int radius, SDL_Rect rect) {
	int closestX = SDL_clamp(circleX, rect.x, rect.x + rect.w);
	int closestY = SDL_clamp(circleY, rect.y, rect.y + rect.h);
	int distanceX = circleX - closestX;
	int distanceY = circleY - closestY;
	return (distanceX * distanceX + distanceY * distanceY) < (radius * radius);
}

//一：渲染器 二：字体路径 三：字体大小 四：Unicode字符串 五：颜色 六：x坐标 七：y坐标
void DrawUnicodeText(SDL_Renderer* renderer, const char* fontPath, int fontSize, const Uint16* text, SDL_Color color, int x, int y)
{
	// 初始化TTF（如果未初始化可省略）
	if (TTF_WasInit() == 0) {
		if (TTF_Init() == -1) {
			std::cerr << "TTF_Init failed: " << TTF_GetError() << std::endl;
			return;
		}
	}

	// 打开字体
	TTF_Font* font = TTF_OpenFont(fontPath, fontSize);
	if (!font) {
		std::cerr << "TTF_OpenFont failed: " << TTF_GetError() << std::endl;
		return;
	}

	// 渲染Unicode字符串为Surface
	SDL_Surface* surface = TTF_RenderUNICODE_Blended(font, text, color);
	if (!surface) {
		std::cerr << "TTF_RenderUNICODE_Blended failed: " << TTF_GetError() << std::endl;
		TTF_CloseFont(font);
		return;
	}

	// 创建纹理
	SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
	if (!texture) {
		std::cerr << "SDL_CreateTextureFromSurface failed: " << SDL_GetError() << std::endl;
		SDL_FreeSurface(surface);
		TTF_CloseFont(font);
		return;
	}

	// 计算目标矩形
	SDL_Rect dstRect = { x, y, surface->w, surface->h };

	// 拷贝到渲染器
	SDL_RenderCopy(renderer, texture, nullptr, &dstRect);

	// 释放资源
	SDL_DestroyTexture(texture);
	SDL_FreeSurface(surface);
	TTF_CloseFont(font);
}

//一：渲染器 二：图片路径 三：x坐标 四：y坐标 五：宽度 六：高度
bool DrawImage(SDL_Renderer* renderer, const char* imagePath, int x, int y, int w, int h)
{
	// 加载图片为Surface
	SDL_Surface* surface = IMG_Load(imagePath);
	if (!surface) {
		std::cerr << "IMG_Load failed: " << IMG_GetError() << std::endl;
		return false;
	}

	// 创建纹理
	SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
	SDL_FreeSurface(surface);
	if (!texture) {
		std::cerr << "SDL_CreateTextureFromSurface failed: " << SDL_GetError() << std::endl;
		return false;
	}

	// 目标矩形
	SDL_Rect dstRect = { x, y, w, h };

	// 渲染到窗口
	SDL_RenderCopy(renderer, texture, nullptr, &dstRect);

	SDL_DestroyTexture(texture);
	return true;
}

// 在指定位置绘制一个白色正方形，并在一次循环中淡入然后淡出
// renderer: SDL 渲染器
// x,y,w,h: 矩形位置和大小
// maxAlpha: 最大透明度 0-255
// durationMs: 整个淡入+淡出周期，单位毫秒
void DrawFadingSquare(SDL_Renderer* renderer, int x, int y, int w, int h, Uint8 maxAlpha = 200, int durationMs = 1200)
{
	if (!renderer) return;
	if (durationMs <= 0) durationMs = 1200;
	if (maxAlpha > 255) maxAlpha = 255;

	SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

	Uint32 start = SDL_GetTicks();
	Uint32 now = start;
	int half = durationMs / 2;

	while ((int)(now - start) < durationMs) {
		// 处理事件以保持窗口响应
		SDL_Event e;
		while (SDL_PollEvent(&e)) {
			if (e.type == SDL_QUIT) {
				// 如果收到退出事件，尽早结束动画
				now = SDL_GetTicks();
				start = now - durationMs; // 让循环结束
				break;
			}
		}

		now = SDL_GetTicks();
		int elapsed = (int)(now - start);
		if (elapsed < 0) elapsed = 0;
		if (elapsed > durationMs) elapsed = durationMs;

		// 计算当前 alpha：前半周期淡入，后半周期淡出
		Uint8 alpha;
		if (elapsed <= half) {
			float t = half == 0 ? 1.0f : (float)elapsed / (float)half;
			alpha = (Uint8)(maxAlpha * t);
		}
		else {
			float t = half == 0 ? 1.0f : (float)(elapsed - half) / (float)half;
			alpha = (Uint8)(maxAlpha * (1.0f - t));
		}

		// 清理渲染器（注意：调用此函数会清除当前渲染内容）
		SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
		SDL_RenderClear(renderer);

		// 绘制白色矩形（使用计算出的 alpha）
		SDL_SetRenderDrawColor(renderer, 255, 255, 255, alpha);
		SDL_Rect rect = { x, y, w, h };
		SDL_RenderFillRect(renderer, &rect);

		// 可选边框，使形状更清晰
		SDL_SetRenderDrawColor(renderer, 200, 200, 200, alpha);
		SDL_RenderDrawRect(renderer, &rect);

		SDL_RenderPresent(renderer);

		// 大约60 FPS
		SDL_Delay(16);
	}
}

//千万不能使用中文或者其他非ASCII字符的字符
vector<Uint16> StringToUint16(const string& str) {
	// 使用C++标准库的wstring_convert进行UTF-8到UTF-16转换
	wstring_convert<codecvt_utf8_utf16<char16_t>, char16_t> convert;
	// 将UTF-8字符串转换为UTF-16字符串
	u16string u16str = convert.from_bytes(str);

	// 创建Uint16类型的vector用于存储结果
	vector<Uint16> result;
	// 遍历UTF-16字符串，将每个字符转换为Uint16并存入vector
	for (char16_t ch : u16str) {
		result.push_back(static_cast<Uint16>(ch));
	}
	// 以0结尾，便于SDL_ttf识别字符串结束
	result.push_back(0);
	return result;
}

string Lv(int sore) {
	if (sore < 50) {
		return "Lv1";
	}
	if (sore < 100) {
		return "Lv2";
	}
	if (sore < 200) {
		return "Lv3";
	}
	if (sore < 500) {
		return "Lv4";
	}
	if (sore < 1000) {
		return "Lv5";
	}
}

int ForInt(char s) {
	if (s == '0') {
		return 0;
	}
	if (s == '1') {
		return 1;
	}
	if (s == '2') {
		return 2;
	}
	if (s == '3') {
		return 3;
	}
	if (s == '4') {
		return 4;
	}
	if (s == '5') {
		return 5;
	}
	if (s == '6') {
		return 6;
	}
	if (s == '7') {
		return 7;
	}
	if (s == '8') {
		return 8;
	}
	if (s == '9') {
		return 9;
	}
}

// 输入框函数，返回用户输入的字符串
std::string SDL_InputBox(SDL_Renderer* renderer, TTF_Font* font, int x, int y, int w, int h, SDL_Color after, SDL_Color before) {
	std::string inputText;
	bool done = false;
	SDL_StartTextInput();

	while (!done) {
		SDL_Event e;
		while (SDL_PollEvent(&e)) {
			if (e.type == SDL_QUIT) {
				done = true;
				return "Esc";
			}
			else if (e.type == SDL_TEXTINPUT) {
				// 添加输入字符
				inputText += e.text.text;
			}
			else if (e.type == SDL_KEYDOWN) {
				if (e.key.keysym.sym == SDLK_BACKSPACE && !inputText.empty()) {
					// 删除最后一个字符
					inputText.pop_back();
				}
				else if (e.key.keysym.sym == SDLK_SPACE) {
					SDL_Rect rect = { 5, 5, WINDOW_W - 10, WINDOW_H - 10 };
					SDL_SetRenderDrawColor(renderer, after.r, after.g, after.b, after.a);
					SDL_RenderDrawRect(renderer, &rect);
					SDL_RenderPresent(renderer);
					SDL_Delay(50);
					SDL_SetRenderDrawColor(renderer, before.r, before.g, before.b, before.a);
					SDL_RenderClear(renderer);
					SDL_RenderPresent(renderer);
					// 回车结束输入
					done = true;
				}
			}
		}

		// 清屏
		SDL_SetRenderDrawColor(renderer, before.r, before.g, before.b, before.a);
		SDL_RenderClear(renderer);

		// 画输入框（白色边框）
		SDL_Rect inputRect = { x, y, w, h };
		SDL_SetRenderDrawColor(renderer, after.r, after.g, after.b, after.a);
		SDL_RenderDrawRect(renderer, &inputRect);

		// 渲染输入的文字
		if (!inputText.empty()) {
			SDL_Color textColor = { after.r, after.g, after.b, after.a };
			SDL_Surface* textSurface = TTF_RenderUTF8_Blended(font, inputText.c_str(), textColor);
			SDL_Texture* textTexture = SDL_CreateTextureFromSurface(renderer, textSurface);
			SDL_Rect textRect = { x + 5, y + 5, textSurface->w, textSurface->h };
			SDL_RenderCopy(renderer, textTexture, NULL, &textRect);
			SDL_FreeSurface(textSurface);
			SDL_DestroyTexture(textTexture);
		}

		SDL_RenderPresent(renderer);
		SDL_Delay(16); // 简单限帧
	}

	SDL_StopTextInput();
	return inputText;
}

struct SDL_COLOR
{
	int r, g, b, a;
	SDL_Color color;
	SDL_COLOR() {

	}
	SDL_COLOR(int r, int g, int b, int a) :r(r), g(g), b(b), a(a) {
		Uint8 R, G, B, A;
		R = static_cast<Uint8>(r);
		G = static_cast<Uint8>(g);
		B = static_cast<Uint8>(b);
		A = static_cast<Uint8>(a);
		this->color = { R,G,B,A };
	}
};

// 液态玻璃效果绘制函数
//第一个：render 第二个：x坐标 第三个：y坐标 第四个：宽 第五个：高 第六个：透明度
void DrawLiquidGlass(SDL_Renderer* renderer, int x, int y, int w, int h, Uint8 alpha)
{
	// 1. 绘制半透明底色（淡灰色）
	SDL_Color baseColor = { 220, 220, 230, alpha }; // 玻璃底色
	SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(renderer, baseColor.r, baseColor.g, baseColor.b, baseColor.a);
	SDL_Rect glassRect = { x, y, w, h };
	SDL_RenderFillRect(renderer, &glassRect);

	// 2. 绘制顶部高光渐变
	for (int i = 0; i < h / 3; ++i) {
		Uint8 highlightAlpha = static_cast<Uint8>((std::max)(0, alpha - i * 2));
		SDL_SetRenderDrawColor(renderer, 255, 255, 255, highlightAlpha);
		SDL_Rect highlightRect = { x, y + i, w, 1 };
		SDL_RenderFillRect(renderer, &highlightRect);
	}

	// 3. 绘制底部暗色渐变
	for (int i = 0; i < h / 4; ++i) {
		Uint8 shadowAlpha = static_cast<Uint8>((std::max)(0, alpha - i * 3));
		SDL_SetRenderDrawColor(renderer, 180, 180, 200, shadowAlpha);
		SDL_Rect shadowRect = { x, y + h - i - 1, w, 1 };
		SDL_RenderFillRect(renderer, &shadowRect);
	}

	// 4. 可选：绘制玻璃边框
	SDL_SetRenderDrawColor(renderer, 200, 200, 220, alpha);
	SDL_RenderDrawRect(renderer, &glassRect);

	// 5. 可选：添加圆角（简单模拟，实际圆角建议用SDL_gfx或自定义算法）
	// 这里只是简单的直角矩形，圆角可后续补充
}
void dev() {

	ColorText(0, 4); // 红色字体
	std::cout << "##########################################" << std::endl;
	std::cout << "#                                        #" << std::endl;
	std::cout << "#      该副本不是正版，内部测试版本      #" << std::endl;
	std::cout << "#                                        #" << std::endl;
	std::cout << "##########################################" << std::endl;
	ColorText(0, 7); // 重置颜色
}

void NextPart(SDL_Renderer* win, SDL_Color after, SDL_Color before) {
	// 六个方块的位置（与主界面一致）
	// 将六个方块分成 3 列 2 行，覆盖整个窗口
	int base_bw = WINDOW_W / 3;
	int rem_w = WINDOW_W - base_bw * 3; // 余数分配到最后一列
	int base_bh = WINDOW_H / 2;
	int rem_h = WINDOW_H - base_bh * 2; // 余数分配到最后一行

	int bw0 = base_bw;
	int bw1 = base_bw;
	int bw2 = base_bw + rem_w; // 把余数加到最后一列
	int bh0 = base_bh;
	int bh1 = base_bh + rem_h; // 把余数加到最后一行

	std::vector<SDL_Rect> blocks = {
		{ 0, 0, bw0, bh0 },
		{ bw0, 0, bw1, bh0 },
		{ bw0 + bw1, 0, bw2, bh0 },
		{ 0, bh0, bw0, bh1 },
		{ bw0, bh0, bw1, bh1 },
		 { bw0 + bw1, bh0, bw2, bh1 }
	};

    // 动画参数
    const int num = (int)blocks.size();
    const int fadeDur = 250;    // 每个方块淡入持续时间（ms）
    const int stagger = 80;     // 每个方块开始时间间隔（ms）
    const Uint8 blockMaxAlpha = 220; // 方块最大透明度

    SDL_SetRenderDrawBlendMode(win, SDL_BLENDMODE_BLEND);

    Uint32 seqStart = SDL_GetTicks();
    const int totalSeqDur = (num - 1) * stagger + fadeDur;

    auto lerp = [](float t, int a, int b) -> Uint8 {
        if (t <= 0.0f) return static_cast<Uint8>(a);
        if (t >= 1.0f) return static_cast<Uint8>(b);
        return static_cast<Uint8>(a + (b - a) * t + 0.5f);
    };

    while (true) {
        // 保持窗口响应
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) return; // 直接返回以便外层处理
        }

        Uint32 now = SDL_GetTicks();
        int elapsed = (int)(now - seqStart);

        // 在已有画面上绘制覆盖方块，使过渡与主题颜色相关
        for (int i = 0; i < num; ++i) {
            int startOffset = i * stagger;
            float p = 0.0f;
            if (elapsed < startOffset) {
                p = 0.0f;
            }
            else if (elapsed >= startOffset + fadeDur) {
                p = 1.0f;
            }
            else {
                p = (float)(elapsed - startOffset) / (float)fadeDur;
            }

            if (p <= 0.0f) continue;

            // 颜色在 before -> after 之间插值
            Uint8 r = lerp(p, before.r, after.r);
            Uint8 g = lerp(p, before.g, after.g);
            Uint8 b = lerp(p, before.b, after.b);
            Uint8 a = static_cast<Uint8>(blockMaxAlpha * p);

            SDL_SetRenderDrawColor(win, r, g, b, a);
            SDL_RenderFillRect(win, &blocks[i]);
        }

        // 全屏叠加：从 before 渐变到 after，alpha 随序列进度增加
        float seqProg = 0.0f;
        if (elapsed <= 0) seqProg = 0.0f;
        else if (elapsed >= totalSeqDur) seqProg = 1.0f;
        else seqProg = (float)elapsed / (float)totalSeqDur;

        Uint8 or_ = lerp(seqProg, before.r, after.r);
        Uint8 og = lerp(seqProg, before.g, after.g);
        Uint8 ob = lerp(seqProg, before.b, after.b);
        Uint8 oa = static_cast<Uint8>(255 * seqProg);

        if (oa > 0) {
            SDL_SetRenderDrawColor(win, or_, og, ob, oa);
            SDL_Rect full = { 0, 0, WINDOW_W, WINDOW_H };
            SDL_RenderFillRect(win, &full);
        }

        SDL_RenderPresent(win);

        if (elapsed >= totalSeqDur) break;
        SDL_Delay(16);
    }

    // 最终以目标主题色清屏并结束
    SDL_SetRenderDrawColor(win, after.r, after.g, after.b, after.a);
    SDL_RenderClear(win);
    SDL_RenderPresent(win);
    SDL_SetRenderDrawBlendMode(win, SDL_BLENDMODE_NONE);
}


// 获取系统主题颜色（Windows强调色或高亮色）
SDL_Color getSystemThemeColor() {
	SDL_Color color;

	// 尝试获取Windows的Accent Color（强调色）
	DWORD accentColor = 0;
	BOOL opaque = FALSE;
	HRESULT hr = DwmGetColorizationColor(&accentColor, &opaque);

	if (SUCCEEDED(hr)) {
		// 成功获取到强调色
		color.r = (accentColor >> 16) & 0xFF;  // 红色分量
		color.g = (accentColor >> 8) & 0xFF;   // 绿色分量
		color.b = accentColor & 0xFF;          // 蓝色分量
		color.a = 255;                         // Alpha值
	}
	else {
		// 如果获取强调色失败，回退到系统高亮色
		COLORREF systemColor = GetSysColor(COLOR_HIGHLIGHT);
		color.r = GetRValue(systemColor);
		color.g = GetGValue(systemColor);
		color.b = GetBValue(systemColor);
		color.a = 255;
	}

	// 如果获取到的颜色仍然是默认的Windows蓝色(0x0078D7)，尝试获取其他颜色
	if (color.r == 0 && color.g == 120 && color.b == 215) {  // 检查是否为默认蓝色
		// 尝试获取其他系统颜色
		COLORREF windowColor = GetSysColor(COLOR_ACTIVECAPTION);
		if (windowColor != RGB(0, 120, 215)) {  // 如果不是默认蓝色
			color.r = GetRValue(windowColor);
			color.g = GetGValue(windowColor);
			color.b = GetBValue(windowColor);
		}
		else {
			// 如果还是默认色，尝试窗口文本色
			COLORREF textColor = GetSysColor(COLOR_BTNTEXT);
			color.r = GetRValue(textColor);
			color.g = GetGValue(textColor);
			color.b = GetBValue(textColor);
		}
	}
	return color;
}