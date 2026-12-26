// Student-Nightmare-Neo — Electron 预加载脚本
// 以隔离方式向界面层暴露最小通信桥，页面本身拿不到 Node / Electron 能力。
'use strict';

const { contextBridge, ipcRenderer } = require('electron');

// 页面的 window.__render 由 app.js 定义；渲染指令早于定义到达时先排队，定义后再回放。
let pending = [];
function deliver(obj) {
    if (typeof window.__render === 'function') {
        const queued = pending;
        pending = [];
        queued.forEach(window.__render);
        window.__render(obj);
        return;
    }
    pending.push(obj);
}

// 命令行参数读取：--key=value
function argValue(name) {
    const hit = (process.argv || []).find((a) => a.indexOf(name + '=') === 0);
    return hit ? hit.slice(name.length + 1) : '';
}
const RES_DIR = argValue('--snn-res');
// 窗口背景方案：Windows 11 为系统亚克力（页面不画背景，直接透出桌面）；
// 其余系统为主题纯色背景（同样不设外框）
const ACRYLIC = (process.argv || []).indexOf('--snn-acrylic') !== -1;
const SOLID = (process.argv || []).indexOf('--snn-solid') !== -1;

contextBridge.exposeInMainWorld('snn', {
    isElectron: true,
    acrylic: ACRYLIC,
    solid: SOLID,
    // 页面 → 引擎：msg 为 { type, name, ... }，与 WebView2 版 postMessage 的对象一致
    send: (msg) => ipcRenderer.send('snn:send', msg),
    // 引擎 → 页面：订阅渲染指令
    onRender: (callback) => {
        ipcRenderer.on('snn:render', (_event, obj) => callback(obj));
    },
    onWindowState: (callback) => {
        ipcRenderer.on('snn:win-state', (_event, state) => callback(state));
    },
    win: {
        minimize: () => ipcRenderer.send('snn:win', 'min'),
        toggleMaximize: () => ipcRenderer.send('snn:win', 'max'),
        close: () => ipcRenderer.send('snn:win', 'close'),
    },
});

// ---------- 仅视觉层：标记运行环境、修正本地资源路径 ----------
// WebView2 版由宿主把页面内联注入并通过虚拟 host http://snn.local/ 访问资源；
// Electron 下页面从 ui/index.html 加载，鸣谢视频改用 file:// 绝对路径播放。
// 运行环境标记由 index.html 头部内联脚本完成（preload 执行时 <html> 可能尚未创建）。
document.addEventListener('DOMContentLoaded', () => {
    const video = document.getElementById('thanks-video');
    if (video && RES_DIR) {
        video.src = 'file:///' + RES_DIR.replace(/\\/g, '/').replace(/^\//, '') + '/Thanks.mp4';
    }
    // 页面内的品牌图标（data-app-icon）统一指向 resources/app.ico
    const iconUrl = RES_DIR ? 'file:///' + RES_DIR.replace(/\\/g, '/').replace(/^\//, '') + '/app.ico' : '';
    document.querySelectorAll('img[data-app-icon]').forEach((img) => { if (iconUrl) img.src = iconUrl; });
});

// ---------- 界面主题 → 主进程 ----------
// data-theme 为 app.js 解析后的实际主题（dark / light / green / blue）；
// 主进程据此同步系统底色的明暗，使亚克力背景与界面主题一致。
function reportTheme() {
    const theme = document.documentElement.getAttribute('data-theme');
    if (theme) ipcRenderer.send('snn:theme', theme);
}
document.addEventListener('DOMContentLoaded', () => {
    reportTheme();
    new MutationObserver(reportTheme).observe(document.documentElement, {
        attributes: true, attributeFilter: ['data-theme'],
    });
});
