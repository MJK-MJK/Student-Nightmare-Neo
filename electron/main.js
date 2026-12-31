// Student-Nightmare-Neo — Electron 主进程
// Copyright(c) 2026 Francis442024. Licensed under GNU GPL v3.0
//
// 职责：创建应用窗口、加载 ui/ 界面层，并把它与 C++ 业务引擎连起来。
// 引擎即 src/webview_main.cpp 以 --engine 模式运行的同一份程序：出题、判分、
// 积分、存档、游戏定时器全部在引擎内执行，本文件只负责转发消息，不含任何业务规则。
//
// 消息链路（与 WebView2 版的 chrome.webview.postMessage / window.__render 等价）：
//   页面 window.snn.send(msg) → ipc → 引擎 stdin（每行一条 JSON）
//   引擎 stdout（每行一条 JSON）→ ipc → 页面 window.__render(obj)

'use strict';

const { app, BrowserWindow, ipcMain, shell, dialog, nativeTheme } = require('electron');
const path = require('path');
const fs = require('fs');
const { spawn } = require('child_process');

// ---------- 目录解析 ----------
// 三种形态共用本文件：
//   1. 开发模式（electron.exe electron/main.js）：界面/资源/数据在根目录；
//   2. 根目录直启形态（Student-Nightmare-Neo.exe + resources/app/main.js 转发）：
//      Electron 因存在 resources/app 而置 app.isPackaged=true，但界面与资源仍在根目录，
//      数据也沿用根目录 data.dat，与 WebView2 版保持一致；
//   3. 完整打包形态：<安装目录>/resources/app/{ui,resources,engine}，数据放系统用户数据目录。
// 以 resources/app/ui/index.html 是否存在区分「完整打包」与「根目录直启/开发」。
const DEV_ROOT = path.resolve(__dirname, '..');
const PACKAGED_APP = path.join(process.resourcesPath || '', 'app');
const ROOT_LAYOUT = !fs.existsSync(path.join(PACKAGED_APP, 'ui', 'index.html'));
const APP_ROOT = ROOT_LAYOUT ? DEV_ROOT : PACKAGED_APP;
const UI_DIR = path.join(APP_ROOT, 'ui');
const RES_DIR = path.join(APP_ROOT, 'resources');
const ENGINE_EXE = path.join(__dirname, 'engine', 'snn-engine.exe');
const DATA_DIR = ROOT_LAYOUT ? APP_ROOT : app.getPath('userData');

// ---------- 桌面亚克力背景 ----------
// Windows 11（内部版本号 22000 及以上）可用系统级亚克力：由系统模糊窗口后方的真实桌面，
// 窗口不设外框，页面只在上面叠一层随主题色变化的淡着色。系统底色的明暗随界面主题同步。
// Windows 10 不支持亚克力：窗口背景与页面背景均使用当前主题的纯色底，同样不设外框。
// 命令行加 --snn-no-acrylic 可在 Windows 11 上强制走 Windows 10 的纯色方案，便于核对。
const IS_WIN11 = process.platform === 'win32' && /^10\.0\.2[2-9]\d{3}$/.test(process.getSystemVersion());
const ACRYLIC = IS_WIN11 && process.argv.indexOf('--snn-no-acrylic') === -1;
// 各主题的窗口背景色（与 ui/style.css 中 --bg-theme 一致）：浅色纯白、深色略带灰的深灰、绿色深绿、蓝色淡蓝
const THEME_BG = { dark: '#17181a', light: '#ffffff', green: '#0b2e20', blue: '#cfe6fb' };
function themeSourceOf(theme) {
    return (theme === 'dark' || theme === 'green') ? 'dark' : 'light';
}

let mainWindow = null;
let engine = null;
let engineStopped = false; // 是否由本进程主动结束引擎

