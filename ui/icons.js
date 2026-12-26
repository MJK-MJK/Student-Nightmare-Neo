/* Student-Nightmare-Neo — icons.js（纯视觉层）
 * 只做两件事，不含任何业务逻辑：
 *   1. Electron 下的自绘标题栏：窗口控制按钮、最大化状态图标同步；
 *   2. 把 app.js 运行时写入的少量 emoji 字符替换为同一套线条图标，
 *      使界面风格统一（app.js 本身不改动）。
 */
(function () {
    'use strict';
    var SVG_NS = 'http://www.w3.org/2000/svg';

    function makeIcon(id, cls) {
        var svg = document.createElementNS(SVG_NS, 'svg');
        svg.setAttribute('class', 'ico ' + (cls || ''));
        svg.setAttribute('aria-hidden', 'true');
        var use = document.createElementNS(SVG_NS, 'use');
        use.setAttribute('href', '#' + id);
        svg.appendChild(use);
        return svg;
    }

    /* ---------- 1. 自绘标题栏（仅 Electron 外壳提供 window.snn.win） ---------- */
    var win = window.snn && window.snn.win;
    if (win) {
        var min = document.getElementById('win-min');
        var max = document.getElementById('win-max');
        var close = document.getElementById('win-close');
        if (min) min.addEventListener('click', function () { win.minimize(); });
        if (max) max.addEventListener('click', function () { win.toggleMaximize(); });
        if (close) close.addEventListener('click', function () { win.close(); });
        if (window.snn.onWindowState) {
            window.snn.onWindowState(function (state) {
                var ico = document.getElementById('win-max-ico');
                if (!ico) return;
                var use = ico.firstChild;
                if (use && use.setAttribute) {
                    use.setAttribute('href', state && state.maximized ? '#i-win-restore' : '#i-win-max');
                }
                if (max) max.title = state && state.maximized ? '还原' : '最大化';
            });
        }
    }

    /* ---------- 2. 运行时 emoji → 线条图标 ---------- */
    var MAP = {
        '\u{1F5D1}': 'i-trash',   // 🗑 删除
        '\u{1F642}': 'i-user',     // 🙂 用户头像
        '\u{1F916}': 'i-bot',      // 🤖 助手头像
        '\u{1F4AD}': 'i-think',    // 💭 思考过程
        '\u{1F5BC}': 'i-image',    // 🖼 图片附件
        '\u{1F3C1}': 'i-flag',     // 🏁 本局结束
        '\u{1FA99}': 'i-mouse',    // 🖱 积分不足 / 跟随蛇
        '\u{1F4A5}': 'i-alert'     // 💥 撞到自己
    };
    var ANY = /[\u{1F300}-\u{1FAFF}]/u;

    function replaceIn(root) {
        if (!root || root.nodeType !== 1) return;
        var walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT, null);
        var nodes = [], n;
        while ((n = walker.nextNode())) {
            var parent = n.parentNode;
            // 只处理文本节点；style/script 与已生成的图标不参与
            if (!parent) continue;
            var tag = parent.nodeName;
            if (tag === 'STYLE' || tag === 'SCRIPT' || tag === 'TEXTAREA' || tag === 'OPTION') continue;
            if (ANY.test(n.nodeValue)) nodes.push(n);
        }
        nodes.forEach(function (node) {
            var text = node.nodeValue, frag = document.createDocumentFragment(), last = 0;
            for (var i = 0; i < text.length; i++) {
                var start = i;
                var code = text.codePointAt(i);
                if (code > 0xFFFF) i++;
                var key = String.fromCodePoint(code);
                var id = MAP[key];
                if (!id) continue;
                // 前缀应截止到表情起始位置（start），而非低代理项位置（i），
                // 否则会残留孤立的高代理项，显示为菱形问号乱码。
                if (start > last) frag.appendChild(document.createTextNode(text.slice(last, start)));
                frag.appendChild(makeIcon(id));
                last = i + 1;
            }
            if (last) {
                if (last < text.length) frag.appendChild(document.createTextNode(text.slice(last)));
                node.parentNode.replaceChild(frag, node);
            }
        });
    }
    function handle(root) {
        if (!root) return;
        if (root.nodeType === 3) root = root.parentNode;
        replaceIn(root);
    }
    var observer = new MutationObserver(function (list) {
        for (var i = 0; i < list.length; i++) {
            var m = list[i];
            if (m.type === 'childList') {
                for (var j = 0; j < m.addedNodes.length; j++) handle(m.addedNodes[j]);
            } else if (m.type === 'characterData') {
                handle(m.target);
            }
        }
    });
    observer.observe(document.body, { childList: true, subtree: true, characterData: true });
    window.addEventListener('DOMContentLoaded', function () { replaceIn(document.body); });
})();
