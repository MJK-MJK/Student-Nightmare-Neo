// Copyright(c) 2026 Francis442024.All rights reserved.
// Licensed under the GNU General Public License v3.0
#include "TTF_NB.h"

#undef main
int main(int argc, char* argv[]) {
	InitLog(); // 日志写入 logs/log.txt（每次启动覆盖旧日志）
	dev();
	SDL_Init(SDL_INIT_VIDEO); // 初始化SDL视频子系统

	SDL_Window* window = SDL_CreateWindow(
		"无边框透明窗口",
		SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		400, 400,
		SDL_WINDOW_SHOWN | SDL_WINDOW_BORDERLESS
	);
	SDL_Renderer* look = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
	SDL_SetRenderDrawColor(look, 255, 255, 255, 0);
	DrawImage(look, "look.bmp", 1, 1, 400, 400);
	SDL_RenderPresent(look);

	//开始初始化
	SDL_Init(SDL_INIT_AUDIO);
	TTF_Init(); // 初始化SDL_ttf库

    // 注意：after 的 alpha 必须为 255（不透明），否则用它绘制的文字会看不见
    SDL_Color after = { 255,255,255,255 }, before = { 0,0,0,255 }, middle = getSystemThemeColor();
    // 按钮边框粗细（像素）
    int rim = 3;
    int score = 0;
    // 可调整的按钮大小和动画速度（由“个性化”页面的滑块控制）
    int ButtonSize = 220; // 初始按钮大小
    int animationSpeed = 3; // 初始动画速度（或边框粗细感）

	//检测系统主题（深/浅）
	HKEY hKey;
	const char* subKey = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
	const char* valueName = "AppsUseLightTheme";
	DWORD value = -1;
	DWORD valueSize = sizeof(DWORD);
	if (RegOpenKeyEx(HKEY_CURRENT_USER, subKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS)
	{
		HRESULT hr = RegGetValue(hKey, nullptr, valueName, RRF_RT_REG_DWORD, nullptr, &value, &valueSize);
		if (hr != S_OK)
		{
			value = -1;    // 不要假定该键必须存在，如果找不到将返回默认值
		}
		RegCloseKey(hKey);
	}
	string theme;
    if (value == 0)
    {
        std::cout << "Dark" << endl;
        // 使用白字不透明作为强调色
        after = { 255,255,255,255 }, before = { 0,0,0,255 };
        theme = "Dark";
        // 当前使用暗色主题
    }
    else if (value == 1)
    {
        std::cout << "Light" << endl;
        // 对于亮色主题，before 应该是白色且不透明（alpha=255），否则清屏可能变透明导致显示异常
        after = { 0,0,0,255 }, before = { 255,255,255,255 };
        theme = "Light";
        // 当前使用亮色主题
    }
    else
    {
        after = { 0,0,0,255 }, before = { 255,255,255,255 };
        std::cout << "NULL" << endl;
        theme = "Dark";
        // 无法确定当前主题
    }

	//检测是否是第一次使用
	if (fs::exists("D:\\NoFirst.sn")) {
		std::cout << "不是第一次使用" << std::endl;
	}
	else {
		std::cout << "新用户！" << std::endl;
		std::string filePath = "D:\\NoFirst.sn";
		std::ofstream outFile(filePath);
		if (outFile.is_open()) {
			outFile << "恭喜你已经成为了学生噩梦软件的用户！！！" << "\n";
			outFile << "Congratulations! You have become a user of the Student-Nightmare software!!!" << "\n";
			outFile.close();
			std::cout << "已经生成了识别文件在D盘！" << std::endl;
			theme = "Dark";
			std::cout << "已经自动调整成暗黑模式！";
		}
		else {
			ColorText(0, 4); // 红色字体
			std::cerr << "我操了！无法创建或写入文件！" << std::endl;
			ColorText(0, 7); // 重置颜色
		}
	}

	TTF_Font* font = TTF_OpenFont("msyh.ttc", 24); // 打开字体文件
	const char* char_font = "msyh.ttc";
	printf("Theme color: #%02X%02X%02X\n", after.r, after.g, after.b);
	SDL_Delay(2000);
	SDL_DestroyWindow(window);
	SDL_DestroyRenderer(look);

	window = SDL_CreateWindow("Student-NightmareForYou",
		SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, WINDOW_W, WINDOW_H, SDL_WINDOW_SHOWN);
	SDL_Renderer* win = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);

    // create system cursors (arrow and hand)
    SDL_Cursor* arrowCursor = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW);
    SDL_Cursor* handCursor = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_HAND);
    SDL_SetCursor(arrowCursor);

	//SDL_Delay(3000);