// ---------- 旧版数据迁移 ----------
// WebView2 版把 data.dat 与 game_saves/ 放在安装目录；Electron 版改用用户数据目录，
// 首次启动时若新目录尚无存档而旧安装目录仍有，则原样迁移（不删除旧文件）。
function migrateLegacyData() {
    if (ROOT_LAYOUT) return;
    const target = path.join(DATA_DIR, 'data.dat');
    if (fs.existsSync(target)) return;
    const roots = [
        path.dirname(process.resourcesPath || ''),
        path.join(process.env.PROGRAMFILES || 'C:\\Program Files', 'Student-Nightmare-Neo'),
        path.join(process.env['PROGRAMFILES(X86)'] || 'C:\\Program Files (x86)', 'Student-Nightmare-Neo'),
        path.join(process.env.LOCALAPPDATA || '', 'Programs', 'Student-Nightmare-Neo'),
    ];
    const src = roots.find((r) => r && fs.existsSync(path.join(r, 'data.dat')));
    if (!src) return;
    try {
        fs.mkdirSync(DATA_DIR, { recursive: true });
        fs.copyFileSync(path.join(src, 'data.dat'), target);
        const saves = path.join(src, 'game_saves');
        if (fs.existsSync(saves)) fs.cpSync(saves, path.join(DATA_DIR, 'game_saves'), { recursive: true });
    } catch (err) {
        dialog.showMessageBoxSync({
            type: 'warning',
            title: 'Student-Nightmare-Neo',
            message: '迁移旧版存档失败',
            detail: String(err && err.message ? err.message : err),
        });
    }
}

// ---------- 引擎 ----------
// 向引擎发送一条消息。引擎已退出或管道已断开时直接放弃（引擎意外退出的提示由 exit 事件负责），
// 否则写入会抛出 EPIPE 并让主进程崩溃。
function sendToEngine(obj) {
    if (!engine || !engine.stdin || engine.stdin.destroyed || !engine.stdin.writable) return false;
    try {
        engine.stdin.write(JSON.stringify(obj) + '\n');
        return true;
    } catch (_) {
        return false;
    }
}
function startEngine() {
    engineStopped = false;
    // --res-dir 传根目录：引擎内部据此拼出 resources/（Help.md、作业）与 ui/
    engine = spawn(ENGINE_EXE,
        ['--engine', '--data-dir=' + DATA_DIR, '--res-dir=' + APP_ROOT],
        { stdio: ['pipe', 'pipe', 'pipe'], windowsHide: true });
    engine.stdout.setEncoding('utf8');
    let pending = '';
    engine.stdout.on('data', (chunk) => {
        pending += chunk;
        let idx;
        while ((idx = pending.indexOf('\n')) !== -1) {
            const line = pending.slice(0, idx);
            pending = pending.slice(idx + 1);
            if (!line.trim()) continue;
            let obj;
            try { obj = JSON.parse(line); } catch (_) { continue; }
            if (mainWindow && !mainWindow.isDestroyed()) {
                mainWindow.webContents.send('snn:render', obj);
            }
        }
    });
    // 引擎先于主进程退出时，对 stdin 的写入会在流上触发 error 事件；不监听会成为未捕获异常
    engine.stdin.on('error', () => { /* 管道已断开，交给引擎的 exit 事件处理 */ });
    engine.stderr.setEncoding('utf8');
    engine.stderr.on('data', () => { /* 引擎不向 stderr 输出，保持静默 */ });
    engine.on('error', (err) => {
        dialog.showMessageBoxSync({
            type: 'error',
            title: 'Student-Nightmare-Neo',
            message: '业务引擎启动失败',
            detail: String(err && err.message ? err.message : err) + '\n请确认 engine/snn-engine.exe 与主程序在一起。',
        });
        app.quit();
    });
    engine.on('exit', (code) => {
        engine = null;
        // 非主动结束（崩溃）时提示并退出；正常关闭由 stopEngine() 触发
        if (!engineStopped && code !== 0 && !app.isQuiting) {
            dialog.showMessageBoxSync({
                type: 'error',
                title: 'Student-Nightmare-Neo',
                message: '业务引擎意外退出（代码 ' + code + '）',
                detail: '未结束的游戏残局可能未保存，请重新打开程序。',
            });
            app.quit();
        }
    });
}
function stopEngine() {
    engineStopped = true;
    if (engine && engine.stdin && !engine.stdin.destroyed) {
        try { engine.stdin.end(); } catch (_) { /* ignore */ }
    }
}

