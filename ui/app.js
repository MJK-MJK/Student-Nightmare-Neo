/* Student-Nightmare-Neo WebView Edition — 纯界面层
 * 约定：本文件不含任何业务逻辑（题目生成、判分、积分、等级、计算器、彩蛋
 * 全部由 C++ 宿主实现）。这里只做两件事：
 *   1) 把用户操作通过 WebMessage 发给 C++；
 *   2) 接收 C++ 的渲染指令 window.__render(json)，更新 DOM。
 */
(function () {
    'use strict';

    // ---------- 与宿主通信：JS → C++ ----------
    function send(type, extra) {
        if (!window.chrome || !window.chrome.webview) return;
        var msg = { type: type };
        if (extra) for (var k in extra) msg[k] = extra[k];
        try { window.chrome.webview.postMessage(msg); } catch (e) {}
    }
    function action(name, extra) {
        send('action', Object.assign({ name: name }, extra || {}));
    }

    // ---------- 工具 ----------
    function $(id) { return document.getElementById(id); }
    function showToast(text) {
        var t = $('toast');
        if (!t) return;
        t.textContent = text || '';
        t.classList.add('show');
        clearTimeout(showToast._t);
        showToast._t = setTimeout(function () { t.classList.remove('show'); }, 2200);
    }

    // ---------- 页面切换（界面行为，逻辑由 C++ 触发） ----------
    function stopThanks() {
        var v = $('thanks-video');
        if (v) { try { v.pause(); v.currentTime = 0; } catch (e) {} }
    }
    function go(page) {
        var prev = window.__currentPage;
        window.__currentPage = page;
        document.querySelectorAll('.page').forEach(function (p) { p.classList.remove('active'); });
        var el = $('page-' + page);
        if (el) el.classList.add('active');
        // 鸣谢页：进入则从头全窗口播放，离开则停止播放
        if (page === 'thanks') {
            var v = $('thanks-video');
            if (v) { try { v.currentTime = 0; var pr = v.play(); if (pr && pr.catch) pr.catch(function () {}); } catch (e) {} }
        } else if (prev === 'thanks') {
            stopThanks();
        }
    }

    // ---------- 轻量 Markdown 渲染（纯界面，无外部依赖） ----------
    // 把 C++ 下发的 Markdown 文本转成 HTML，支持标题/粗体/斜体/行内代码/
    // 链接/引用/列表/表格/水平线/段落。先做 HTML 转义避免注入。
    function mdToHtml(md) {
        function esc(s) {
            return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;')
                .replace(/>/g, '&gt;').replace(/"/g, '&quot;');
        }
        function inline(s) {
            s = esc(s);
            // 自动链接 <https://...>
            s = s.replace(/&lt;(https?:\/\/[^&]+)&gt;/g, function (_, u) {
                return '<a href="' + u + '" target="_blank" rel="noopener">' + u + '</a>';
            });
            // 标准链接 [text](url)
            s = s.replace(/\[([^\]]+)\]\((https?:\/\/[^)]+)\)/g, function (_, t, u) {
                return '<a href="' + u + '" target="_blank" rel="noopener">' + t + '</a>';
            });
            // 行内代码
            s = s.replace(/`([^`]+)`/g, function (_, c) { return '<code>' + c + '</code>'; });
            // 粗体 / 斜体
            s = s.replace(/\*\*([^*]+)\*\*/g, '<strong>$1</strong>');
            s = s.replace(/\*([^*]+)\*/g, '<em>$1</em>');
            return s;
        }
        var lines = String(md || '').replace(/\r\n?/g, '\n').split('\n');
        var out = [], i = 0;
        function isTableSep(l) { return /^\s*\|?[\s:\-|]+\|?\s*$/.test(l) && l.indexOf('-') >= 0; }
        function cells(l) {
            var a = l.split('|');
            return a.slice(1, a.length - 1).map(function (x) { return x.trim(); });
        }
        while (i < lines.length) {
            var line = lines[i];
            if (/^\s*$/.test(line)) { i++; continue; }
            var h = line.match(/^(#{1,6})\s+(.*)$/);
            if (h) { var n = h[1].length; out.push('<h' + n + '>' + inline(h[2]) + '</h' + n + '>'); i++; continue; }
            if (/^\s*---+\s*$/.test(line)) { out.push('<hr>'); i++; continue; }
            if (/^\s*\|/.test(line) && i + 1 < lines.length && isTableSep(lines[i + 1])) {
                var head = cells(line); i += 2;
                var rows = [];
                while (i < lines.length && /^\s*\|/.test(lines[i])) { rows.push(cells(lines[i])); i++; }
                var t = '<table><thead><tr>';
                head.forEach(function (x) { t += '<th>' + inline(x) + '</th>'; });
                t += '</tr></thead><tbody>';
                rows.forEach(function (r) {
                    t += '<tr>'; r.forEach(function (c) { t += '<td>' + inline(c) + '</td>'; }); t += '</tr>';
                });
                t += '</tbody></table>';
                out.push(t); continue;
            }
            if (/^\s*>\s?/.test(line)) {
                var q = [];
                while (i < lines.length && /^\s*>\s?/.test(lines[i])) { q.push(lines[i].replace(/^\s*>\s?/, '')); i++; }
                out.push('<blockquote>' + inline(q.join(' ')) + '</blockquote>'); continue;
            }
            if (/^\s*[-*]\s+/.test(line)) {
                var ul = [];
                while (i < lines.length && /^\s*[-*]\s+/.test(lines[i])) { ul.push(lines[i].replace(/^\s*[-*]\s+/, '')); i++; }
                out.push('<ul>' + ul.map(function (x) { return '<li>' + inline(x) + '</li>'; }).join('') + '</ul>'); continue;
            }
            if (/^\s*\d+\.\s+/.test(line)) {
                var ol = [];
                while (i < lines.length && /^\s*\d+\.\s+/.test(lines[i])) { ol.push(lines[i].replace(/^\s*\d+\.\s+/, '')); i++; }
                out.push('<ol>' + ol.map(function (x) { return '<li>' + inline(x) + '</li>'; }).join('') + '</ol>'); continue;
            }
            var para = [line]; i++;
            while (i < lines.length && !/^\s*$/.test(lines[i]) && !/^#{1,6}\s/.test(lines[i]) &&
                   !/^\s*---+\s*$/.test(lines[i]) && !/^\s*\|/.test(lines[i]) &&
                   !/^\s*>\s?/.test(lines[i]) && !/^\s*[-*]\s+/.test(lines[i]) && !/^\s*\d+\.\s+/.test(lines[i])) {
                para.push(lines[i]); i++;
            }
            out.push('<p>' + inline(para.join(' ')) + '</p>');
        }
        return out.join('\n');
    }

    // ---------- 接收 C++ 渲染指令 ----------
    window.__render = function (m) {
        if (!m || !m.cmd) return;
        switch (m.cmd) {
            case 'page':
                go(m.page);
                break;
            case 'settings':
                // 从 data.dat 恢复用户设置：主题 + 作业偏好
                if (m.theme) applyTheme(m.theme);
                if (typeof m.hwCount === 'number') { $('hw-count').value = m.hwCount; }
                if (typeof m.hwTypes === 'string' && m.hwTypes) {
                    document.querySelectorAll('.hw-types input').forEach(function (c) {
                        c.checked = m.hwTypes.indexOf(c.value) !== -1;
                    });
                }
                if (typeof m.hwMax === 'number') { $('hw-max').value = m.hwMax; syncRange(); }
                if (typeof m.hwExact === 'boolean') { $('hw-exact').checked = m.hwExact; }
                if (typeof m.hwAnswers === 'boolean') { $('hw-answers').checked = m.hwAnswers; }
                break;
            case 'theme':
                if (m.system) {
                    window.__sysTheme = m.system;
                    if (window.__theme === 'auto') applyTheme('auto');
                }
                if (m.accent) document.documentElement.style.setProperty('--accent', m.accent);
                break;
            case 'score':
                if ($('home-score')) $('home-score').textContent = m.score;
                if ($('home-level')) $('home-level').textContent = m.level;
                if ($('ch-score')) $('ch-score').textContent = m.score;
                if ($('ch-level')) $('ch-level').textContent = m.level;
                if ($('hw-level')) $('hw-level').textContent = m.level;
                if ($('test-level')) $('test-level').textContent = m.level;
                // 等级进度条 + 文字（数据由 C++ 下发，纯显示）
                var pct = Math.max(0, Math.min(100, Number(m.progress) || 0));
                var tip = m.progressTip || '';
                if ($('home-progress-fill')) $('home-progress-fill').style.width = pct + '%';
                if ($('home-progress-tip')) $('home-progress-tip').textContent = tip;
                if ($('ch-progress-fill')) $('ch-progress-fill').style.width = pct + '%';
                if ($('ch-progress-tip')) $('ch-progress-tip').textContent = tip;
                break;
            case 'challenge':
                if ($('ch-levelbadge')) $('ch-levelbadge').textContent = m.level + ' · ' + m.levelName;
                if ($('ch-question')) $('ch-question').textContent = m.question;
                if ($('ch-input')) { $('ch-input').value = ''; $('ch-input').focus(); }
                if ($('ch-feedback')) { $('ch-feedback').textContent = ''; $('ch-feedback').className = 'quiz-feedback'; }
                break;
            case 'feedback': {
                var fb = $(m.zone === 'challenge' ? 'ch-feedback' : 'test-feedback');
                if (fb) {
                    fb.textContent = m.text || '';
                    fb.className = 'quiz-feedback ' + (m.ok ? 'ok' : 'no');
                }
                break;
            }
            case 'testQuestion':
                if ($('test-remain')) $('test-remain').textContent = '剩余 ' + m.left + ' 题';
                if ($('test-level')) $('test-level').textContent = m.level;
                if ($('test-question')) $('test-question').textContent = m.question;
                if ($('test-input')) { $('test-input').value = ''; $('test-input').focus(); }
                if ($('test-feedback')) { $('test-feedback').textContent = ''; $('test-feedback').className = 'quiz-feedback'; }
                if ($('test-box')) $('test-box').classList.remove('hidden');
                if ($('test-result')) $('test-result').classList.add('hidden');
                break;
            case 'testTimer':
                if ($('test-timer')) $('test-timer').textContent = m.text;
                break;
            case 'testResult':
                if ($('res-correct')) $('res-correct').textContent = m.correct;
                if ($('res-wrong')) $('res-wrong').textContent = m.wrong;
                if ($('res-time')) $('res-time').textContent = m.time;
                if ($('res-earned')) $('res-earned').textContent = '+' + m.earned;
                if ($('test-box')) $('test-box').classList.add('hidden');
                if ($('test-result')) $('test-result').classList.remove('hidden');
                break;
            case 'smartResult':
                if ($('smart-result')) $('smart-result').textContent = m.text;
                break;
            case 'toast':
                showToast(m.text);
                break;
            case 'hwPreview':
                renderHomeworkPreview(m);
                break;
            case 'help':
                if ($('help-body')) $('help-body').innerHTML = mdToHtml(m.md);
                break;
        }
    };

    // 将 C++ 下发的题目渲染成教辅风格预览（纯视图，题目数据来自 C++）
    function renderHomeworkPreview(m) {
        var box = $('hw-preview');
        if (!box) return;
        box.classList.remove('hidden');
        $('hw-preview-meta').textContent = m.meta || '';

        var groupNames = ['一、加法运算', '二、减法运算', '三、乘法运算', '四、除法运算'];
        var rank = { '+': 0, '−': 1, '×': 2, '÷': 3 };
        var qs = m.qs || [];
        var groups = [[], [], [], []];
        qs.forEach(function (q) {
            var r = rank[q.s] === undefined ? 0 : rank[q.s];
            groups[r].push(q);
        });

        var html = '', num = 0;
        groups.forEach(function (list, gi) {
            if (!list.length) return;
            html += '<div class="hw-pv-group"><h5>' + groupNames[gi] + '（共 ' + list.length + ' 题）</h5>';
            list.forEach(function (q) {
                num++;
                html += '<div class="hw-pv-row">' + num + '. ' + q.o + ' ' + q.s + ' ' + q.t + ' = ________</div>';
            });
            html += '</div>';
        });
        $('hw-preview-questions').innerHTML = html;

        var ansBox = $('hw-preview-answers');
        if (m.withAnswers) {
            var ans = '';
            qs.forEach(function (q, i) {
                ans += (i % 8 === 0 && i > 0 ? '\n' : '') + (i + 1) + '. ' + q.a + '　';
            });
            $('hw-preview-answer-list').textContent = ans;
            ansBox.classList.remove('hidden');
        } else {
            ansBox.classList.add('hidden');
        }
        box.scrollIntoView({ behavior: 'smooth', block: 'nearest' });
    }

    // ---------- 主题（界面外观，纯前端行为） ----------
    function applyTheme(theme) {
        window.__theme = theme;
        var actual = theme === 'auto' ? (window.__sysTheme || 'dark') : theme;
        document.documentElement.setAttribute('data-theme', actual);
        document.querySelectorAll('.theme-swatch').forEach(function (el) {
            el.classList.toggle('selected', el.getAttribute('data-theme') === theme);
        });
    }
    $('btn-theme').addEventListener('click', function () {
        // 主页按钮只在 auto/light/dark 间循环；green/blue 仅在设置页可选
        var order = ['auto', 'light', 'dark'];
        var cur = window.__theme || 'auto';
        var idx = order.indexOf(cur);
        // 当前是 green/blue（不在循环内）时先回到 auto，再进入三元循环
        var next = idx === -1 ? 'auto' : order[(idx + 1) % order.length];
        applyTheme(next);
        action('theme', { theme: next });
        showToast('主题：' + next);
    });
    document.querySelectorAll('.theme-swatch').forEach(function (btn) {
        btn.addEventListener('click', function () {
            var t = btn.getAttribute('data-theme');
            applyTheme(t);
            action('theme', { theme: t });
        });
    });

    // ---------- 主界面导航：只转发，不决策 ----------
    document.querySelectorAll('[data-go]').forEach(function (btn) {
        btn.addEventListener('click', function () {
            action('page', { page: btn.getAttribute('data-go') });
        });
    });
    document.querySelectorAll('[data-back]').forEach(function (btn) {
        btn.addEventListener('click', function () {
            // 设置子页的返回按钮带 data-back="settings"，其余默认回主页
            var target = btn.getAttribute('data-back') || 'home';
            action('page', { page: target });
        });
    });
    $('btn-settings').addEventListener('click', function () { action('page', { page: 'settings' }); });

    // ---------- 大闯关：输入与提交转发给 C++ ----------
    function submitChallenge() {
        var v = $('ch-input').value.trim();
        if (v !== '') action('challengeSubmit', { answer: v });
    }
    $('ch-submit').addEventListener('click', submitChallenge);
    $('ch-input').addEventListener('keydown', function (e) {
        if (e.key === 'Enter') { e.preventDefault(); submitChallenge(); }
    });

    // ---------- 做作业：数量 / 题型 / 难度选项 ----------
    function hwCount() {
        var el = $('hw-count');
        var n = parseInt(el.value, 10);
        if (isNaN(n) || n < 1) n = 1;
        if (n > 500) n = 500;
        el.value = n;
        return n;
    }
    document.querySelectorAll('.hw-step').forEach(function (b) {
        b.addEventListener('click', function () {
            $('hw-count').value = hwCount() + parseInt(b.getAttribute('data-step'), 10);
            hwCount();
        });
    });
    function syncRange() {
        var m = parseInt($('hw-max').value, 10);
        $('hw-max-val').textContent = '1 – ' + m;
    }
    $('hw-max').addEventListener('input', syncRange);
    document.querySelectorAll('.hw-preset').forEach(function (b) {
        b.addEventListener('click', function () {
            $('hw-max').value = b.getAttribute('data-max');
            syncRange();
        });
    });
    $('hw-generate').addEventListener('click', function () {
        var types = '';
        document.querySelectorAll('.hw-types input:checked').forEach(function (c) { types += c.value; });
        if (!types) { showToast('请至少选择一种题目类型'); return; }
        action('homeworkGenerate', {
            count: hwCount(),
            types: types,
            max: parseInt($('hw-max').value, 10),
            exact: $('hw-exact').checked ? 1 : 0,
            answers: $('hw-answers').checked ? 1 : 0
        });
    });

    // 预览区交互：收起 / 保存到电脑 / 重新生成
    $('hw-preview-close').addEventListener('click', function () {
        $('hw-preview').classList.add('hidden');
    });
    $('hw-preview-save').addEventListener('click', function () {
        action('homeworkSave');
    });
    $('hw-preview-regenerate').addEventListener('click', function () {
        $('hw-generate').click();
    });

    // ---------- 测试 ----------
    function submitTest() {
        var v = $('test-input').value.trim();
        if (v !== '') action('testSubmit', { answer: v });
    }
    $('test-submit').addEventListener('click', submitTest);
    $('test-input').addEventListener('keydown', function (e) {
        if (e.key === 'Enter') { e.preventDefault(); submitTest(); }
    });

    // ---------- 人工智能（表达式计算器） ----------
    function runSmart() {
        var v = $('smart-input').value.trim();
        if (v !== '') action('smart', { input: v });
    }
    $('smart-run').addEventListener('click', runSmart);
    $('smart-input').addEventListener('keydown', function (e) {
        if (e.key === 'Enter') { e.preventDefault(); runSmart(); }
    });

    // ---------- 设置子页 ----------
    document.querySelectorAll('[data-setting]').forEach(function (btn) {
        btn.addEventListener('click', function () {
            var k = btn.getAttribute('data-setting');
            if (k === 'about') action('page', { page: 'about' });
            else if (k === 'personalize') action('page', { page: 'personalize' });
            else if (k === 'update') action('page', { page: 'update' });
            else if (k === 'help') action('page', { page: 'help' });
            else if (k === 'thanks') action('page', { page: 'thanks' });
        });
    });

    // 更新二级页：Github 更新跳转 Releases（链接由 C++ open update 分支提供）
    document.querySelectorAll('[data-open]').forEach(function (btn) {
        btn.addEventListener('click', function () {
            action('open', { target: btn.getAttribute('data-open') });
        });
    });

    // ---------- 鸣谢：点击画面任意位置停止播放并返回设置页 ----------
    var thanksStage = $('thanks-stage');
    if (thanksStage) thanksStage.addEventListener('click', function () {
        action('page', { page: 'settings' });
    });

    // ---------- 全局 Esc 返回 ----------
    document.addEventListener('keydown', function (e) {
        if (e.key !== 'Escape') return;
        // 设置子页（关于/个性化/更新/帮助/鸣谢）Esc 返回设置页，其余返回主页
        var p = window.__currentPage;
        var target = (p === 'about' || p === 'personalize' || p === 'update' || p === 'help' || p === 'thanks') ? 'settings' : 'home';
        action('page', { page: target });
    });

    // ---------- 初始化 ----------
    applyTheme('auto');
    send('ready');
})();