start:
	NextPart(win, before, after);
	middle = getSystemThemeColor();
	SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
        // 每帧先用背景色清屏（使用 before 作为背景色）
        SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
        SDL_RenderClear(win);

	Uint16 text2[100] = { 0x0053 ,0x0074 ,0x0075 ,0x0064 ,0x0065 ,0x006E ,0x0074 ,0x002D, 0x004E,0x0069,0x0067,	0x0068,	0x0074,	0x006D,	0x0061,	0x0072,	0x0065,0 };
	DrawUnicodeText(win, char_font, 48, text2, { after.r, after.g, after.b, after.a }, 290, 10);
	// 设置渲染颜色为白色
	SDL_SetRenderDrawColor(win, after.r, after.g, after.b, after.a);

    // 定义按钮大小（正方形，可调）并将三列两行水平居中，间距较小
    const int gap = 25; // 列间间距（较小）

    int totalButtonsWidth = 3 * ButtonSize + 2 * gap;
    int left = (WINDOW_W - totalButtonsWidth) / 2; // 使左右留白相等
    if (left < 0) left = 0;

    int x0 = left;
    int x1 = x0 + ButtonSize + gap;
    int x2 = x1 + ButtonSize + gap;
    // 使上下行与左右列间距相等（垂直间距 = gap），并垂直居中两行按钮
    int totalButtonsHeight = 2 * ButtonSize + gap;
    int top = (WINDOW_H - totalButtonsHeight) / 2;
    if (top < 0) top = 0;
    int y0 = top;
    int y1 = y0 + ButtonSize + gap;

    SDL_Rect btns[6];
    btns[0] = { x0, y0, ButtonSize, ButtonSize };
    btns[1] = { x1, y0, ButtonSize, ButtonSize };
    btns[2] = { x2, y0, ButtonSize, ButtonSize };
    btns[3] = { x0, y1, ButtonSize, ButtonSize };
    btns[4] = { x1, y1, ButtonSize, ButtonSize };
    btns[5] = { x2, y1, ButtonSize, ButtonSize };

    // 保留 square 变量以兼容后续代码路径（不改动原结构）
    SDL_Rect square;

	// 显示渲染结果
	SDL_RenderPresent(win);
	SDL_Event event;
	string What;
	string touch = "NULL";
	bool running = true;

    // helper: draw a rectangle with thickness `thickness` by drawing concentric rects
    auto drawThickRect = [&](SDL_Renderer* renderer, const SDL_Rect& rect, int thickness) {
        for (int t = 0; t < thickness; ++t) {
            SDL_Rect r2 = { rect.x - t, rect.y - t, rect.w + 2 * t, rect.h + 2 * t };
            SDL_RenderDrawRect(renderer, &r2);
        }
    };
    while (running) {

        // 每帧先读取鼠标位置并决定悬停状态（这样渲染时能立即生效）
        int mouseX = 0, mouseY = 0;
        SDL_GetMouseState(&mouseX, &mouseY);
        if ((mouseX >= btns[0].x && mouseX <= btns[0].x + btns[0].w) && (mouseY >= btns[0].y && mouseY <= btns[0].y + btns[0].h)) {
            touch = "大闯关";
        }
        else if ((mouseX >= btns[1].x && mouseX <= btns[1].x + btns[1].w) && (mouseY >= btns[1].y && mouseY <= btns[1].y + btns[1].h)) {
            touch = "做作业";
        }
        else if ((mouseX >= btns[2].x && mouseX <= btns[2].x + btns[2].w) && (mouseY >= btns[2].y && mouseY <= btns[2].y + btns[2].h)) {
            touch = "测试";
        }
        else if ((mouseX >= btns[3].x && mouseX <= btns[3].x + btns[3].w) && (mouseY >= btns[3].y && mouseY <= btns[3].y + btns[3].h)) {
            touch = "智能";
        }
        else if ((mouseX >= btns[4].x && mouseX <= btns[4].x + btns[4].w) && (mouseY >= btns[4].y && mouseY <= btns[4].y + btns[4].h)) {
            touch = "游戏";
        }
        else if ((mouseX >= btns[5].x && mouseX <= btns[5].x + btns[5].w) && (mouseY >= btns[5].y && mouseY <= btns[5].y + btns[5].h)) {
            touch = "设置";
        }
        else {
            touch = "NULL";
        }

        // 每帧清屏前确保使用背景色 `before`
        SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
        SDL_RenderClear(win);

        // 每帧重绘窗口顶部标题，确保标题一直显示
        DrawUnicodeText(win, char_font, 48, text2, { after.r, after.g, after.b, after.a }, 290, 10);

        // 绘制正方形按钮（白色基础）并在悬停时绘制彩色边框
        for (int i = 0; i < 6; ++i) {
            SDL_SetRenderDrawColor(win, after.r, after.g, after.b, after.a);
            SDL_RenderFillRect(win, &btns[i]);
        }

        // 悬停边框（使用 middle 颜色），使用 rim 控制粗细
        SDL_SetRenderDrawColor(win, middle.r, middle.g, middle.b, middle.a);
        if (touch == "大闯关") drawThickRect(win, btns[0], rim);
        if (touch == "做作业") drawThickRect(win, btns[1], rim);
        if (touch == "测试") drawThickRect(win, btns[2], rim);
        if (touch == "智能") drawThickRect(win, btns[3], rim);
        if (touch == "游戏") drawThickRect(win, btns[4], rim);
        if (touch == "设置") drawThickRect(win, btns[5], rim);

		// 水平居中到第一个按钮，垂直居中到按钮内部
		int up = 10;
        Uint16 text3[100] = { 0x5927,0x95EF,0x5173,0 };//大闯关
        if (touch != "大闯关") {
            DrawUnicodeText(win, char_font, 48, text3, { before.r, before.g, before.b, before.a }, btns[0].x + (ButtonSize - 3 * 48) / 2, btns[0].y + (ButtonSize - 48) / 2 - up);
        }
        Uint16 text4[100] = { 0x4F5C,0x4E1A,0 };//作业
        if (touch != "做作业") {
            DrawUnicodeText(win, char_font, 48, text4, { before.r, before.g, before.b, before.a }, btns[1].x + (ButtonSize - 2 * 48) / 2, btns[1].y + (ButtonSize - 48) / 2 - up);
        }
        Uint16 text5[100] = { 0x6D4B,0x8BD5,0 };//测试
        if (touch != "测试") {
            DrawUnicodeText(win, char_font, 48, text5, { before.r, before.g, before.b, before.a }, btns[2].x + (ButtonSize - 2 * 48) / 2, btns[2].y + (ButtonSize - 48) / 2 - up);
        }
        Uint16 text6[100] = { 0x4EBA,0x5DE5,0x667A,0x80FD,0 };//人工智能
        if (touch != "智能") {
            DrawUnicodeText(win, char_font, 48, text6, { before.r, before.g, before.b, before.a }, btns[3].x + (ButtonSize - 4 * 48) / 2, btns[3].y + (ButtonSize - 48) / 2 - up);
        }
        Uint16 text7[100] = { 0x6E38,0x620F,0 };//游戏
        if (touch != "游戏") {
            DrawUnicodeText(win, char_font, 48, text7, { before.r, before.g, before.b, before.a }, btns[4].x + (ButtonSize - 2 * 48) / 2, btns[4].y + (ButtonSize - 48) / 2 - up);
        }
        Uint16 text8[100] = { 0x8BBE,0x7F6E,0 };//设置
        if (touch != "设置") {
            DrawUnicodeText(win, char_font, 48, text8, { before.r, before.g, before.b, before.a }, btns[5].x + (ButtonSize - 2 * 48) / 2, btns[5].y + (ButtonSize - 48) / 2 - up);
        }

		if (touch == "大闯关") {
			Uint16 text3[100] = { 0x5927,0x95EF,0x5173,0 };//大闯关
            DrawUnicodeText(win, char_font, 48, text3, { middle.r, middle.g, middle.b, middle.a }, btns[0].x + (ButtonSize - 3 * 48) / 2, btns[0].y + (ButtonSize - 48) / 2 - up);
		}
		if (touch == "做作业") {
			Uint16 text4[100] = { 0x4F5C,0x4E1A,0 };//作业
            DrawUnicodeText(win, char_font, 48, text4, { middle.r, middle.g, middle.b, middle.a }, btns[1].x + (ButtonSize - 2 * 48) / 2, btns[1].y + (ButtonSize - 48) / 2 - up);
		}
		if (touch == "测试") {
			Uint16 text5[100] = { 0x6D4B,0x8BD5,0 };//测试
            DrawUnicodeText(win, char_font, 48, text5, { middle.r, middle.g, middle.b, middle.a }, btns[2].x + (ButtonSize - 2 * 48) / 2, btns[2].y + (ButtonSize - 48) / 2 - up);
		}
		if (touch == "智能") {
			Uint16 text6[100] = { 0x4EBA,0x5DE5,0x667A,0x80FD,0 };//人工智能
            DrawUnicodeText(win, char_font, 48, text6, { middle.r, middle.g, middle.b, middle.a }, btns[3].x + (ButtonSize - 4 * 48) / 2, btns[3].y + (ButtonSize - 48) / 2 - up);
		}
		if (touch == "游戏") {
			Uint16 text7[100] = { 0x6E38,0x620F,0 };//游戏
            DrawUnicodeText(win, char_font, 48, text7, { middle.r, middle.g, middle.b, middle.a }, btns[4].x + (ButtonSize - 2 * 48) / 2, btns[4].y + (ButtonSize - 48) / 2 - up);
		}
        if (touch == "设置") {
            Uint16 text8[100] = { 0x8BBE,0x7F6E,0 };//设置
            DrawUnicodeText(win, char_font, 48, text8, { middle.r, middle.g, middle.b, middle.a }, btns[5].x + (ButtonSize - 2 * 48) / 2, btns[5].y + (ButtonSize - 48) / 2 - up);
        }

        // 把本帧的渲染内容提交到屏幕，确保按钮和文字即时可见
        SDL_RenderPresent(win);

        // 处理事件：只负责退出和点击（点击时根据当前鼠标位置判定按下的是哪个按钮）
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running = false;
            }
            if (event.type == SDL_MOUSEBUTTONDOWN) {
                if (touch == "大闯关") {
                    std::cout << 1 << " 让我们大闯关！" << endl;
                    What = "大闯关";
                    running = false;
                    break;
                }
                if (touch == "做作业") {
                    std::cout << 2 << " 让我们做作业！" << endl;
                    What = "做作业";
                    running = false;
                    break;
                }
                if (touch == "测试") {
                    std::cout << 3 << " 让我们测试自己!" << endl;
                    What = "测试";
                    running = false;
                    break;
                }
                if (touch == "智能") {
                    std::cout << 4 << " 让我们智能！" << endl;
                    What = "智能";
                    running = false;
                    break;
                }
                if (touch == "游戏") {
                    std::cout << 5 << " 让我们打游戏！" << endl;
                    What = "游戏";
                    running = false;
                    break;
                }
                if (touch == "设置") {
                    std::cout << 6 << " 让我们设置！" << endl;
                    What = "设置";
                    running = false;
                    break;
                }
            }
        }
	}

	//场景切换动画
	NextPart(win, before,after);


	SDL_SetRenderDrawColor(win, after.r, after.g, after.b, after.a);

	if (What == "大闯关") {
		SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
		SDL_RenderClear(win);
		SDL_RenderPresent(win);
		Uint16 text9[100] = { 0x4F60 ,0x7684 ,0x79EF ,0x5206 ,0x662F ,0 };
		DrawUnicodeText(win, char_font, 48, text9, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 130, 100);
		string text_ = to_string(score);
		vector<Uint16> u16 = StringToUint16(text_);
		DrawUnicodeText(win, char_font, 48, u16.data(), { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - (text_.size() * 48) / 2, 160);
		SDL_RenderPresent(win);
		SDL_Delay(2000);
		SDL_RenderClear(win);
		while (true) {
			string level = Lv(score);
			SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
			int one = 0, two = 0, da = 0;
			char symbol = ' ';
			if (level == "Lv1") {
				one = someTime(50);
				two = someTime(50);
				da = one + two;
				symbol = '+';
			}
			if (level == "Lv2") {
				int less = someTime(200);
				if (less % 2 == 0) {
					symbol = '+';
					one = someTime(100);
					two = someTime(100);
					da = one + two;
				}
				else {
					symbol = '-';
					one = someTime(150);
					two = someTime(100);
					if (one < two) {
						swap(one, two);
					}
					da = one - two;
				}
			}
			if (level == "Lv3") {
				int less = someTime(200);
				if (less % 4 == 0) {
					symbol = '+';
					one = someTime(150);
					two = someTime(150);
					da = one + two;
				}
				if (less % 4 == 1) {
					symbol = '-';
					one = someTime(200);
					two = someTime(100);
					if (one < two) {
						swap(one, two);
					}
					da = one - two;
				}
				if (less % 4 == 2) {
					symbol = '*';
					one = someTime(30);
					two = someTime(20);
					da = one * two;
				}
				if (less % 4 == 3) {
					symbol = '/';
					two = someTime(50);
					one = two * someTime(15);
					da = one / two;
				}
			}

			Uint16 text10[100] = { 0x5206,0x6570,0xFF1A ,0 };
			DrawUnicodeText(win, char_font, 48, text10, { after.r, after.g, after.b, after.a }, 1, 1);
			text_ = to_string(score);
			u16 = StringToUint16(text_);
			DrawUnicodeText(win, char_font, 48, u16.data(), { after.r, after.g, after.b, after.a }, 48 * 3, 1);

			string topuc = to_string(one) + ' ' + symbol + ' ' + to_string(two) + " = ";
			int daBeta = 0;
			u16 = StringToUint16(topuc);
			DrawUnicodeText(win, char_font, 100, u16.data(), { after.r, after.g, after.b, after.a }, 1, WINDOW_H / 2 - 100);

			SDL_RenderPresent(win);

			bool OK = true;
			while (OK) {
				SDL_Event event;
				while (SDL_PollEvent(&event)) {
					if (event.type == SDL_KEYDOWN) {
						if (event.key.keysym.sym >= SDLK_0 && event.key.keysym.sym <= SDLK_9) {
							char sym = event.key.keysym.sym;
							topuc = topuc + sym;
							daBeta = daBeta * 10 + ForInt(sym);
							std::cout << topuc << endl;
							SDL_RenderClear(win);
							u16 = StringToUint16(topuc);
							DrawUnicodeText(win, char_font, 100, u16.data(), { after.r, after.g, after.b, after.a }, 1, WINDOW_H / 2 - 100);

							Uint16 text10[100] = { 0x5206,0x6570,0xFF1A ,0 };
							DrawUnicodeText(win, char_font, 48, text10, { after.r, after.g, after.b, after.a }, 1, 1);
							text_ = to_string(score);
							u16 = StringToUint16(text_);
							DrawUnicodeText(win, char_font, 48, u16.data(), { after.r, after.g, after.b, after.a }, 48 * 3, 1);
							SDL_RenderPresent(win);
						}

						if (event.key.keysym.sym == SDLK_SPACE) {
							bool isTrue = false;
							if (daBeta == da) {
								score = score + 5;
								std::cout << "Ture!!!" << endl;
								isTrue = true;
							}
							else {
								std::cout << "False!!!" << endl;
								isTrue = false;
								score = score - 8;
							}
							SDL_Rect rect = { 5, 5, WINDOW_W - 10, WINDOW_H - 10 };
							if (isTrue == true) {
								SDL_SetRenderDrawColor(win, 0, 255, 0, 255);
								SDL_RenderDrawRect(win, &rect);
							}
							if (isTrue == false) {
								SDL_SetRenderDrawColor(win, 255, 0, 0, 255);
								SDL_RenderDrawRect(win, &rect);
							}
							SDL_RenderPresent(win);
							SDL_Delay(50);
							SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
							SDL_RenderClear(win);
							SDL_RenderPresent(win);
							OK = false;
							break;
						}

						if (event.key.keysym.sym == SDLK_ESCAPE) {
							goto start;
						}
					}
				}
			}
			SDL_RenderPresent(win);
			//SDL_Delay(5000);
		}

	}

	if (What == "做作业") {
		SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
		SDL_RenderClear(win);
		Uint16 text9[100] = { 0x7B49,0x7EA7,0 };
		DrawUnicodeText(win, char_font, 48, text9, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48, WINDOW_H / 2 - 100);
		string Lv_ = Lv(score);
		//Uint16 u16 = StringToUint16(Lv_);
		std::vector<Uint16> u16Vector = StringToUint16(Lv_);
		DrawUnicodeText(win, char_font, 60, u16Vector.data(), { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48, WINDOW_H / 2 - 50);
		SDL_RenderPresent(win);
		SDL_Delay(3000);
		SDL_RenderClear(win);

		Uint16 text10[100] = { 0x6B63,0x5728,0x5199,0x5165,0x2026,0 };
		DrawUnicodeText(win, char_font, 48, text10, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48 * 2, WINDOW_H / 2 - 100);
		SDL_RenderPresent(win);

		const char* fileName = "HomeWork.txt"; // 要删除的文件名

		if (std::remove(fileName) == 0) {
			std::cout << "成功删除文件: " << fileName << std::endl;
		}
		else {
			ColorText(0, 4); // 红色字体
			std::perror("删除失败"); // 其实不是错误而是没有用过
			ColorText(0, 1);
		}

		string da;
		//制作作业
		string YourWork;
		for (int i = 1; i <= 100; i++) {
			int one = 0;
			int two = 0;
			char symbol = ' ';

			if (Lv_ == "Lv1") {
				one = someTime(50);
				two = someTime(50);
				symbol = '+';
			}
			if (Lv_ == "Lv2") {
				int less = someTime(200);
				if (less % 2 == 0) {
					symbol = '+';
					one = someTime(100);
					two = someTime(100);
				}
				else {
					symbol = '-';
					one = someTime(150);
					two = someTime(100);
					if (one < two) {
						swap(one, two);
					}
				}
			}
			if (Lv_ == "Lv3") {
				int less = someTime(200);
				if (less % 4 == 0) {
					symbol = '+';
					one = someTime(150);
					two = someTime(150);
				}
				if (less % 4 == 1) {
					symbol = '-';
					one = someTime(200);
					two = someTime(100);
					if (one < two) {
						swap(one, two);
					}
				}
				if (less % 4 == 2) {
					symbol = '*';
					one = someTime(30);
					two = someTime(20);
				}
				if (less % 4 == 3) {
					symbol = '/';
					two = someTime(50);
					one = two * someTime(15);
				}
			}

			da = da + to_string(one) + symbol + to_string(two) + "=         ";
		}

		// 创建并写入文件
		std::ofstream outFile("HomeWork.txt", std::ios::out | std::ios::binary);
		if (outFile.is_open()) {
			//outFile << "这就是你的作业，使了劲的做吧！！！\n";
			outFile << "This is your homework. But why don't I write in Chinese? Then you've asked the right person. I... I just can't write in Chinese!!!\n";
			outFile << da << "\n";
			outFile.close();
			std::cout << "文件已成功写入当前目录：" << fileName << std::endl;
			da = "  ";
		}
		else {
			ColorText(0, 4); // 红色字体
			std::cerr << "我操了！无法创建或写入文件！" << std::endl;
			ColorText(0, 7);
			goto start;
		}

		// 尝试用默认程序打开文件（Windows）
		std::cout << "别急！！！在开了在开了！！！" << std::endl;
		if (!OpenWithShell(fileName)) {
			std::cerr << "我操了，打不开了！！！" << std::endl;
		}

		goto start;
	}

	if (What == "测试") {
		SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
		SDL_RenderClear(win);
		Uint16 text9[100] = { 0x7B49,0x7EA7,0 };
		DrawUnicodeText(win, char_font, 48, text9, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48, WINDOW_H / 2 - 100);
		string Lv_ = Lv(score);
		//Uint16 u16 = StringToUint16(Lv_);
		std::vector<Uint16> u16Vector = StringToUint16(Lv_);
		DrawUnicodeText(win, char_font, 60, u16Vector.data(), { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48, WINDOW_H / 2 - 50);
		SDL_RenderPresent(win);
		SDL_Delay(3000);
		SDL_RenderClear(win);
		SDL_RenderPresent(win);
		string level = Lv(score);
		int True = 0, False = 0;
		string text_;
		vector<Uint16> u16;
		SDL_RenderClear(win);

		SYSTEMTIME time1;
		GetLocalTime(&time1);

		for (int i = 1; i <= 50; i++) {
			SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
			int one = 0, two = 0, da = 0;
			char symbol = ' ';
			if (level == "Lv1") {
				one = someTime(50);
				two = someTime(50);
				da = one + two;
				symbol = '+';
			}
			if (level == "Lv2") {
				int less = someTime(200);
				if (less % 2 == 0) {
					symbol = '+';
					one = someTime(100);
					two = someTime(100);
					da = one + two;
				}
				else {
					symbol = '-';
					one = someTime(150);
					two = someTime(100);
					if (one < two) {
						swap(one, two);
					}
					da = one - two;
				}
			}
			if (level == "Lv3") {
				int less = someTime(200);
				if (less % 4 == 0) {
					symbol = '+';
					one = someTime(150);
					two = someTime(150);
					da = one + two;
				}
				if (less % 4 == 1) {
					symbol = '-';
					one = someTime(200);
					two = someTime(100);
					if (one < two) {
						swap(one, two);
					}
					da = one - two;
				}
				if (less % 4 == 2) {
					symbol = '*';
					one = someTime(30);
					two = someTime(20);
					da = one * two;
				}
				if (less % 4 == 3) {
					symbol = '/';
					two = someTime(50);
					one = two * someTime(15);
					da = one / two;
				}
			}

			Uint16 text10[100] = { 0x4F59,0x5269,0x9898,0x76EE,0xFF1A ,0 };
			DrawUnicodeText(win, char_font, 48, text10, { after.r, after.g, after.b, after.a }, 1, 1);
			string text_ = to_string(50 - i);
			vector<Uint16> u16 = StringToUint16(text_);
			DrawUnicodeText(win, char_font, 48, u16.data(), { after.r, after.g, after.b, after.a }, 48 * 5, 1);

			string topuc = to_string(one) + ' ' + symbol + ' ' + to_string(two) + " = ";
			int daBeta = 0;
			u16 = StringToUint16(topuc);
			DrawUnicodeText(win, char_font, 100, u16.data(), { after.r, after.g, after.b, after.a }, 1, WINDOW_H / 2 - 100);

			SDL_RenderPresent(win);

			bool OK = true;
			while (OK) {
				SDL_Event event;
				while (SDL_PollEvent(&event)) {
					if (event.type == SDL_KEYDOWN) {
						if (event.key.keysym.sym >= SDLK_0 && event.key.keysym.sym < +SDLK_9) {
							char sym = event.key.keysym.sym;
							topuc = topuc + sym;
							daBeta = daBeta * 10 + ForInt(sym);
							std::cout << topuc << endl;
							SDL_RenderClear(win);
							u16 = StringToUint16(topuc);
							DrawUnicodeText(win, char_font, 100, u16.data(), { after.r, after.g, after.b, after.a }, 1, WINDOW_H / 2 - 100);

							Uint16 text10[100] = { 0x5206,0x6570,0xFF1A ,0 };
							DrawUnicodeText(win, char_font, 48, text10, { after.r, after.g, after.b, after.a }, 1, 1);
							text_ = to_string(score);
							u16 = StringToUint16(text_);
							DrawUnicodeText(win, char_font, 48, u16.data(), { after.r, after.g, after.b, after.a }, 48 * 3, 1);
							SDL_RenderPresent(win);
						}

						if (event.key.keysym.sym == SDLK_SPACE) {
							bool isTrue = false;
							if (daBeta == da) {
								score = score + 5;
								std::cout << "Ture!!!" << endl;
								isTrue = true;
							}
							else {
								std::cout << "False!!!" << endl;
								isTrue = false;
								score = score - 8;
							}
							SDL_Rect rect = { 5, 5, WINDOW_W - 10, WINDOW_H - 10 };
							if (isTrue == true) {
								SDL_SetRenderDrawColor(win, after.r, after.g, after.b, after.a);
								SDL_RenderDrawRect(win, &rect);
								True++;
							}
							if (isTrue == false) {
								SDL_SetRenderDrawColor(win, after.r, after.g, after.b, after.a);
								SDL_RenderDrawRect(win, &rect);
								False++;
							}
							SDL_RenderPresent(win);
							SDL_Delay(50);
							SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
							SDL_RenderClear(win);
							SDL_RenderPresent(win);
							OK = false;
							break;
						}
					}
				}
			}
			SDL_RenderPresent(win);
			//SDL_Delay(5000);
		}

		SYSTEMTIME time2;
		GetLocalTime(&time2);
		int min = 0;
		min = time2.wMinute - time1.wMinute;

		SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
		SDL_RenderClear(win);
		Uint16 text10[100] = { 0x6D4B,0x8BD5,0x7ED3,0x679C,0 };
		DrawUnicodeText(win, char_font, 50, text10, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48 * 2, WINDOW_H / 2 - 200);

		Uint16 text11[100] = { 0x6B63,0x786E,0xFF1A,0 };//正确：
		DrawUnicodeText(win, char_font, 48, text11, { after.r, after.g, after.b, after.a }, 0, WINDOW_H / 2 - 100);
		u16 = StringToUint16(to_string(True));
		DrawUnicodeText(win, char_font, 48, u16.data(), { after.r, after.g, after.b, after.a }, 48 * 3, WINDOW_H / 2 - 100);

		Uint16 text12[100] = { 0x9519,0x8BEF,0xFF1A,0 };//错误：
		DrawUnicodeText(win, char_font, 48, text12, { after.r, after.g, after.b, after.a }, 0, WINDOW_H / 2 - 50);
		u16 = StringToUint16(to_string(False));
		DrawUnicodeText(win, char_font, 48, u16.data(), { after.r, after.g, after.b, after.a }, 48 * 3, WINDOW_H / 2 - 50);

		Uint16 text13[100] = { 0x7528,0x65F6,0xFF1A,0 };//用时：
		DrawUnicodeText(win, char_font, 48, text13, { after.r, after.g, after.b, after.a }, 0, WINDOW_H / 2);
		text_ = to_string(min) + " minutes";
		u16 = StringToUint16(text_);
		DrawUnicodeText(win, char_font, 48, u16.data(), { after.r, after.g, after.b, after.a }, 48 * 3, WINDOW_H / 2);

		SDL_RenderPresent(win);
		bool OK = true;
		while (OK) {
			SDL_Event event;
			while (SDL_PollEvent(&event)) {
				if (event.type == SDL_KEYDOWN) {
					goto start;
				}
			}
		}
		SDL_RenderClear(win);
		goto start;
	}

	if (What == "智能") {
		TTF_Font* font = TTF_OpenFont(char_font, 24); // 打开字体文件
		while (true) {
			string s = SDL_InputBox(win, font, WINDOW_W / 2 - 400, WINDOW_H / 2 + 100, 800, 50, after, before);

			std::cout << s << endl;

			if ((s.find("+") != -1 || s.find("-") != -1 || s.find("*") != -1 || s.find("/") != -1) || (s.find("+") <= 10000 || s.find("-") <= 10000 || s.find("*") <= 10000 || s.find("/") <= 10000)) {
				std::cout << s.find("+") << ' ' << s.find("-") << ' ' << s.find("*") << ' ' << s.find("/") << endl;
				//计算
				int loc = 0;
				int da = 0;

				if (s.find("+") != -1) {
					loc = s.find("+");
				}
				if (s.find("-") != -1) {
					loc = s.find("-");
				}
				if (s.find("*") != -1) {
					loc = s.find("*");
				}
				if (s.find("/") != -1) {
					loc = s.find("/");
				}

				int one = 0;
				for (int i = loc - 1; i >= 0; i--) {
					if ((s[i] >= '0' && s[i] <= '9') == false) {
						one = i + 1;
						break;
					}
				}

				int two = 0;
				for (int i = loc + 1; i <= s.size(); i++) {
					if ((s[i] >= '0' && s[i] <= '9') == false) {
						two = i - 1;
						break;
					}
				}

				int one_ = 0;
				for (int i = one; i <= loc - 1; i++) {
					one_ = one_ * 10 + ForInt(s[i]);
				}

				int two_ = 0;
				for (int i = loc + 1; i <= two; i++) {
					two_ = two_ * 10 + ForInt(s[i]);
				}
				std::cout << loc << endl;
				std::cout << one_ << ' ' << two_ << endl;

				if (s.find("+") != -1) {
					da = one_ + two_;
				}
				if (s.find("-") != -1) {
					da = one_ - two_;
				}
				if (s.find("*") != -1) {
					da = one_ * two_;
				}
				if (s.find("/") != -1) {
					if (two_ == 0) {
						std::cout << "除数不能为0！" << endl;
						continue;
					}
					da = one_ / two_;
				}

				std::cout << "计算结果：" << da << endl;
				int tni = 0;
				if (da < 10) {
					tni = 1;
				}
				else
					if (da < 100) {
						tni = 2;
					}
					else
						if (da < 1000) {
							tni = 3;
						}
						else
							if (da < 10000) {
								tni = 4;
							}
				Uint16 Talk[1000] = { 0x8BA1,0x7B97,0x7ED3,0x679C,0xFF1A,0 };
				vector<Uint16> daText = StringToUint16(to_string(da));
				int size = 5 + tni;
				DrawUnicodeText(win, char_font, 48, Talk, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - (size * 48), 160);
				DrawUnicodeText(win, char_font, 48, daText.data(), { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - (size * 48) + 48 * 5, 160);
				SDL_RenderPresent(win);
				SDL_Delay(3000);
			}

			else {
				std::cout << s << endl;
				if (s.find("鍚嶅瓧") != -1) {
					//别笑了，这是名字！输进去编码乱了，不知道怎么办，干脆跟它一起乱！！！
					Uint16 Talk[100] = { 0x5C0F,0x6167,0 };
					DrawUnicodeText(win, char_font, 48, Talk, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48, 160);
					SDL_RenderPresent(win);
					SDL_Delay(3000);
				}
				else {
					if (s.find("Francis") != -1 || s.find("閽熼渿瀹?") != -1) {
						Uint16 Talk[100] = { 0x8FD9,0x662F,0x6211,0x725B,0x903C,0x7684,0x4F5C,0x8005,0 };
						DrawUnicodeText(win, char_font, 48, Talk, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48 * 4, 160);
						SDL_RenderPresent(win);
						OpenWithShell("https://francis442024.github.io/Francis_442024.github.io/");
						SDL_Delay(3000);
					}
					else {
						if (s.find("甯?") != -1) {
							Uint16 Talk[100] = { 0x949F,0x9707,0x5B87,0x6700,0x5E05,0 };
							DrawUnicodeText(win, char_font, 48, Talk, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48 * 2 + 24, 160);
							SDL_RenderPresent(win);
							SDL_Delay(3000);
						}
						else {
							if (s.find("LHQ") != -1) {
								Uint16 Talk[100] = { 0x0049,0x005F,0x0073,0x0065,0x0065,0x005F,0x0059,0x006F,0x0075,0 };
								DrawUnicodeText(win, char_font, 48, Talk, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48 * 2 + 24, 160);
								SDL_RenderPresent(win);
								SDL_Delay(3000);
							}
							else {
								if (s.find("Esc") != -1) {
									goto start;
								}
							}
						}
					}
				}
			}
		}
	}

	if (What == "游戏") {
		SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
		square = { WINDOW_W / 6 * 3 - 80, 350, 200, 200 };
		SDL_RenderFillRect(win, &square);//四号
		SDL_RenderPresent(win);
		SDL_Delay(1000);
		What = "设置";
	}

	if (What == "设置") {
		SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
		SDL_RenderClear(win);

		//SDL_SetRenderDrawColor(win, 255, 255, 255, 255);
        SDL_SetRenderDrawColor(win, after.r, after.g, after.b, after.a);
        std::cout << after.r << ' ' << after.g << ' ' << after.b << ' ' << after.a << endl;
        Uint16 text9[100] = { 0x8BBE,0x7F6E,0 };//设置
        
        DrawUnicodeText(win, char_font, 48, text9, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48, 10);

		square = { 50, 80, WINDOW_W - 100, 70 };
		SDL_RenderFillRect(win, &square);//一号
		square = { 50, 170, WINDOW_W - 100, 70 };
		SDL_RenderFillRect(win, &square);//二号
		square = { 50, 260, WINDOW_W - 100, 70 };
		SDL_RenderFillRect(win, &square);//三号
		square = { 50, 350, WINDOW_W - 100, 70 };
		SDL_RenderFillRect(win, &square);//四号
		square = { 50, 440, WINDOW_W - 100, 70 };
		SDL_RenderFillRect(win, &square);//五号

		Uint16 text10[100] = { 0x5173,0x4E8E,0 };//关于
		DrawUnicodeText(win, char_font, 35, text10, { before.r, before.g, before.b, before.a }, WINDOW_W / 2 - 35, 80);
		Uint16 text11[100] = { 0x4E2A,0x6027,0x5316,0 };//个性化
		DrawUnicodeText(win, char_font, 35, text11, { before.r, before.g, before.b, before.a }, WINDOW_W / 2 - 35 - 17, 170);
		Uint16 text12[100] = { 0x66F4,0x65B0,0 };//更新
		DrawUnicodeText(win, char_font, 35, text12, { before.r, before.g, before.b, before.a }, WINDOW_W / 2 - 35, 260);
		Uint16 text13[100] = { 0x5E2E,0x52A9,0 };//帮助
		DrawUnicodeText(win, char_font, 35, text13, { before.r, before.g, before.b, before.a }, WINDOW_W / 2 - 35, 350);
		Uint16 text14[100] = { 0x9E23,0x8C22,0 };//鸣谢	
		DrawUnicodeText(win, char_font, 35, text14, { before.r, before.g, before.b, before.a }, WINDOW_W / 2 - 35, 440);

		SDL_RenderPresent(win);

        What = " ";
        running = true;
        // 设置页面：每帧渲染，支持悬停高亮和边框
        SDL_Rect opts[5] = { {50,80, WINDOW_W - 100,70}, {50,170, WINDOW_W - 100,70}, {50,260, WINDOW_W - 100,70}, {50,350, WINDOW_W - 100,70}, {50,440, WINDOW_W - 100,70} };
        while (running) {
            // 事件处理（只处理退出、按键和点击选择）
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_KEYDOWN) {
                    if (event.key.keysym.sym == SDLK_ESCAPE) {
                        goto start;
                    }
                }
                if (event.type == SDL_MOUSEBUTTONDOWN) {
                    int mx, my;
                    SDL_GetMouseState(&mx, &my);
                    for (int i = 0; i < 5; ++i) {
                        if ((mx >= opts[i].x && mx <= opts[i].x + opts[i].w) && (my >= opts[i].y && my <= opts[i].y + opts[i].h)) {
                            switch (i) {
                            case 0: What = "关于"; break;
                            case 1: What = "个性化"; break;
                            case 2: What = "更新"; break;
                            case 3: What = "帮助"; break;
                            case 4: What = "鸣谢"; break;
                            }
                            running = false;
                        }
                    }
                }
            }

            // 悬停检测
            int mx, my;
            SDL_GetMouseState(&mx, &my);
            int hovered = -1;
            for (int i = 0; i < 5; ++i) {
                if ((mx >= opts[i].x && mx <= opts[i].x + opts[i].w) && (my >= opts[i].y && my <= opts[i].y + opts[i].h)) {
                    hovered = i; break;
                }
            }

            // 重绘界面
            SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
            SDL_RenderClear(win);
            // 重新绘制设置页标题（每帧），避免被清屏覆盖
            DrawUnicodeText(win, char_font, 48, text9, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48, 10);
            SDL_SetRenderDrawColor(win, after.r, after.g, after.b, after.a);
            for (int i = 0; i < 5; ++i) {
                SDL_RenderFillRect(win, &opts[i]);
            }

            // 文字和悬停高亮
            Uint16 text10[100] = { 0x5173,0x4E8E,0 };//关于
            Uint16 text11[100] = { 0x4E2A,0x6027,0x5316,0 };//个性化
            Uint16 text12[100] = { 0x66F4,0x65B0,0 };//更新
            Uint16 text13[100] = { 0x5E2E,0x52A9,0 };//帮助
            Uint16 text14[100] = { 0x9E23,0x8C22,0 };//鸣谢
            SDL_Color labelColors[5];
            for (int i = 0; i < 5; ++i) labelColors[i] = before;
            if (hovered != -1) labelColors[hovered] = middle;

            DrawUnicodeText(win, char_font, 35, text10, { labelColors[0].r, labelColors[0].g, labelColors[0].b, labelColors[0].a }, WINDOW_W / 2 - 35, 80);
            DrawUnicodeText(win, char_font, 35, text11, { labelColors[1].r, labelColors[1].g, labelColors[1].b, labelColors[1].a }, WINDOW_W / 2 - 35 - 17, 170);
            DrawUnicodeText(win, char_font, 35, text12, { labelColors[2].r, labelColors[2].g, labelColors[2].b, labelColors[2].a }, WINDOW_W / 2 - 35, 260);
            DrawUnicodeText(win, char_font, 35, text13, { labelColors[3].r, labelColors[3].g, labelColors[3].b, labelColors[3].a }, WINDOW_W / 2 - 35, 350);
            DrawUnicodeText(win, char_font, 35, text14, { labelColors[4].r, labelColors[4].g, labelColors[4].b, labelColors[4].a }, WINDOW_W / 2 - 35, 440);

            // 边框：悬停使用 middle，选中使用 after（使用 rim 粗细）
            if (hovered != -1) {
                SDL_SetRenderDrawColor(win, middle.r, middle.g, middle.b, middle.a);
                drawThickRect(win, opts[hovered], rim);
            }

            SDL_RenderPresent(win);
        }

		SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
		SDL_RenderClear(win);

		NextPart(win, before, after);

		if (What == "关于") {
			DrawImage(win, "Version Page.png", 0, 0, WINDOW_W, WINDOW_H);
			SDL_RenderPresent(win);
			bool OK = true;
			while (OK) {
				SDL_Event event;
				while (SDL_PollEvent(&event)) {
					if (event.type == SDL_KEYDOWN) {
						goto start;
					}
				}
			}
		}

        if (What == "个性化") {
            // 更优雅的个性化：缩略图更紧凑，滑块细化为窄轨道，显示百分比（以默认值为100%）
            const int pad = 60; // 窗口左右内边距
            const int gap = 24; // 缩略图间距
            const int cols = 2;
            const int thumbW = (WINDOW_W - 2 * pad - gap) / cols;
            const int thumbH = 120;
            const int startX = pad;
            const int startY = 90;
            SDL_Rect thumbs[4] = {
                { startX, startY, thumbW, thumbH },
                { startX + thumbW + gap, startY, thumbW, thumbH },
                { startX, startY + thumbH + 20, thumbW, thumbH },
                { startX + thumbW + gap, startY + thumbH + 20, thumbW, thumbH }
            };

            // slider 布局：接近窗口宽度，两侧留白 pad
            SDL_Rect trackSize = { pad, startY + thumbH * 2 + 60, WINDOW_W - 2 * pad, 6 };
            SDL_Rect trackSpeed = { pad, trackSize.y + 60, WINDOW_W - 2 * pad, 6 };

            // 基准（默认）值：把初始值视为 100%
            const int baseButtonSize = 220; // 与程序初始相同
            const int baseAnim = 3;
            const int minPct = 50, maxPct = 200; // 50% .. 200%

            // 当前百分比值（以 100 为默认）
            int sizePct = int(round(100.0 * ButtonSize / double(baseButtonSize)));
            if (sizePct < minPct) sizePct = minPct; if (sizePct > maxPct) sizePct = maxPct;
            int speedPct = int(round(100.0 * animationSpeed / double(baseAnim)));
            if (speedPct < minPct) speedPct = minPct; if (speedPct > maxPct) speedPct = maxPct;

            auto pctToX = [&](const SDL_Rect &track, int pct) {
                float t = float(pct - minPct) / float(maxPct - minPct);
                return track.x + int(t * track.w);
            };

            auto xToPct = [&](const SDL_Rect &track, int x) {
                int rel = x - track.x;
                if (rel < 0) rel = 0; if (rel > track.w) rel = track.w;
                float t = float(rel) / float(track.w);
                return int(minPct + t * (maxPct - minPct));
            };

            bool draggingSize = false, draggingSpeed = false;
            bool quitPersonal = false;
            while (!quitPersonal) {
                int mx = 0, my = 0;
                while (SDL_PollEvent(&event)) {
                    if (event.type == SDL_KEYDOWN) {
                        if (event.key.keysym.sym == SDLK_ESCAPE) { quitPersonal = true; break; }
                    }
                    if (event.type == SDL_MOUSEBUTTONDOWN) {
                        SDL_GetMouseState(&mx, &my);
                        // 点击缩略图选择主题
                        if ((mx >= thumbs[0].x && mx <= thumbs[0].x + thumbs[0].w) && (my >= thumbs[0].y && my <= thumbs[0].y + thumbs[0].h)) { theme = "Dark"; }
                        else if ((mx >= thumbs[1].x && mx <= thumbs[1].x + thumbs[1].w) && (my >= thumbs[1].y && my <= thumbs[1].y + thumbs[1].h)) { theme = "Light"; }
                        else if ((mx >= thumbs[2].x && mx <= thumbs[2].x + thumbs[2].w) && (my >= thumbs[2].y && my <= thumbs[2].y + thumbs[2].h)) { theme = "DarkGreen"; }
                        else if ((mx >= thumbs[3].x && mx <= thumbs[3].x + thumbs[3].w) && (my >= thumbs[3].y && my <= thumbs[3].y + thumbs[3].h)) { theme = "LightBlue"; }

                        // knob positions
                        int kxSize = pctToX(trackSize, sizePct);
                        SDL_Rect knobSize = { kxSize - 8, trackSize.y - 8, 16, trackSize.h + 16 };
                        int kxSpeed = pctToX(trackSpeed, speedPct);
                        SDL_Rect knobSpeed = { kxSpeed - 8, trackSpeed.y - 8, 16, trackSpeed.h + 16 };

                        if ((mx >= knobSize.x && mx <= knobSize.x + knobSize.w) && (my >= knobSize.y && my <= knobSize.y + knobSize.h)) draggingSize = true;
                        else if ((mx >= knobSpeed.x && mx <= knobSpeed.x + knobSpeed.w) && (my >= knobSpeed.y && my <= knobSpeed.y + knobSpeed.h)) draggingSpeed = true;
                        else {
                            // 点击轨道两侧微调（一步为 2% 或 1%）
                            if ((mx >= trackSize.x && mx <= trackSize.x + trackSize.w) && (my >= trackSize.y - 8 && my <= trackSize.y + trackSize.h + 8)) {
                                if (mx < kxSize) {
                                    int cand = sizePct - 2;
                                    if (cand < minPct) sizePct = minPct; else sizePct = cand;
                                } else {
                                    int cand = sizePct + 2;
                                    if (cand > maxPct) sizePct = maxPct; else sizePct = cand;
                                }
                            }
                            if ((mx >= trackSpeed.x && mx <= trackSpeed.x + trackSpeed.w) && (my >= trackSpeed.y - 8 && my <= trackSpeed.y + trackSpeed.h + 8)) {
                                if (mx < kxSpeed) {
                                    int cand = speedPct - 2;
                                    if (cand < minPct) speedPct = minPct; else speedPct = cand;
                                } else {
                                    int cand = speedPct + 2;
                                    if (cand > maxPct) speedPct = maxPct; else speedPct = cand;
                                }
                            }
                        }
                    }
                    if (event.type == SDL_MOUSEBUTTONUP) { draggingSize = draggingSpeed = false; }
                    if (event.type == SDL_MOUSEMOTION) {
                        SDL_GetMouseState(&mx, &my);
                        if (draggingSize) sizePct = xToPct(trackSize, mx);
                        if (draggingSpeed) speedPct = xToPct(trackSpeed, mx);
                    }
                }

                // 应用主题颜色
                if (theme == "Dark") { after = {255,255,255,255}; before = {0,0,0,255}; }
                else if (theme == "Light") { after = {0,0,0,255}; before = {255,255,255,255}; }
                else if (theme == "DarkGreen") { after = {0,255,0,255}; before = {0,0,0,255}; }
                else if (theme == "LightBlue") { after = {173,216,230,255}; before = {255,255,255,255}; }

                // 把百分比写回实际参数
                int realButtonSize = int(baseButtonSize * sizePct / 100.0f);
                int candAnim = int(round(baseAnim * speedPct / 100.0f));
                int realAnim = candAnim < 1 ? 1 : candAnim;
                ButtonSize = realButtonSize;
                animationSpeed = realAnim;

                // 渲染布局
                SDL_SetRenderDrawColor(win, before.r, before.g, before.b, before.a);
                SDL_RenderClear(win);
                DrawUnicodeText(win, char_font, 48, text9, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 48, 10);

                // 缩略图
                DrawImage(win, "Dark.png", thumbs[0].x, thumbs[0].y, thumbs[0].w, thumbs[0].h);
                DrawImage(win, "Light.png", thumbs[1].x, thumbs[1].y, thumbs[1].w, thumbs[1].h);
                DrawImage(win, "DarkGreen.png", thumbs[2].x, thumbs[2].y, thumbs[2].w, thumbs[2].h);
                DrawImage(win, "LightBlue.png", thumbs[3].x, thumbs[3].y, thumbs[3].w, thumbs[3].h);

                // 选中框
                SDL_SetRenderDrawColor(win, after.r, after.g, after.b, after.a);
                SDL_Rect selRect = {0,0,0,0};
                if (theme == "Dark") selRect = { thumbs[0].x - 6, thumbs[0].y - 6, thumbs[0].w + 12, thumbs[0].h + 12 };
                if (theme == "Light") selRect = { thumbs[1].x - 6, thumbs[1].y - 6, thumbs[1].w + 12, thumbs[1].h + 12 };
                if (theme == "DarkGreen") selRect = { thumbs[2].x - 6, thumbs[2].y - 6, thumbs[2].w + 12, thumbs[2].h + 12 };
                if (theme == "LightBlue") selRect = { thumbs[3].x - 6, thumbs[3].y - 6, thumbs[3].w + 12, thumbs[3].h + 12 };
                if (selRect.w > 0) SDL_RenderDrawRect(win, &selRect);

                // 轨道（细）
                SDL_SetRenderDrawColor(win, after.r/3, after.g/3, after.b/3, after.a);
                SDL_RenderFillRect(win, &trackSize);
                SDL_RenderFillRect(win, &trackSpeed);

                // knob（细，鼠标靠近放大）
                SDL_GetMouseState(&mx, &my);
                int kx = pctToX(trackSize, sizePct);
                SDL_Rect knob = { kx - 8, trackSize.y - 6, 16, trackSize.h + 12 };
                bool hoverKnob = (mx >= knob.x && mx <= knob.x + knob.w && my >= knob.y && my <= knob.y + knob.h);
                if (hoverKnob) { knob.h += 6; knob.y -= 3; knob.w += 6; knob.x -= 3; }
                SDL_SetRenderDrawColor(win, after.r, after.g, after.b, after.a);
                SDL_RenderFillRect(win, &knob);

                int kxs = pctToX(trackSpeed, speedPct);
                SDL_Rect knobS = { kxs - 8, trackSpeed.y - 6, 16, trackSpeed.h + 12 };
                bool hoverKnobS = (mx >= knobS.x && mx <= knobS.x + knobS.w && my >= knobS.y && my <= knobS.y + knobS.h);
                if (hoverKnobS) { knobS.h += 6; knobS.y -= 3; knobS.w += 6; knobS.x -= 3; }
                SDL_RenderFillRect(win, &knobS);

                // 显示中文数值（百分比）
				
				vector<Uint16> valTxt = StringToUint16(string("按钮大小: ") + to_string(sizePct) + "%");
                DrawUnicodeText(win, char_font, 24, valTxt.data(), { after.r, after.g, after.b, after.a }, trackSize.x, trackSize.y - 36);
                vector<Uint16> valTxt2 = StringToUint16(string("动画速度: ") + to_string(speedPct) + "%");
                DrawUnicodeText(win, char_font, 24, valTxt2.data(), { after.r, after.g, after.b, after.a }, trackSpeed.x, trackSpeed.y - 36);

                SDL_RenderPresent(win);
                SDL_Delay(10);
            }

            // 返回设置页
            goto start;
        }

		if (What == "更新") {
			Uint16 text15[100] = { 0x8BF7,0x524D,0x5F80,0x5B98,0x7F51,0 };
			DrawUnicodeText(win, char_font, 35, text15, { after.r, after.g, after.b, after.a }, WINDOW_W / 2 - 35 * 2, WINDOW_H / 2 - 60);
			SDL_RenderPresent(win);
			OpenWithShell("https://francis442024.github.io/Francis_442024.github.io/");
			SDL_Delay(3000);
			goto start;
		}

		if (What == "帮助") {
			OpenWithShell("Helps.docx");
			goto start;
		}

		if (What == "鸣谢") {
			OpenWithShell("Thanks.mp4");
			goto start;
		}
	}

	std::cout << endl << endl << "只要开始了就会有离别的时候，" << endl << "只要开始了就会有结束的时刻，" << endl << "只要开始了就会有新的开始。" << endl;
	SDL_DestroyRenderer(win);
	return 0;
}