// ---------- GPU 沙箱兼容回退 ----------
// 个别 Windows 环境下 Chromium 的 GPU 进程在沙箱内无法启动（反复异常退出，随后主进程以
// "GPU process isn't usable" 整体退出）。处理方式：默认保持沙箱开启；一旦检测到 GPU 进程
// 异常退出，就带上 --no-sandbox 自动重启，并在用户数据目录写入标记，下次启动直接使用该模式。
// 设置环境变量 SNN_FORCE_SANDBOX=1 可忽略标记、强制恢复沙箱；删除标记文件亦可。
const GPU_FALLBACK_FLAG = 'gpu-nosandbox.flag';
let gpuFallbackHandled = false;

// 命令行参数读取：--key=value
function argValue(name) {
    const hit = process.argv.find((a) => a.indexOf(name + '=') === 0);
    return hit ? hit.slice(name.length + 1) : '';
}
function hasArg(name) {
    return process.argv.some((a) => a === name || a.indexOf(name + '=') === 0);
}

function gpuFallbackPath() {
    return path.join(app.getPath('userData'), GPU_FALLBACK_FLAG);
}
function usingSandbox() {
    if (process.argv.indexOf('--no-sandbox') !== -1) return false;
    if (process.env.SNN_FORCE_SANDBOX === '1') return true;
    try { return !fs.existsSync(gpuFallbackPath()); } catch (_) { return true; }
}
function applyGpuFallback() {
    if (usingSandbox()) return;
    app.commandLine.appendSwitch('no-sandbox');
}
function noteGpuFallbackNotice() {
    // 仅在“刚刚自动回退”的那次启动提示一次，避免每次启动都弹窗
    if (process.argv.indexOf('--snn-gpu-fallback') === -1) return;
    if (hasArg('--snn-shot')) return;
    setTimeout(() => {
        dialog.showMessageBox({
            type: 'info',
            title: 'Student-Nightmare-Neo',
            message: '已切换到兼容模式运行',
            detail: '本机上 Chromium 的图形进程在沙箱内无法启动，程序已自动关闭沙箱并重新启动。\n\n' +
                '本程序只加载本地界面文件，不打开外部网页，因此影响有限。\n' +
                '如需恢复沙箱，请设置环境变量 SNN_FORCE_SANDBOX=1 后再启动。',
        });
    }, 1500);
}

app.on('child-process-gone', (_e, details) => {
    if (gpuFallbackHandled) return;
    if (!details || details.type !== 'GPU') return;
    if (details.reason === 'clean-exit' || details.exitCode === 0) return;
    if (!usingSandbox()) return;
    gpuFallbackHandled = true;
    try {
        fs.mkdirSync(path.dirname(gpuFallbackPath()), { recursive: true });
        fs.writeFileSync(gpuFallbackPath(), new Date().toISOString() + '\n');
    } catch (_) { /* ignore */ }
    stopEngine();
    app.relaunch({
        args: process.argv.slice(1).concat(['--no-sandbox', '--snn-gpu-fallback']),
    });
    app.exit(0);
});

// ---------- 窗口 ----------
function createWindow() {
    // 仅截图（--snn-shot）且不截屏幕时，窗口保持隐藏且改用离屏渲染：不弹窗打扰桌面操作，
    // 页面在隐藏状态下也持续重绘，截图才能反映截图前的页面变化
    const silentShot = hasArg('--snn-shot') && !hasArg('--snn-screen');
    mainWindow = new BrowserWindow({
        width: 1180,
        height: 780,
        minWidth: 760,
        minHeight: 540,
        frame: false,
        show: false,
        ...(ACRYLIC && !silentShot
            ? { backgroundMaterial: 'acrylic', roundedCorners: true }
            : { backgroundColor: THEME_BG.dark, roundedCorners: true }),
        title: 'Student-Nightmare-Neo',
        icon: path.join(RES_DIR, 'app.ico'),
        webPreferences: {
            preload: path.join(__dirname, 'preload.js'),
            contextIsolation: true,
            nodeIntegration: false,
            sandbox: true,
            spellcheck: false,
            ...(silentShot ? { offscreen: true } : {}),
            // 供 preload 解析鸣谢视频等本地资源的路径，并告知是否启用了系统亚克力背景
            additionalArguments: ['--snn-res=' + RES_DIR, ACRYLIC ? '--snn-acrylic' : '--snn-solid'],
        },
    });
    // --snn-screen 需要窗口真正显示在屏幕上
    mainWindow.once('ready-to-show', () => { if (mainWindow && !silentShot) mainWindow.show(); });
    // 窗口图标（任务栏 / Alt+Tab）显式使用 resources/app.ico，不依赖主程序文件自带的图标资源
    const iconPath = path.join(RES_DIR, 'app.ico');
    if (fs.existsSync(iconPath)) mainWindow.setIcon(iconPath);
    mainWindow.loadFile(path.join(UI_DIR, 'index.html'));

    // 页面内的外部链接（帮助文档中的网址等）交给系统浏览器打开
    mainWindow.webContents.setWindowOpenHandler(({ url }) => {
        if (/^https?:\/\//i.test(url)) shell.openExternal(url);
        return { action: 'deny' };
    });

    mainWindow.on('maximize', pushWindowState);
    mainWindow.on('unmaximize', pushWindowState);
    mainWindow.on('closed', () => { mainWindow = null; });

    // 开发辅助：--snn-shot=<png 路径> [--snn-page=<页面>] [--snn-theme=<主题>]
    // 页面加载后经引擎切换到指定页面并整窗截图，随后退出；用于不打开窗口地核对各页面渲染。
    const shotPath = argValue('--snn-shot');
    if (shotPath) {
        // 兜底：无论页面是否加载成功，到时间必定退出，避免测试实例残留
        const bailout = setTimeout(() => { console.error('snn-shot: timed out'); app.quit(); }, 20000);
        mainWindow.webContents.once('did-fail-load', (_e, code, desc) => {
            console.error('snn-shot: page failed to load', code, desc);
        });
        mainWindow.webContents.once('did-finish-load', () => {
            setTimeout(async () => {
                try {
                    // 离屏截图时没有桌面可透出，铺一层模拟桌面作为背景
                    if (silentShot) {
                        await mainWindow.webContents.executeJavaScript(
                            "(function(){var s=document.createElement('style');s.textContent=" +
                            JSON.stringify('body{background:linear-gradient(135deg,#9fb3c8 0%,#c9c4dc 55%,#d8cfe6 100%) !important}') +
                            ";document.head.appendChild(s);return true})()");
                    }
                    const page = argValue('--snn-page');
                    const theme = argValue('--snn-theme');
                    await mainWindow.webContents.executeJavaScript(
                        (theme ? "document.documentElement.setAttribute('data-theme','" + theme + "');" : '') + 'true');
                    if (page) sendToEngine({ type: 'action', name: 'page', page });
                    await new Promise((r) => setTimeout(r, argValue('--snn-wait') ? Number(argValue('--snn-wait')) : 900));
                    const probe = argValue('--snn-eval');
                    if (probe) console.log('snn-eval:', JSON.stringify(await mainWindow.webContents.executeJavaScript(probe)));
                    console.log('snn-window-bg:', mainWindow.getBackgroundColor());
                    // 离屏渲染下留出重绘时间
                    if (!mainWindow.isVisible()) await new Promise((r) => setTimeout(r, 600));
                    const image = await mainWindow.webContents.capturePage();
                    fs.writeFileSync(shotPath, image.toPNG());
                    // --snn-screen=<png 路径>：截取屏幕上窗口所在的区域（含系统亚克力透出的桌面），仅截窗口范围
                    const screenPath = argValue('--snn-screen');
                    if (screenPath) {
                        const { desktopCapturer, screen } = require('electron');
                        const disp = screen.getPrimaryDisplay();
                        const sources = await desktopCapturer.getSources({
                            types: ['screen'], thumbnailSize: { width: disp.size.width, height: disp.size.height },
                        });
                        if (sources[0]) {
                            // 缩略图按逻辑尺寸生成，窗口区域需按同一比例从物理像素换算
                            const bounds = screen.dipToScreenRect(null, mainWindow.getBounds());
                            const k = sources[0].thumbnail.getSize().width / disp.size.width;
                            fs.writeFileSync(screenPath, sources[0].thumbnail.crop({
                                x: Math.round(bounds.x * k / disp.scaleFactor),
                                y: Math.round(bounds.y * k / disp.scaleFactor),
                                width: Math.round(bounds.width * k / disp.scaleFactor),
                                height: Math.round(bounds.height * k / disp.scaleFactor),
                            }).toPNG());
                        }
                    }
                } catch (err) {
                    console.error('snn-shot failed:', err);
                }
                clearTimeout(bailout);
                app.quit();
            }, 500);
        });
    }
}
function pushWindowState() {
    if (mainWindow && !mainWindow.isDestroyed()) {
        mainWindow.webContents.send('snn:win-state', { maximized: mainWindow.isMaximized() });
    }
}

// ---------- IPC ----------
ipcMain.on('snn:send', (_e, msg) => {
    sendToEngine(msg);
});
ipcMain.on('snn:win', (_e, cmd) => {
    if (!mainWindow || mainWindow.isDestroyed()) return;
    if (cmd === 'min') mainWindow.minimize();
    else if (cmd === 'max') mainWindow.isMaximized() ? mainWindow.unmaximize() : mainWindow.maximize();
    else if (cmd === 'close') mainWindow.close();
});
// 界面主题（data-theme：dark / light / green / blue）→ 系统底色明暗，使亚克力背景与主题一致
ipcMain.on('snn:theme', (_e, theme) => {
    const next = themeSourceOf(theme);
    if (nativeTheme.themeSource !== next) nativeTheme.themeSource = next;
    // 纯色方案（Windows 10）：窗口背景色随主题切换
    if (!ACRYLIC && mainWindow && !mainWindow.isDestroyed() && THEME_BG[theme]) mainWindow.setBackgroundColor(THEME_BG[theme]);
});

// ---------- 应用生命周期 ----------
// 沙箱开关必须在 app ready 之前设定
applyGpuFallback();

function acquireSingleInstanceLock() {
    // 自动回退重启时，上一个进程可能还没完全退出、仍占着单实例锁；此时短暂重试再放弃
    const retries = hasArg('--snn-gpu-fallback') ? 40 : 1;
    for (let i = 0; i < retries; i++) {
        if (app.requestSingleInstanceLock()) return true;
        const until = Date.now() + 50;
        while (Date.now() < until) { /* 等待 50ms */ }
    }
    return false;
}
const gotLock = acquireSingleInstanceLock();
if (!gotLock) {
    app.quit();
} else {
    app.on('second-instance', () => {
        if (mainWindow && !mainWindow.isDestroyed()) {
            if (mainWindow.isMinimized()) mainWindow.restore();
            mainWindow.focus();
        }
    });
    app.whenReady().then(() => {
        noteGpuFallbackNotice();
        migrateLegacyData();
        fs.mkdirSync(DATA_DIR, { recursive: true });
        startEngine();
        createWindow();
        // 把主窗口句柄登记给引擎：做作业的「另存为」对话框以本窗口为所有者，保证置顶显示
        const hwndBuffer = mainWindow.getNativeWindowHandle ? mainWindow.getNativeWindowHandle() : null;
        const hwnd = hwndBuffer && hwndBuffer.length >= 8
            ? hwndBuffer.readBigUInt64LE(0).toString()
            : '0';
        sendToEngine({ type: 'host', hwnd });
        app.on('activate', () => { if (BrowserWindow.getAllWindows().length === 0) createWindow(); });
    });
    app.on('window-all-closed', () => { app.quit(); });
    app.on('before-quit', () => {
        app.isQuiting = true;
        stopEngine();
    });
}
