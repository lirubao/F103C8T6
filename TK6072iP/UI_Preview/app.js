/* 双工艺 HMI · 800×480 离线高保真预览原型
 * 仅用于界面评审：数值与状态均为示意，不连接 PLC / Modbus，不修改 EasyBuilder Pro 工程。
 */
(function () {
  'use strict';

  const ICON = {
    play: '<svg viewBox="0 0 24 24"><path d="M7 4.8v14.4L19 12z"/></svg>',
    stop: '<svg viewBox="0 0 24 24"><rect x="5" y="5" width="14" height="14" rx="1.5"/></svg>',
    stopOct: '<svg viewBox="0 0 24 24"><path d="M7.2 2.5h9.6l4.7 4.7v9.6l-4.7 4.7H7.2l-4.7-4.7V7.2zM8 8v8h8V8z" fill-rule="evenodd"/></svg>',
    reset: '<svg viewBox="0 0 24 24"><path d="M12 4a8 8 0 1 0 7.7 10h-2.1A6 6 0 1 1 12 6c1.7 0 3.2.7 4.2 1.8L13 11h7V4l-2.3 2.3A8 8 0 0 0 12 4z"/></svg>',
    gear: '<svg viewBox="0 0 24 24"><path d="M10.3 2h3.4l.6 2.6 1.8.8 2.3-1.4 2.4 2.4-1.4 2.3.8 1.8L23 11v2.8l-2.6.6-.8 1.8 1.4 2.3-2.4 2.4-2.3-1.4-1.8.8-.6 2.6h-3.4l-.6-2.6-1.8-.8-2.3 1.4-2.4-2.4 1.4-2.3-.8-1.8L1 13.8V11l2.6-.6.8-1.8L3 6.3l2.4-2.4 2.3 1.4 1.8-.8zM12 8a4 4 0 1 0 0 8 4 4 0 0 0 0-8z" fill-rule="evenodd"/></svg>',
    list: '<svg viewBox="0 0 24 24"><path d="M4 5h3v3H4zM9 5h11v3H9zM4 10.5h3v3H4zM9 10.5h11v3H9zM4 16h3v3H4zM9 16h11v3H9z"/></svg>',
    pulse: '<svg viewBox="0 0 24 24"><path d="M2 12h4l2.1-6.4L12.4 19l3-10 1.7 3H22v2h-6.3l-1.2-2.2L11 23 7.6 8.8 6.4 14H2z"/></svg>',
    trash: '<svg viewBox="0 0 24 24"><path d="M9 3h6l1 2h4v2H4V5h4zM6 9h12l-1 11H7zM9.5 11v7h1.8v-7zM12.7 11v7h1.8v-7z" fill-rule="evenodd"/></svg>',
    save: '<svg viewBox="0 0 24 24"><path d="M4 3h13l3 3v15H4zM8 5v5h7V5zM7 13v6h10v-6z"/></svg>',
    back: '<svg viewBox="0 0 24 24"><path d="M11 5 4 12l7 7v-4h9v-6h-9z"/></svg>',
    up: '<svg viewBox="0 0 24 24"><path d="M12 4 3 15h6v5h6v-5h6z"/></svg>',
    down: '<svg viewBox="0 0 24 24"><path d="M12 20 3 9h6V4h6v5h6z"/></svg>',
    set: '<svg viewBox="0 0 24 24"><path d="M3 5h18v3H3zM3 11h18v3H3zM3 17h18v3H3z"/></svg>',
    bowl: '<svg viewBox="0 0 24 24"><path d="M3 10h18a9 9 0 0 1-7.5 8.9V21h4v2H6.5v-2h4v-2.1A9 9 0 0 1 3 10z"/></svg>',
    group: '<svg viewBox="0 0 24 24"><path d="M3 3h8v8H3zM13 3h8v8h-8zM3 13h8v8H3zM13 13h8v8h-8z"/></svg>',
    drop: '<svg viewBox="0 0 24 24"><path d="M12 2.5S5 10 5 15a7 7 0 0 0 14 0c0-5-7-12.5-7-12.5z"/></svg>',
    stir: '<svg viewBox="0 0 24 24"><path d="M4 6h16v2H4zM11 8h2v13h-2zM5 12c2-2 4-2 6 0v2c-2-2-4-2-6 0zM13 12l6-2v2l-6 2z"/></svg>',
    undo: '<svg viewBox="0 0 24 24"><path d="M9 5 4 10l5 5V9c5 0 8 3 8 7 0-8-4-11-8-11z"/></svg>',
    tick: '<svg viewBox="0 0 24 24"><path d="M9.5 17.5 3 11l2-2 4.5 4.5L19 4l2 2z"/></svg>',
    edit: '<svg viewBox="0 0 24 24"><path d="m4 16.5 1 4 4-1L20 8.5 15.5 4zM3 21h18v1H3z"/></svg>'
  };

  const SCREENS = [
    { id: 'P00', group: '公共框架', title: '语言选择', sub: '开机首页 / 中英双语入口', desc: '<b>设计意图：</b>用大字号中文标题与两个宽大的语言入口建立品牌第一印象。蓝色代表多头工艺的精密与克制，橙黄色点缀与螺旋工艺的暖色形成呼应。按钮触控区 272×86，远大于 80×48 下限。' },
    { id: 'P01', group: '公共框架', title: '工艺模式选择', sub: '设备类型切换 / 停机联锁', desc: '<b>设计意图：</b>将「多头定量」与「螺旋计量」做成同等权重的大卡片，当前模式以青色描边、顶部光带和「当前模式」标签强调。底部固定说明切模式前置条件：停机、无报警、无校准、具备权限。' },
    { id: 'P02', group: '公共框架', title: '报警与通信诊断', sub: '故障分级 / 握手指令与标定诊断', desc: '<b>设计意图：</b>红=故障、黄=警告、灰=已确认，颜色只承担状态语义。右侧直接暴露通信成功/失败计数、协议 0x0200 与握手结果码，方便现场区分「动作未执行」「模式不匹配」「Flash 失败」等原因。' },
    { id: 'P03', group: '公共框架', title: '重量标定', sub: '公共标定框架 / 0.01 g 实时重量', desc: '<b>设计意图：</b>把危险动作收敛到独立标定页：顶部四步流程明确当前位置；砝码重量输入用琥珀色强调（0.1 g 单位换算）；零点、砝码、保存三个写 Flash 动作均设二次确认。' },
    { id: 'M00', group: 'MODE 0 · 多头定量', title: '主工作界面', sub: '8 头卡片 / 配方与放料方式 / 全局命令', desc: '<b>设计意图：</b>8 个头以 4×2 等宽卡片铺开，当前读数最大，目标值与状态标签次之；所有操作收敛到右侧 48px 高的全局按钮栏与底部选中头操作条，避免原机每卡小按钮低于触控下限。SG 数粒子模式、BZC 补重使用独立角标；急停红色仅保留一个。' },
    { id: 'M01', group: 'MODE 0 · 多头定量', title: '参数设置', sub: '主振 / 清料 / 补料参数 / 未保存提示', desc: '<b>设计意图：</b>深色表单搭配等宽数字，按功能分为多组；每个字段在名称下方附控制字地址，避免现场误调。待保存项以琥珀色描边，底部同时提供保存参数 0x0048、保存并应用 0x004E 与恢复默认的二次确认入口。' },
    { id: 'M02', group: 'MODE 0 · 多头定量', title: '运行状态', sub: '各头连接与物料检测 / 包装机信号 / 联机测试', desc: '<b>设计意图：</b>把每头的连接、ADC、物料、堵料、称重完成做成可快速扫视的状态矩阵；异常用红色，待确认用黄色。右侧三盏包装机信号灯与联机/空包测试开关比普通文字更直观。' },
    { id: 'S00', group: 'MODE 1 · 螺旋计量', title: '主操作界面', sub: '大重量显示 / 周期计时 / 输出镜像', desc: '<b>设计意图：</b>中央以 70px 等宽数字显示实时重量，旁边绿色等宽数字显示周期计时。SC 状态从停→稳→零点→定值→夹袋→供料→搅拌→卸料八段横向展开；底部九键中绿色启动、红色急停形成强区分，其余采用描边弱化。' },
    { id: 'S01', group: 'MODE 1 · 螺旋计量', title: '参数设定', sub: '频率 / 脉冲 / 修正 / 时序 / 搅拌', desc: '<b>设计意图：</b>按螺旋工艺的脉冲控制、重量修正、时序夹袋、搅拌与自动供料分组，标签与地址一一对应，32 位参数标注高低字。示例中「慢加频率」以琥珀色显示修改未保存，底部动态提示改动数量与保存状态。' },
    { id: 'S02', group: 'MODE 1 · 螺旋计量', title: '配方管理', sub: '20 组配方 / 读入当前 / 应用 / 保存', desc: '<b>设计意图：</b>左侧 5×4 紧凑配方索引中，已用配方青色、当前配方高亮、空槽虚线灰显；右侧呈现选中配方摘要与 4 个明确动作：读入当前、保存当前、应用配方（二次确认）、校验/保存。' }
  ];

  const NAV_GROUPS = [
    { name: '公共框架 · PUBLIC', icon: '◇', ids: ['P00', 'P01', 'P02', 'P03'] },
    { name: 'MODE 0 · 多头定量', icon: '▦', ids: ['M00', 'M01', 'M02'] },
    { name: 'MODE 1 · 螺旋计量', icon: '◉', ids: ['S00', 'S01', 'S02'] }
  ];

  const state = {
    current: 'P00', modal: null, toast: null, head: 0, recipe: 0, discharge: 0,
    run: false, test: false, emptyRun: false, s01tab: 0, recSel: 7, calStep: 2,
    sc: { running: true, supply: true, stirring: true, estop: false, weight: 100.00, timer: 0.000, batch: 1268 },
    mh: {
      params: {
        mainFreq: 45.0, clearSpeed: 42, decelAdj: 0, slowest: 35, boostFreq: 65.0, boostPeriod: 2.0,
        boostDelay: 0.00, countWeight: 0.5, countGap: 0.08, boostRetain: 2.4,
        zeroDelay: 0.00, compensate: 0.00, vibrateMode: 0, mainStep: 120, lowerOffset: 0.2, upperOffset: 0.3
      },
      saved: false
    }
  };
  const heads = Array.from({ length: 8 }, (_, i) => ({
    no: String(i + 1).padStart(2, '0'), online: ![4, 6].includes(i), weight: [100.0, 100.0, 99.8, 100.0, 0.0, 100.0, 99.6, 100.0][i],
    target: 100.0, sg: i === 2 || i === 6, bzc: i === 1 || i === 4, complete: i < 6,
    group: [1, 1, 2, 2, 1, 3, 2, 3][i], status: i === 4 ? '失联' : (i < 6 ? '到位' : '供料中')
  }));
  const DISCHARGE_MODES = ['同时放料', '先后放料', '间隔放料', '循环放料', '整组循环', '同时按序', '单头放料'];

  function toast(msg) {
    const old = document.querySelector('.toast');
    if (old) old.remove();
    const t = document.createElement('div');
    t.className = 'toast';
    t.textContent = msg;
    document.body.appendChild(t);
    setTimeout(() => t.remove(), 2100);
  }

  function closeModal() { state.modal = null; render(); }
  function confirmModal(opts) {
    state.modal = Object.assign({ danger: false, confirm: '确认执行', cancel: '取消' }, opts);
    render();
  }
  function okModal() {
    const m = state.modal;
    state.modal = null;
    if (m && m.onOk) m.onOk();
    render();
  }
  function go(id) {
    if (!SCREENS.some(s => s.id === id)) return;
    state.current = id; state.modal = null; history.replaceState(null, '', '#screen=' + id);
    render(); updateChrome();
  }
  function screenMeta(id) { return SCREENS.find(s => s.id === id) || SCREENS[0]; }

  function topbar(opts) {
    opts = opts || {};
    return '<div class="topbar">' +
      '<div class="brandmark">衡</div>' +
      '<div class="brandtext">智能分装控制</div>' +
      '<span class="brandsub">DUAL&nbsp;PROCESS</span>' +
      '<span class="chip ' + (opts.mode === 'SC' ? 'amber' : 'teal') + '" style="margin-left:4px">' + (opts.mode === 'SC' ? 'MODE 1 · 螺旋计量' : opts.mode === 'MH' ? 'MODE 0 · 多头定量' : 'TK6072iP · 800×480') + '</span>' +
      '<div class="grow"></div>' +
      (opts.comm === false ? '<span class="chip red"><span class="dot red"></span>通信断线</span>' : '<span class="chip teal"><span class="dot green"></span>通信正常</span>') +
      '<span class="chip">' + (opts.time || '14:06:51') + '</span>' +
      '<span class="chip blue">' + (opts.user || '工程师') + '</span>' +
      '</div>';
  }

  function modalHtml() {
    const m = state.modal;
    if (!m) return '';
    return '<div class="overlay"><div class="dialog ' + (m.danger ? 'danger' : '') + '">' +
      '<div class="dhead"><span class="dicon">' + (m.danger ? '!' : '?') + '</span>' + m.title + '</div>' +
      '<div class="dbody">' + m.text + '</div>' +
      (m.info ? '<div class="dinfo">' + m.info + '</div>' : '') +
      '<div class="dfoot"><button class="btn ghost" onclick="closeModal()">' + m.cancel + '</button><button class="btn ' + (m.danger ? 'danger' : 'primary') + '" onclick="okModal()">' + m.confirm + '</button></div>' +
      '</div></div>';
  }

  // ------------------------------------------------------------ P00
  function P00() {
    return '<div class="hmi lang-screen">' +
      '<div class="decor a"></div><div class="decor b"></div><div class="decor c"></div>' +
      '<div class="lang-head"><div class="brandmark">衡</div><span>DUAL-PROCESS WEIGHING &amp; PACKAGING CONTROL</span></div>' +
      '<div class="lang-title">双工艺<span>智能分装</span></div>' +
      '<div class="lang-sub">称重 · 定量 · 包装 一体控制平台</div>' +
      '<div class="lang-en">Multi-head weighing&nbsp;&nbsp;/&nbsp;&nbsp;Screw auger dosing</div>' +
      '<div class="lang-line"></div>' +
      '<div class="lang-feature"><span class="chip teal">● 运行就绪</span><span class="chip">100–240 V AC</span><span class="chip">RS-232 / RS-485</span></div>' +
      '<button class="lang-btn zh" onclick="go(\'P01\')"><span class="flag">中</span><span><span class="langname">中文</span><div class="langdesc">简体中文 · 触摸进入</div></span><span class="arrow">›</span></button>' +
      '<button class="lang-btn en" style="left:414px" onclick="go(\'P01\')"><span class="flag">EN</span><span><span class="langname">English</span><div class="langdesc">Touch to enter</div></span><span class="arrow">›</span></button>' +
      '<div class="lang-orb-ring"></div><div class="lang-orb"></div>' +
      '<div class="lang-foot"><span>汉显智能 · HMI DESIGN PREVIEW</span><span>FW 0x0103&nbsp;&nbsp;|&nbsp;&nbsp;BUILD 0x0003&nbsp;&nbsp;|&nbsp;&nbsp;TK6072iP 800×480</span></div>' +
      '</div>';
  }

  // ------------------------------------------------------------ P01
  function P01() {
    return '<div class="hmi">' +
      topbar({ time: '14:07:02', user: '工程师' }) +
      '<div class="screen-title"><span class="ribbon"></span><span class="t">选择工艺模式</span><span class="hint">设备类型切换 · device_type 0x0020</span><div class="grow"></div><span class="chip teal"><span class="dot green"></span>当前：MODE 0</span><span class="chip amber">允许切换</span></div>' +
      '<div class="mode-card active" style="left:10px" onclick="go(\'M00\')">' +
        '<div class="glow"></div>' +
        '<div class="mode-top"><span class="mode-index">MODE 0</span><span class="chip teal">当前模式</span><span class="chip sm">多组配方 · 8 头</span></div>' +
        '<div class="mode-art mh"><i></i><i></i><i></i><i></i><i></i><i></i><i></i><i></i></div>' +
        '<div class="mode-title">多头定量分装机</div>' +
        '<div class="mode-desc">8 路称重斗协同配料，清料 / 开启 / 编组 / 放料一屏掌控。</div>' +
        '<div class="mode-feature-row"><span class="chip teal">主振三段给料</span><span class="chip">清料速度</span><span class="chip">补料中心频率</span><span class="chip">SG 数粒</span><span class="chip">BZC 补重</span></div>' +
        '<div class="go">' + ICON.play + ' 进入多头界面</div>' +
      '</div>' +
      '<div class="mode-card alt" style="left:411px" onclick="go(\'S00\')">' +
        '<div class="glow"></div>' +
        '<div class="mode-top"><span class="mode-index">MODE 1</span><span class="chip amber">螺旋工艺</span><span class="chip sm">快 / 中 / 慢</span></div>' +
        '<div class="mode-art" style="display:grid;place-items:center"><svg width="126" height="126" viewBox="0 0 126 126"><circle cx="63" cy="63" r="52" fill="rgba(8,25,37,.55)" stroke="rgba(251,146,60,.28)"/><path d="M63 16C93 30 99 55 80 70C65 82 44 85 32 105" fill="none" stroke="#fb923c" stroke-width="11" stroke-linecap="round"/><path d="M63 16C93 30 99 55 80 70C65 82 44 85 32 105" fill="none" stroke="#fde68a" stroke-width="2" stroke-linecap="round" opacity=".7"/><path d="M36 28C65 18 93 38 89 67" fill="none" stroke="#fdba74" stroke-width="3" stroke-linecap="round" opacity=".5"/><circle cx="96" cy="95" r="7" fill="#fbbf24"/></svg></div>' +
        '<div class="mode-title">螺旋计量包装机</div>' +
        '<div class="mode-desc">伺服螺旋快中慢三段脉冲给料，定量或称重模式灵活切换。</div>' +
        '<div class="mode-feature-row"><span class="chip amber">20 组配方</span><span class="chip">快 5000 / 中 4000 / 慢 2000 Hz</span><span class="chip">夹袋 / 卸料</span><span class="chip">搅拌供料</span></div>' +
        '<div class="go">' + ICON.play + ' 进入螺旋界面</div>' +
      '</div>' +
      '<div class="mode-note"><span style="color:#fbbf24;font-size:15px">▲</span><span><b>切换条件：</b>设备已停机 · 无故障报警 · 无校准 / 保存请求 · 工程师权限</span><span class="grow"></span><span style="color:#a4874c">切换后界面与可写参数随工艺自动重构</span></div>' +
      '</div>';
  }

  // ------------------------------------------------------------ M00
  function headCard(h, i) {
    const w = h.weight.toFixed(1), pct = Math.min(100, Math.max(4, h.weight / h.target * 100));
    return '<div class="headcard ' + (state.head === i ? 'selected' : '') + '" onclick="selectHead(' + i + ')">' +
      '<div class="hc-top"><span class="hc-id">' + h.no + '</span><span class="hc-label">' + (i === 0 ? '秤头 · 主' : '秤头') + '</span><span class="hc-state"><span class="dot ' + (h.online ? 'green' : 'red') + '"></span>' + h.status + '</span></div>' +
      '<div class="hc-weight"><span class="w">' + w + '</span><span class="u">g</span></div>' +
      '<div class="hc-line"><span>目标 <b>' + h.target.toFixed(1) + ' g</b></span><span>组 <b>' + h.group + '</b></span></div>' +
      '<div class="hc-tags">' + (h.sg ? '<span class="mini-tag">SG</span>' : '') + (h.bzc ? '<span class="mini-tag amber">BZC</span>' : '') + (!h.sg && !h.bzc ? '<span class="mini-tag gray">STD</span>' : '') + '</div>' +
      '<div class="hc-bar ' + (h.status === '供料中' || !h.online ? 'warn' : '') + '"><i style="width:' + (h.online ? pct : 100) + '%"></i></div>' +
      '</div>';
  }
  function cycleRecipe() {
    state.recipe = (state.recipe + 1) % 8;
    toast('配方写入目标寄存器 0x0077：' + (state.recipe + 1) + ' - 配方' + '一二三四五六七八'[state.recipe]);
    render();
  }
  function cycleDischarge() { state.discharge = (state.discharge + 1) % DISCHARGE_MODES.length; toast('放料方式 0x008C：' + DISCHARGE_MODES[state.discharge]); render(); }
  function selectHead(i) { state.head = i; render(); }
  function mhCommand(kind) {
    if (kind === 'allDischarge') confirmModal({ title: '确认全部放料？', danger: true, text: '将向 <b>0x0051</b> 写入 <b>1</b>，命令全部 8 个称头同时进入手动放料流程。', info: '前置联锁：<code>0x0021 bit1 就绪</code> 且无报警。请确认称斗下方已放置接料容器，现场人员已撤离运动部件。', confirm: '确认全部放料', onOk: () => toast('示意：0x0051 已写入 1，等待握手结果码…') });
    else if (kind === 'allClear') confirmModal({ title: '确认全部清料？', danger: true, text: '将向 <b>0x0046</b> 写入 <b>1</b>，所有称头以清料速度持续振动，直至料斗排空。', info: '清料期间请勿把手伸入称斗；可随时按 <b>停止 0x0041</b> 或 <b>急停 0x0042</b> 中止。', confirm: '确认全部清料', onOk: () => toast('示意：0x0046 已写入 1，握手成功后开始清料') });
    else if (kind === 'estop') confirmModal({ title: '确认立即急停？', danger: true, text: '将向 <b>0x0042</b> 写入 <b>1</b>，立即停止供料与振动，并锁定执行器输出。', info: '这是最高优先级命令。执行后请检查现场，确认安全后使用 <b>复位 0x0043</b> 清除报警状态。', confirm: '立即急停', onOk: () => { state.mh.params = Object.assign({}, state.mh.params); toast('示意：急停 0x0042 已写入，系统进入安全停止'); } });
    else if (kind === 'start') { state.run = true; toast('示意：0x0040 启动 → 0x0072 成功序号递增'); render(); }
    else if (kind === 'stop') { state.run = false; toast('示意：0x0041 停止，执行器受控停止'); render(); }
    else if (kind === 'reset') toast('示意：0x0043 复位 / 清报警');
    else if (kind === 'doDrop') confirmModal({ title: '确认 ' + heads[state.head].no + ' 号头放料？', danger: true, text: '手动放料命令：<b>0x0050 + 头地址偏移</b>，目标头号写入 <b>0x0078</b>。', info: '仅 MULTIHEAD 模式支持；建议先确认目标头状态为「称重到位」。', confirm: '确认放料', onOk: () => toast('示意：' + heads[state.head].no + ' 号头放料命令已触发') });
    else if (kind === 'clearHead') confirmModal({ title: '清料 ' + heads[state.head].no + ' 号头？', text: '仅对当前选中的 ' + heads[state.head].no + ' 号头执行清料，写入命令 <b>0x0046</b>。', confirm: '确认清料', onOk: () => toast('示意：' + heads[state.head].no + ' 号头清料中…') });
    else if (kind === 'zeroCount') confirmModal({ title: '累计包数清零？', text: '将向 <b>0x0045</b> 写入 <b>1</b>，累计包数寄存器恢复为 0。', info: '只清零累计值，不改变当前配方、目标或标定参数。', confirm: '清零累计', onOk: () => toast('示意：累计包数已清零') });
  }
  function M00() {
    const sel = heads[state.head], r = state.recipe;
    return '<div class="hmi">' + topbar({ mode: 'MH', time: '14:12:38', user: '操作员' }) +
      '<div class="mh-signals">' +
        '<span class="sig"><span class="dot green"></span>料满信号</span><span class="sig"><span class="dot green"></span>下料请求信号</span><span class="sig"><span class="dot amber"></span>放料完成信号</span>' +
        '<div style="display:flex;gap:4px;align-items:center;margin-left:4px">' +
          '<span style="font-size:10px;color:#7da0b3">配方</span>' +
          '<button class="field" style="height:27px;width:133px;font-size:13px;justify-content:flex-start;border-color:#256879" onclick="cycleRecipe()">' + (state.recipe + 1) + '-配方' + '一二三四五六七八'[state.recipe] + '<span class="grow"></span><span class="caret"></span></button>' +
          '<span style="font-size:10px;color:#7da0b3;margin-left:4px">放料</span>' +
          '<button class="field" style="height:27px;width:102px;font-size:12px;justify-content:flex-start;border-color:#2b566f" onclick="cycleDischarge()">' + DISCHARGE_MODES[state.discharge] + '<span class="grow"></span><span class="caret"></span></button>' +
          '<button class="btn tiny" style="height:28px;margin-left:3px;border-color:rgba(248,113,113,.45);color:#ffc4c4;background:rgba(153,27,27,.24)" onclick="mhCommand(\'estop\')">急停 0x0042</button>' +
        '</div>' +
        '<div class="mh-top-actions"><span class="chip amber"><span class="dot amber"></span>' + (state.run ? '运行中' : '已停止') + '</span></div>' +
      '</div>' +
      '<div class="mh-grid">' + heads.map(headCard).join('') + '</div>' +
      '<div class="mh-side">' +
        '<button class="btn cyan" onclick="go(\'M01\')">' + ICON.pulse + '快速设置</button>' +
        '<button class="btn ghost" onclick="go(\'M02\')">' + ICON.list + '运行状态</button>' +
        '<button class="btn outline-amber" onclick="mhCommand(\'allDischarge\')">' + ICON.drop + '全部放料</button>' +
        '<button class="btn outline-blue" onclick="mhCommand(\'allClear\')">' + ICON.trash + '全部清料</button>' +
        '<button class="btn ghost" onclick="go(\'M01\')">' + ICON.gear + '设　　置</button>' +
        '<button class="btn primary" onclick="mhCommand(\'start\')">' + ICON.play + '开　始</button>' +
        '<button class="btn danger" onclick="mhCommand(\'stop\')">' + ICON.stopOct + '停　止</button>' +
      '</div>' +
      '<div class="mh-bottom">' +
        '<div class="who"><b>' + sel.no + ' 号头</b><span>已选中 · 状态 ' + sel.status + '</span></div>' +
        '<button class="btn outline-blue" onclick="mhCommand(\'clearHead\')">' + ICON.trash + '清料</button>' +
        '<button class="btn ghost" onclick="toast(\'示意：打开 ' + sel.no + ' 号头编组弹窗（组 1–8）\')">' + ICON.group + '编组</button>' +
        '<button class="btn outline-green" onclick="mhCommand(\'doDrop\')">' + ICON.drop + '放料</button>' +
        '<button class="btn ghost" onclick="go(\'M01\')">' + ICON.pulse + '参数</button>' +
        '<button class="btn clear" onclick="mhCommand(\'zeroCount\')"><span>清包数</span><small>0x0045</small></button>' +
      '</div>' +
      '<div class="mh-stats">' +
        '<div class="row"><span class="lbl">累计包数</span><span class="v">12,480<small>包</small></span></div>' +
        '<div class="row"><span class="lbl">生产速度</span><span class="v">42.5<small>包/分</small></span></div>' +
      '</div>' +
      '</div>';
  }

  // ------------------------------------------------------------ M01
  function adj(key, d, min, max) {
    const p = state.mh.params; p[key] = Math.min(max, Math.max(min, +(p[key] + d).toFixed(2)));
    state.mh.saved = false; render();
  }
  function mhSave(kind) {
    if (kind === 'save') confirmModal({ title: '保存多头参数到 Flash？', text: '将执行保存参数命令 <b>0x0048</b>，写入称重参数与配方数据。', info: '保存过程中请勿断电。完成后验证 <code>0x0021 bit4 未保存</code> 清零，握手结果码应为 <code>0</code>。', confirm: '保存到 Flash', onOk: () => { state.mh.saved = true; toast('示意：0x0048 保存完成，未保存标志已清零'); } });
    else if (kind === 'saveApply') confirmModal({ title: '保存并应用当前参数？', danger: true, text: '先执行 <b>0x0048</b> 保存参数，再执行 <b>0x004E</b> 保存当前称重配方并立即应用。', info: '当前设备必须处于停止或就绪状态；运行中写入会被固件以结果码 <code>1（运行禁止）</code> 拒绝。', confirm: '保存并应用', onOk: () => { state.mh.saved = true; toast('示意：保存 + 应用完成'); } });
    else if (kind === 'defaults') confirmModal({ title: '恢复多头出厂默认？', danger: true, text: '将向 <b>0x0049</b> 写入 <b>1</b>，恢复称重参数区默认值；现有配方与已标定值请提前备份。', info: '此动作不可撤销，建议在停机维护状态下由工程师执行。', confirm: '恢复默认值', onOk: () => toast('示意：0x0049 已发送，恢复默认参数') });
  }
  function M01() {
    const p = state.mh.params;
    function field(k, min, max, step, dec) {
      const v = p[k]; const txt = dec ? v.toFixed(dec) : String(v);
      const unsaved = k === 'slowest' || k === 'clearSpeed'; // 预览中展示两个「修改未保存」示例
      return '<div class="field ' + (unsaved ? 'modified' : '') + '"><span class="adj"><i onclick="event.stopPropagation();adj(\'' + k + '\',-' + step + ',' + min + ',' + max + ')">−</i></span><span>' + txt + '</span><span class="adj"><i onclick="event.stopPropagation();adj(\'' + k + '\',' + step + ',' + min + ',' + max + ')">+</i></span></div>';
    }
    function row(label, addr, k, unit, min, max, step, dec) {
      return '<div class="setting-row"><span class="name">' + label + '<span class="addr" style="margin-left:6px">' + addr + '</span></span>' + field(k, min, max, step, dec) + '<span class="unit">' + (unit || '') + '</span></div>';
    }
    return '<div class="hmi">' + topbar({ mode: 'MH', time: '14:15:06', user: '工程师' }) +
      '<div class="mtabs"><button class="mtab" onclick="go(\'M00\')">' + ICON.back + ' 工作界面</button><div class="sep"></div><button class="mtab active">' + ICON.pulse + ' 参数设置</button><button class="mtab" onclick="go(\'M02\')">' + ICON.list + ' 运行状态</button><button class="mtab" onclick="go(\'P03\')">' + ICON.edit + ' 重量标定</button><div class="headsel"><span>当前秤头</span><button class="field" onclick="state.head=(state.head+1)%8;render()">' + heads[state.head].no + ' 号头<span class="grow"></span><span class="caret"></span></button></div></div>' +
      '<div class="panel mh-settings-panel left"><div class="panel-h"><span class="bar"></span>主振 · 清料 · 补料<small>16 位无符号</small></div>' +
        row('主振中心频率', '0x0084', 'mainFreq', 'Hz', 1, 999, 1, 1) +
        row('清料速度', '0x0085', 'clearSpeed', '‰', 0, 1000, 5, 0) +
        row('最慢振动速度', '0x0087', 'slowest', 'Hz', 1, 999, 5, 0) +
        row('补料中心频率', '0x0088', 'boostFreq', 'Hz', 1, 999, 5, 1) +
        row('补料周期', '0x0089', 'boostPeriod', 's', 0.1, 60, 0.1, 1) +
        row('减速度调整', '0x0086', 'decelAdj', '', -50, 50, 1, 0) +
      '</div>' +
      '<div class="panel mh-settings-panel right"><div class="panel-h"><span class="bar" style="background:#fbbf24;box-shadow:0 0 8px rgba(251,191,36,.35)"></span>补料 · 数粒 · 补偿<small>子模式相关</small></div>' +
        row('补料停振延时', '0x008A', 'zeroDelay', 's', 0, 30, 0.1, 2) +
        row('重量补偿', '0x000A', 'compensate', 'g', -99, 99, 0.01, 2) +
        row('取零值延时', '0x0083', 'boostDelay', 's', 0, 60, 0.5, 2) +
        row('单粒重量', '0x0081', 'countWeight', 'g', 0, 100, 0.1, 1) +
        row('数粒间隔', '0x0082', 'countGap', 's', 0, 10, 0.01, 2) +
        row('补料振动时间', '0x008B', 'boostRetain', 's', 0.1, 60, 0.1, 1) +
      '</div>' +
      '<div class="mh-settings-foot"><span class="note"><span class="warn-icon">!</span>' + (state.mh.saved ? '参数已保存 · 无待写入项' : '2 项修改未保存 · 0x0021 bit4 = 1') + '</span>' +
        '<button class="btn outline-amber" onclick="toast(\'示意：按住「按下振动」仅在调试模式有效，需固件确认\')">按下振动</button>' +
        '<button class="btn ghost" onclick="go(\'P03\')">重量标定</button>' +
        '<button class="btn ghost" onclick="mhSave(\'defaults\')">恢复默认</button>' +
        '<button class="btn cyan" onclick="mhSave(\'saveApply\')">保存并应用</button>' +
        '<button class="btn primary" onclick="mhSave(\'save\')">' + ICON.save + '保存参数</button>' +
      '</div>' +
      '</div>';
  }

  // ------------------------------------------------------------ M02
  function M02() {
    const rows = heads.map((h, i) => {
      const conn = h.online ? '已连接' : '掉线';
      const adc = h.online ? '正常' : '异常';
      const mat = i === 3 ? '缺料' : '有料';
      const jam = i === 4 ? '堵料' : '否';
      const done = h.complete ? '是' : '否';
      return '<tr class="' + (i === state.head ? 'selected' : '') + '"><td>' + h.no + '</td><td class="' + (h.online ? 'ok' : 'gray') + '">' + conn + '</td><td class="' + (h.online ? 'ok' : 'gray') + '">' + adc + '</td><td class="' + (i === 3 ? 'warn' : 'ok') + '">' + mat + '</td><td class="' + (i === 4 ? 'warn' : 'ok') + '">' + jam + '</td><td class="' + (h.complete ? 'cyan' : 'gray') + '">' + done + '</td></tr>';
    }).join('');
    return '<div class="hmi">' + topbar({ mode: 'MH', time: '14:17:32', user: '工程师' }) +
      '<div class="screen-title"><span class="ribbon"></span><span class="t">运行状态</span><span class="hint">各头诊断矩阵 · 数据示意</span><div class="grow"></div><span class="chip teal"><span class="dot green"></span>CAN 在线 6/8</span><span class="chip amber">1 头缺料 · 1 头堵料</span></div>' +
      '<div class="panel status-panel"><div class="panel-h"><span class="bar"></span>秤头实时状态<small>只读监控 · 不改变执行器输出</small></div>' +
        '<table class="status-table"><colgroup><col style="width:49px"><col><col><col><col><col></colgroup><thead><tr><th>秤号</th><th>连接状态</th><th>ADC</th><th>物料</th><th>堵料</th><th>称重完成</th></tr></thead><tbody>' + rows + '</tbody></table>' +
      '</div>' +
      '<div class="panel signal-panel"><div class="panel-h"><span class="bar" style="background:#fbbf24"></span>包装机信号<small>0x00A5</small></div>' +
        '<div class="sigrow"><span>料满信号</span><span class="chip sm teal">bit0</span><span class="lamp green"></span></div>' +
        '<div class="sigrow"><span>下料请求信号</span><span class="chip sm teal">bit1</span><span class="lamp green"></span></div>' +
        '<div class="sigrow"><span>放料完成信号</span><span class="chip sm">bit2</span><span class="lamp amber"></span></div>' +
        '<div class="sigrow" style="margin-top:5px"><span>连机测试</span><span class="chip sm">0x00A3</span><span class="toggle ' + (state.test ? 'on' : '') + '" onclick="state.test=!state.test;toast(\'示意：联机测试已\'+(state.test?\'开启\':\'关闭\'));render()"></span></div>' +
        '<div class="sigrow"><span>空包运行</span><span class="chip sm">0x00A4</span><span class="toggle ' + (state.emptyRun ? 'on' : '') + '" onclick="state.emptyRun=!state.emptyRun;toast(\'示意：空包运行已\'+(state.emptyRun?\'开启\':\'关闭\'));render()"></span></div>' +
      '</div>' +
      '<div class="panel diag-mini"><div class="panel-h"><span class="bar" style="background:#a78bfa"></span>在线与偏差<small>示意数据</small></div>' +
        '<div class="diag-kv"><span>CAN 在线位图 0x00A7</span><b class="num">0x00FB</b></div>' +
        '<div class="diag-kv"><span>掉线计数 0x00AB</span><b class="num">0</b></div>' +
        '<div class="diag-kv"><span>最近一次偏差 0x00AF</span><b class="num">+0.2 g</b></div>' +
        '<div class="diag-kv"><span>本次放料结果 0x00AE</span><b class="num">100.0 g</b></div>' +
      '</div>' +
      '<div class="status-foot"><button class="btn ghost" onclick="go(\'M00\')">' + ICON.back + ' 工作界面</button><button class="btn ghost" onclick="go(\'M01\')">' + ICON.gear + ' 参数设置</button><button class="btn outline-blue" onclick="go(\'P03\')">' + ICON.edit + ' 重量标定</button><button class="btn outline-amber" onclick="go(\'P02\')">' + ICON.list + ' 报警与诊断</button><div class="grow"></div><span class="chip gray">刷新周期 500 ms · 示意</span></div>' +
      '</div>';
  }

  // ------------------------------------------------------------ S00
  function scCommand(kind) {
    if (kind === 'start') { state.sc.running = true; state.sc.supply = true; toast('示意：启动完成 → 运行中，供料使能'); render(); }
    else if (kind === 'stop') { state.sc.running = false; state.sc.supply = false; toast('示意：停止 0x0041，执行机构受控停止'); render(); }
    else if (kind === 'estop') confirmModal({ title: '确认立即急停？', danger: true, text: '将向 <b>0x0042</b> 写入 1，立即停止所有脉冲输出并关闭夹袋/卸料动作。', info: '急停后请排除现场危险，确认安全后执行 <b>复位清报警 0x0043</b>。', confirm: '立即急停', onOk: () => { state.sc.running = false; state.sc.supply = false; state.sc.stirring = false; state.sc.estop = true; toast('示意：急停已执行，系统安全锁定'); } });
    else if (kind === 'clear') confirmModal({ title: '确认螺旋清料？', danger: true, text: '将向 <b>0x0046</b> 写入 1，以清料速度驱动螺旋直至料斗排空。', info: '请确认出料口无遮挡、接料容器容积足够；清料过程中可按停止中止。', confirm: '确认清料', onOk: () => toast('示意：清料命令 0x0046 已触发') });
    else if (kind === 'supply') { state.sc.supply = !state.sc.supply; toast('示意：供料切换 0x0058 → ' + (state.sc.supply ? '供料允许' : '供料暂停')); render(); }
    else if (kind === 'stir') { state.sc.stirring = !state.sc.stirring; toast('示意：搅拌 0x0059 → ' + (state.sc.stirring ? '开启' : '关闭')); render(); }
    else if (kind === 'zero') confirmModal({ title: '清零 / 去皮？', text: '将向 <b>0x0044</b> 写入 1，当前称重值作为新的零点。', info: '请确保秤斗为空且处于静止稳定状态，否则零点将偏移。', confirm: '清零去皮', onOk: () => toast('示意：清零命令 0x0044 已发送') });
    else if (kind === 'zeroCount') confirmModal({ title: '累计包数清零？', text: '将向 <b>0x0045</b> 写入 1，累计包数恢复为 0。', confirm: '清零累计', onOk: () => { state.sc.batch = 0; toast('示意：累计包数已清零'); } });
  }
  function scAction(kind, label) { if (kind === 'settings') { go('S01'); return; } if (kind === 'stop') { scCommand('stop'); return; } scCommand(kind); }
  function S00() {
    const sc = state.sc;
    const states = ['停止', '稳定', '零点', '定值', '夹袋', '供料', '搅拌', '卸料'];
    const bits = ['夹', '松', '卸', '供', '运', '搅', '步', '警'];
    const row = (kind, label, cls) => '<button class="btn ' + (cls || 'ghost') + '" onclick="scAction(\'' + kind + '\',\'' + label + '\')">' + label + '</button>';
    return '<div class="hmi">' + topbar({ mode: 'SC', time: '14:21:09', user: '操作员' }) +
      '<div class="panel sc-main-panel">' +
        '<div class="panel-h"><span class="bar" style="background:#fb923c;box-shadow:0 0 8px rgba(251,146,60,.35)"></span>螺旋计量 · 实时监控<small>SCREW DOSING</small></div>' +
        '<div class="sc-weightbox"><div class="cap"><span class="dot cyan"></span>实时重量<span class="grow"></span><span class="addr">0x0027 / 0x0028 · int32 · ×0.01 g</span></div><div class="digits"><span class="w">' + sc.weight.toFixed(2) + '</span><span class="u">g</span></div><div class="foot"><span>高字在前 · 有符号</span><span>目标 100.00 g · 偏差 <b style="color:#7ef6d5">+0.02 g</b></span></div></div>' +
        '<div class="sc-timerbox"><div class="cap">周期计时</div><div class="digits">' + sc.timer.toFixed(3) + ' <span style="font-size:20px;color:#61b7ad">S</span></div><div class="sub2">uint32 · ms → s · 0.001 s 分辨率</div><span class="addr">0x0102 / 0x0103 · 高字在前</span></div>' +
        '<div class="sc-state-title">SC 主状态机<span class="chip sm amber" style="height:20px">当前：供料 0x0101 = 5</span><span class="addr">八段状态灯 · 0→7</span></div>' +
        '<div class="sc-states">' + states.map((s, i) => '<div class="sc-state ' + (i === 5 ? 'current' : (i < 5 ? 'done' : '')) + '">' + (i < 5 ? '✓ ' : '') + s + '</div>').join('') + '</div>' +
        '<div class="sc-statusrow"><span>输出镜像 0x0128</span><span class="bits">' + bits.map((b, i) => '<span class="outbit ' + ([0, 3, 4, 5].includes(i) ? 'on' : (i === 7 ? 'alarm' : '')) + '" title="' + b + '">' + b + '</span>').join('') + '</span></div>' +
      '</div>' +
      '<div class="sc-kpid">' +
        '<div class="kpi"><div class="k">当前工作模式 <span class="addr">0x0100</span></div><div class="v small">定量模式</div><div class="more">0 定量供料 · 1 称重反馈</div></div>' +
        '<div class="kpi"><div class="k">配方号 <span class="addr">0x002B</span></div><div class="v teal">07<small>/ 20</small></div><div class="more">高梁燕麦 100 g · 已保存</div></div>' +
        '<div class="kpi"><div class="k">目标重量 <span class="addr">0x0000</span></div><div class="v">100.0<small>g</small></div><div class="more">0.1 g / LSB</div></div>' +
        '<div class="kpi"><div class="k">累计包数 <span class="addr">0x0029/2A</span></div><div class="v amber">' + sc.batch.toLocaleString('en-US') + '<small>包</small></div><div class="more">uint32 · 高字在前</div></div>' +
        '<div class="kpi"><div class="k">当前供料段 <span class="addr">0x0104</span></div><div class="v small teal">慢速加料</div><div class="more">段值 3 · 目标脉冲 12,000</div></div>' +
        '<div class="kpi"><div class="k">当前脉冲频率 <span class="addr">0x0105</span></div><div class="v">2,184<small>Hz</small></div><div class="more">剩余 <b style="color:#ffd67e;font-family:var(--num)">1,632</b> 脉冲</div></div>' +
      '</div>' +
      '<div class="sc-actions"><div class="row1">' +
        '<button class="btn primary" onclick="scAction(\'start\')">' + ICON.play + '启动</button>' +
        '<button class="btn ghost" onclick="scAction(\'stop\')">' + ICON.stop + '停止</button>' +
        '<button class="btn estop" onclick="scAction(\'estop\')">' + ICON.stopOct + '急停</button>' +
        '<button class="btn outline-amber" onclick="scAction(\'clear\')">' + ICON.trash + '清料</button>' +
        '<button class="btn ' + (sc.supply ? 'teal' : 'outline-green') + '" onclick="scAction(\'supply\')">' + ICON.drop + '供料</button>' +
        '<button class="btn ' + (sc.stirring ? 'teal' : 'outline-green') + '" onclick="scAction(\'stir\')">' + ICON.stir + '搅拌</button>' +
        '<button class="btn cyan" onclick="scAction(\'settings\')">' + ICON.gear + '设定</button>' +
        '<button class="btn ghost" onclick="scAction(\'zero\')">' + ICON.reset + '清零</button>' +
        '<button class="btn outline-blue" onclick="scAction(\'zeroCount\')">累计清零</button>' +
      '</div><div class="row2"><span>运行状态：<b>' + (sc.running ? '供料中 · 周期计时运行' : (sc.estop ? '急停锁定 · 等待复位' : '已停止')) + '</b></span><span>检修提示：标定前请清空秤斗，运行中禁止写入参数</span><span class="bitline"><span class="lamp ' + (sc.running ? 'green' : 'off') + '"></span>运行 <span class="lamp ' + (sc.supply ? 'green' : 'off') + '"></span>供料 <span class="lamp ' + (sc.stirring ? 'green' : 'off') + '"></span>搅拌</span></div></div>' +
      '</div>';
  }

  // ------------------------------------------------------------ S01
  const S01_SETS = [
    { name: '脉冲与频率', icon: '⌁', cols: [
      [{ n: '工作模式', a: '0x0100', v: '定量模式', mode: true }, { n: '快加频率', a: '0x0108', v: '5000', u: 'Hz' }, { n: '中加频率', a: '0x0109', v: '4000', u: 'Hz', mod: true }, { n: '慢加频率', a: '0x010A', v: '2000', u: 'Hz' }, { n: '目标脉冲数', a: '0x010B / 0x010C', v: '12000', u: 'p' }, { n: '加料前延时', a: '0x010D / 0x010E', v: '500', u: 'ms' }],
      [{ n: '间隔包数', a: '0x010F', v: '2', u: '包' }, { n: '每圈脉冲数', a: '0x0126', v: '400', u: 'p/r' }, { n: '供料使能', a: '0x012D', v: '允许', mode: true }, { n: '参数锁定', a: '0x012E', v: '未锁定', mode: true }, { n: '空包 / 预留', a: '需与固件确认', v: '—', disabled: true }, { n: '运行中禁止写入', a: '状态保护 0x0021 bit0', v: '已启用', mode: true, ok: true }]
    ]},
    { name: '重量修正', icon: '±', cols: [
      [{ n: '修正开关', a: '0x0110', v: '开启', mode: true, ok: true }, { n: '修正上限', a: '0x0111', v: '0.5', u: 'g' }, { n: '修正下限', a: '0x0112', v: '-0.5', u: 'g' }, { n: '修正策略', a: '0x0113', v: '3 · 加权', mode: true }, { n: '累计修正量', a: '0x012B', v: '+0.2', u: 'g' }, { n: '修正次数', a: '0x012C', v: '26', u: '次' }],
      [{ n: '最近重量', a: '0x0129', v: '100.1', u: 'g' }, { n: '上次偏差', a: '0x012A', v: '+0.1', u: 'g' }, { n: '目标重量', a: '0x0000', v: '100.0', u: 'g' }, { n: '上偏差', a: '0x0001', v: '0.3', u: 'g' }, { n: '下偏差', a: '0x0002', v: '0.2', u: 'g' }, { n: '修正方向', a: '按策略自动', v: '正修正', mode: true, ok: true }]
    ]},
    { name: '时序与夹袋', icon: '◷', cols: [
      [{ n: '夹袋延时', a: '0x0114 / 0x0115', v: '200', u: 'ms' }, { n: '松袋延时', a: '0x0116 / 0x0117', v: '180', u: 'ms' }, { n: '松袋开关', a: '0x0118', v: '开启', mode: true, ok: true }, { n: '出瓶关延时', a: '0x0119 / 0x011A', v: '300', u: 'ms' }, { n: '允许卸料时间', a: '0x011B / 0x011C', v: '1200', u: 'ms' }, { n: '定值前延时', a: '0x011E / 0x011F', v: '150', u: 'ms' }],
      [{ n: '清零间隔', a: '0x011D', v: '30', u: 's' }, { n: '到量稳定延时', a: '0x0009', v: '0.2', u: 's' }, { n: '开门时间', a: '0x0008', v: '120', u: 'ms' }, { n: '关门稳定延时', a: '0x0009', v: '0.2', u: 's' }, { n: '步进点动', a: '0x000C', v: '--', u: 'p', disabled: true }, { n: '出瓶信号源', a: '0x0118 松袋', v: '联动', mode: true, ok: true }]
    ]},
    { name: '搅拌与自动供料', icon: '≋', cols: [
      [{ n: '搅拌模式', a: '0x0120', v: '间歇搅拌', mode: true }, { n: '搅拌周期', a: '0x0121 / 0x0122', v: '800', u: 'ms' }, { n: '搅拌运行时间', a: '0x0123 / 0x0124', v: '300', u: 'ms' }, { n: '搅拌占空比', a: '0x0125', v: '375', u: '‰' }, { n: '自动供料', a: '0x0127', v: '开启', mode: true, ok: true }, { n: '供料锁定', a: '0x012E bit1', v: '未锁定', mode: true }],
      [{ n: '供料使能', a: '0x012D bit0', v: '允许', mode: true, ok: true }, { n: '当前供料段', a: '0x0104', v: '3', mode: true }, { n: '当前脉冲频率', a: '0x0105', v: '2184', u: 'Hz' }, { n: '剩余脉冲数', a: '0x0106 / 0x0107', v: '1632', u: 'p' }, { n: '输出镜像', a: '0x0128', v: '0x003B', mode: true }, { n: '预留', a: '需与固件确认', v: '—', disabled: true }]
    ]}
  ];
  function s01Tab(i) { state.s01tab = i; render(); }
  function saveS01(kind) {
    if (kind === 'save') { confirmModal({ title: '保存螺旋参数？', text: '将向 <b>0x0048</b> 写入 1，保存参数与当前配方到非易失存储。', info: '当前显示「慢加频率、中加频率」等示意修改项。保存期间请勿断电。', confirm: '保存参数', onOk: () => toast('示意：0x0048 已发送，等待握手结果码 0') }); }
    else if (kind === 'apply') { toast('示意：0x004E 保存当前到配方 07 并应用'); }
    else if (kind === 'load') { confirmModal({ title: '读取当前参数到编辑区？', text: '将执行 <b>0x004F</b>，从设备读取当前生效参数到输入区。', info: '未保存的本地修改将被覆盖，是否继续？', confirm: '读取当前值', onOk: () => toast('示意：0x004F 读入完成，当前值与设备同步') }); }
  }
  function S01() {
    const set = S01_SETS[state.s01tab];
    const colHtml = (col) => col.map(r => {
      const fieldCls = r.disabled ? 'field disabled' : (r.mod ? 'field modified' : (r.mode ? 'field teal' : 'field'));
      return '<div class="param-row"><span class="lbl"><span class="zh">' + r.n + '</span><span class="addr">' + r.a + '</span></span>' +
        '<span class="' + fieldCls + '" ' + (r.disabled ? '' : 'onclick="toast(\'示意：点击数值可弹出数字键盘编辑 ' + r.n + '\')"') + '>' + r.v + (r.u ? '<span class="unit">' + r.u + '</span>' : '') + '</span>' +
        '<span class="unit">' + (r.mode ? (r.ok ? '<span style="color:#7fe8b4">只读</span>' : '<span style="color:#62d9e6">枚举</span>') : (r.disabled ? '灰显' : '<span style="color:#6bcad9">可编辑</span>')) + '</span></div>';
    }).join('');
    return '<div class="hmi">' + topbar({ mode: 'SC', time: '14:25:44', user: '工程师' }) +
      '<div class="param-tabs"><button class="ptab" onclick="go(\'S00\')">‹ 返回主操作</button><div style="width:1px;height:18px;background:#2b4b5f;margin:0 4px"></div>' +
        S01_SETS.map((s, i) => '<button class="ptab ' + (i === state.s01tab ? 'active' : '') + '" onclick="s01Tab(' + i + ')">' + s.name + '</button>').join('') +
        '<div class="param-right-meta"><span class="dot amber"></span>参数修改区 · <span style="color:#ffdd8a">未保存</span></div></div>' +
      '<div class="param-wrap">' +
        '<div class="panel param-panel left"><div class="panel-h"><span class="bar" style="background:#fb923c;box-shadow:0 0 8px rgba(251,146,60,.32)"></span>' + set.name + '<small>组 A · 示意值</small></div>' + colHtml(set.cols[0]) + '</div>' +
        '<div class="panel param-panel right"><div class="panel-h"><span class="bar"></span>相关寄存器与只读状态<small>高字在前 · 单位已标注</small></div>' + colHtml(set.cols[1]) + '</div>' +
      '</div>' +
      '<div class="param-foot"><span class="note"><span class="warn-icon" style="width:15px;height:15px;border-radius:50%;display:inline-grid;place-items:center;background:rgba(245,158,11,.16);border:1px solid rgba(251,191,36,.45);color:#fcd34d;font-family:var(--num);font-weight:700">!</span>仅停机 / 就绪时可写入 · 0x0021 bit0 运行中禁止参数变更</span>' +
        '<button class="btn outline-blue" onclick="saveS01(\'load\')">读取当前</button>' +
        '<button class="btn outline-amber" onclick="confirmModal({title:\'恢复螺旋默认参数？\',danger:true,text:\'将向 0x0049 写入 1，恢复参数区默认值，当前配方与标定请提前备份。\',confirm:\'恢复默认\',onOk:()=>toast(\'示意：0x0049 已发送\')})">恢复默认</button>' +
        '<button class="btn cyan" onclick="saveS01(\'apply\')">保存并应用</button>' +
        '<button class="btn primary" onclick="saveS01(\'save\')">' + ICON.save + '保存参数</button>' +
      '</div>' +
      '</div>';
  }

  // ------------------------------------------------------------ S02
  function recDetails() {
    const sel = state.recSel;
    if (sel !== 7) {
      return '<div class="rd-head"><span class="rt">配方 ' + String(sel + 1).padStart(2, '0') + '</span><span class="chip gray">空槽位</span><div class="grow"></div><span class="chip sm">0x' + (0x0200 + sel * 40).toString(16).toUpperCase().padStart(4, '0') + ' 起 40 字</span></div>' +
        '<div style="height:186px;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:8px;color:#6f8da0;font-size:12px;text-align:center"><div style="width:46px;height:46px;border-radius:12px;border:1px dashed #35647a;display:grid;place-items:center;font-size:24px;color:#4c829b">＋</div><div>该配方槽位尚未保存</div><div style="font-size:10.5px;color:#577589">可从当前运行参数「保存当前到配方」或读入一个已有配方</div></div>' +
        '<div class="rd-actions"><button class="btn cyan" onclick="toast(\'示意：0x004E 将当前参数保存到槽位 ' + (sel + 1) + '\')">保存当前到配方</button><button class="btn outline-blue" onclick="toast(\'示意：0x004F 读入空槽位保留默认值\')">读入当前</button></div>';
    }
    const rows = [['目标重量', '100.0 g', 1], ['工作模式', '定量供料', 1], ['快加频率', '5,000 Hz', 0], ['中加频率', '4,000 Hz', 0], ['慢加频率', '2,000 Hz', 0], ['目标脉冲数', '12,000 p', 1], ['加料前延时', '500 ms', 0], ['修正开关', '开启', 1], ['上偏差', '0.5 g', 0], ['下偏差', '-0.5 g', 0], ['夹袋延时', '200 ms', 0], ['松袋延时', '180 ms', 0], ['自动供料', '开启', 1], ['搅拌模式', '间歇', 1]];
    return '<div class="rd-head"><span class="rt">配方 07 · 示例</span><span class="chip teal">已保存</span><div class="grow"></div><span class="chip sm">0x0308 起 · 40 字</span></div>' +
      '<div class="rd-grid">' + rows.map(r => '<div class="rd-row"><span>' + r[0] + '</span><b class="' + (r[2] ? 'teal' : '') + '">' + r[1] + '</b></div>').join('') + '</div>' +
      '<div class="rd-actions"><button class="btn ghost" onclick="toast(\'示意：0x004F 读入当前 → 配方 07\')">读入当前</button><button class="btn outline-blue" onclick="toast(\'示意：0x004C 校验通过 · CRC16 OK\')">校验配方</button><button class="btn outline-amber" onclick="toast(\'示意：0x004E 保存当前到配方 07\')">保存当前</button><button class="btn primary" onclick="confirmModal({title:\'应用配方 07？\',danger:true,text:\'将切换到 <b>配方 07 · 高梁燕麦示例</b>，目标重量 100.0 g，定量模式，快/中/慢 5000/4000/2000 Hz。\',info:\'应用配方会立即影响下一次供料。请确认设备处于停止或就绪状态且料斗物料匹配。\',confirm:\'应用配方\',onOk:()=>{toast(\'示意：0x004D 已发送，正在应用配方 07\');go(\'S00\')}})\">应用配方</button></div>';
  }
  function pickRecipe(i) { state.recSel = i; render(); }
  function S02() {
    const cells = Array.from({ length: 20 }, (_, i) => {
      const used = i === 7;
      const cls = i === state.recSel ? 'active' : (used ? 'used' : 'empty');
      return '<div class="recipe-cell ' + cls + '" onclick="pickRecipe(' + i + ')"><span>' + String(i + 1).padStart(2, '0') + '</span><small>' + (used ? '已用' : '空') + '</small></div>';
    }).join('');
    return '<div class="hmi">' + topbar({ mode: 'SC', time: '14:29:18', user: '工程师' }) +
      '<div class="screen-title"><span class="ribbon" style="background:#fb923c"></span><span class="t">配方管理</span><span class="hint">螺旋工艺 · 20 组配方 · 每组 40 字</span><div class="grow"></div><span class="chip amber">当前应用：07</span></div>' +
      '<div class="panel recipe-list-panel"><div class="recipe-list"><div class="panel-h"><span class="bar"></span>配方索引<small>1–20 · 写 0x0077</small></div></div><div class="recipe-grid">' + cells + '</div><div class="recipe-summary"><span><i class="dot cyan" style="width:6px;height:6px;margin-right:3px"></i>已用 1</span><span><i class="dot gray" style="width:6px;height:6px;margin-right:3px"></i>空 19</span></div>' +
        '<div style="margin:12px 12px 0;padding:9px 10px;border-radius:8px;border:1px solid #294a5f;background:#091925;font-size:10.5px;color:#83a2b5;line-height:1.7"><div style="color:#b8d5e5;font-size:11px;margin-bottom:3px">配方区地址</div>配方 1：<span class="addr">0x0200 ~ 0x0227</span><br>公式：<span class="addr">0x0200 + (n−1) × 40</span><br>0x00=0xA55A · 0x01=版本 0x0100</div>' +
      '</div>' +
      '<div class="panel recipe-detail">' + recDetails() + '</div>' +
      '<div class="cal-foot" style="left:300px;top:429px;height:44px"><span class="note">配方参数写入为 16 位寄存器；32 位量按高字在前</span><button class="btn ghost" onclick="go(\'S01\')">' + ICON.gear + ' 参数设定</button><button class="btn cyan" onclick="go(\'S00\')">返回主操作 ›</button></div>' +
      '</div>';
  }

  // ------------------------------------------------------------ P02
  function P02() {
    const alarms = [
      ['14:19:03', 'red', '!', '称重 ADC 异常', '03 号头 · 原始码持续饱和 · 已停机', '未确认'],
      ['14:18:47', 'amber', '▲', '补料振动超时', '05 号头 · 上次补料 > 设定时长', '已确认'],
      ['14:18:12', 'amber', '▲', '通讯超时被拒绝', '写 0x0040 返回结果码 1 · 运行中禁止', '已确认'],
      ['14:15:30', 'amber', 'i', '参数已修改未保存', '主振/清料设置待写 Flash · 0x0021 bit4=1', '已确认']
    ];
    return '<div class="hmi">' + topbar({ time: '14:31:26', user: '工程师' }) +
      '<div class="screen-title"><span class="ribbon" style="background:#ef4444;box-shadow:0 0 10px rgba(239,68,68,.45)"></span><span class="t">报警与通信诊断</span><span class="hint">故障分级 · 事件记录（示意）</span><div class="grow"></div><span class="chip red"><span class="dot red"></span>1 条未确认故障</span></div>' +
      '<div class="panel alarm-list"><div class="panel-h"><span class="bar" style="background:#ef4444"></span>当前报警<small>最近 4 条 · 时间倒序</small></div>' +
        alarms.map((a, i) => '<div class="alarm-row"><div class="alarm-time">' + a[0] + '<br>#' + (1286 - i) + '</div><div class="alarm-icon ' + a[1] + '">' + a[2] + '</div><div class="alarm-main"><div class="t">' + a[3] + '</div><div class="d">' + a[4] + '</div></div><span class="chip sm ' + (a[5] === '未确认' ? 'red' : 'gray') + '">' + a[5] + '</span></div>').join('') +
      '</div>' +
      '<div class="panel alarm-side"><div class="panel-h"><span class="bar"></span>通信与联动<small>只读诊断</small></div>' +
        '<div class="tele-row"><span>串口 COM1</span><b class="ok">RS-232 · 正常</b></div>' +
        '<div class="tele-row"><span>波特率 / 格式</span><b>115200 · 8N1</b></div>' +
        '<div class="tele-row"><span>应用协议版本 0x0075</span><b>0x0200</b></div>' +
        '<div class="tele-row"><span>固件 / 构建</span><b>0x0103 / 0x0003</b></div>' +
        '<div class="tele-row"><span>最近命令 0x0070</span><b>0x0040 启动</b></div>' +
        '<div class="tele-row"><span>结果码 0x0071</span><b class="warn">1 · 运行禁止</b></div>' +
        '<div class="tele-row"><span>成功序号 0x0072</span><b>0x002A</b></div>' +
      '</div>' +
      '<div class="alarm-foot"><button class="btn ghost" onclick="go(\'P01\')">' + ICON.back + ' 模式选择</button><button class="btn outline-blue" onclick="confirmModal({title:\'确认当前报警？\',text:\'将向 <b>0x0043</b> 写入 1，复位并清除已解除的报警。\',info:\'复位前请先排除故障源；若 ADC 异常仍存在，报警将在下一次扫描后再次置位。\',confirm:\'确认并复位\',onOk:()=>toast(\'示意：0x0043 已发送，报警确认\')})\">确认 / 复位报警</button><button class="btn ghost" onclick="toast(\'示意：打开报警历史（最近 200 条，掉电保持）\')">报警历史</button><button class="btn outline-amber" onclick="go(\'P03\')">' + ICON.edit + ' 重量标定</button></div>' +
      '</div>';
  }

  // ------------------------------------------------------------ P03
  function calAction(kind) {
    if (kind === 'zero') confirmModal({ title: '确认零点校准？', danger: true, text: '将向 <b>0x004A</b> 写入 1（或 <b>0x0044</b> 去皮），把当前重量作为新的零点。', info: '请确保秤斗完全清空、无气流和振动干扰，并等待重量读数稳定。', confirm: '执行零点校准', onOk: () => { state.calStep = 3; toast('示意：零点命令已发送，请等待 0x0026 bit7 清零'); } });
    else if (kind === 'weight') confirmModal({ title: '确认砝码标定？', danger: true, text: '按输入重量 <b>100.0 g</b> 写入 <b>0x000D = 1000</b>，随后向 <b>0x004B</b> 写入 1 执行砝码校准。', info: '请确认秤斗内已放置标准砝码且数值输入与砝码实际质量一致（0.1 g / LSB）。', confirm: '执行砝码校准', onOk: () => { state.calStep = 3; toast('示意：砝码命令已发送，正在等待校准完成'); } });
    else if (kind === 'save') confirmModal({ title: '保存标定参数？', danger: true, text: '将执行标定保存（写 Flash），保存成功后请断电重启验证零点保留。', info: '标定期间请勿断电。完成后应满足：空秤示值 0.0 ± 0.5 g；100 g 砝码误差 ≤ ±0.2 g。', confirm: '保存并验证', onOk: () => { state.calStep = 4; toast('示意：标定完成，重启后复验'); } });
  }
  function P03() {
    const step = state.calStep;
    const steps = ['清空秤斗', '零点校准', '砝码校准', '完成验证'];
    return '<div class="hmi">' + topbar({ time: '14:36:08', user: '重量标定权限' }) +
      '<div class="cal-steps">' + steps.map((s, i) => '<div class="cal-step ' + (i + 1 === step ? 'active' : (i + 1 < step ? 'done' : '')) + '"><span class="n">' + (i + 1 < step ? '✓' : (i + 1)) + '</span>' + s + '</div>').join('') + '</div>' +
      '<div class="panel cal-main"><div class="panel-h"><span class="bar"></span>实时重量<small>32 位 int32 · 0x0027/0x0028 · 0.01 g</small></div>' +
        '<div class="cal-weight"><div class="cap"><span class="dot cyan"></span>毛重读数 · 8 点滑动平均</div><div class="digits">0.00<small>g</small></div><div class="sub"><span>支持负值 · 零点向下偏移时显示 −</span><span>稳定 <b style="color:#86efac">● 稳定</b></span></div></div>' +
        '<div class="cal-inputcard"><div class="cap"><span style="color:#fbbf24">✎</span>校准砝码重量 · 可编辑</div><div class="num-input">100.0<small>g</small></div><div class="tip">输入单位 0.1 g → 100 g 写入 1000</div></div>' +
        '<div class="cal-bits"><span class="chip teal"><span class="dot green"></span>通信正常 <b style="font-family:var(--num)">0x0021 bit14</b></span><span class="chip"><span class="dot green"></span>稳定 bit8</span><span class="chip"><span class="dot cyan"></span>零点 bit9</span><span class="chip"><span class="dot green"></span>已标定 0x002C</span><span class="chip gray"><span class="dot gray"></span>校准忙 bit7 = 0</span></div>' +
        '<div class="cal-status-row"><span>校准状态 <b>0x002C</b> <span class="green">已标定 / 有效</span></span><span class="sepv"></span><span>砝码量 <b>100.0 g</b> → <b>0x000D</b></span><span class="grow"></span><span class="chip sm amber">写后需验证</span></div>' +
      '</div>' +
      '<div class="panel cal-side"><div class="panel-h"><span class="bar" style="background:#fbbf24"></span>标定须知<small>操作前必读</small></div>' +
        '<div class="warnbox"><span class="wi">!</span><div>仅允许在<b style="color:#ffe3a0">停机、无报警、无保存请求</b>时标定。运行中禁止零点/砝码写入。</div></div>' +
        '<div class="minihead"><span class="dot cyan"></span>六步两点标定 · 01 零点</div><ol>' +
          '<li><i>1</i><span>清空秤斗，等待稳定 ≥ 3 s。</span></li><li><i>2</i><span>按「去皮 / 清零」→ 当前重量归零。</span></li><li><i>3</i><span>放标准砝码 → 输入实际质量（100 g 填 1000）。</span></li><li><i>4</i><span>按「砝码标定」→ 示值应约等于砝码值。</span></li><li><i>5</i><span>取走砝码回零 → 保存并断电重启复验。</span></li>' +
        '</ol>' +
        '<div style="margin-top:5px;border-top:1px solid rgba(47,80,101,.6);padding-top:5px;font-size:10px;color:#7d9cae;display:flex;justify-content:space-between"><span>验收：空秤 0.0 ± 0.5 g</span><span>100 g 误差 ≤ ±0.2 g</span></div>' +
      '</div>' +
      '<div class="cal-foot"><span class="note">当前步骤 ' + step + ' / 4 · 写 Flash 与标定命令均需二次确认</span><button class="btn ghost" onclick="go(\'P01\')">' + ICON.back + ' 返回</button><button class="btn outline-blue" onclick="calAction(\'zero\')">' + ICON.reset + ' 去皮 / 清零</button><button class="btn outline-amber" onclick="calAction(\'weight\')">砝码标定 0x004B</button><button class="btn primary" onclick="calAction(\'save\')">' + ICON.save + ' 保存标定</button></div>' +
      '</div>';
  }

  const RENDER = { P00, P01, P02, P03, M00, M01, M02, S00, S01, S02 };
  const params = new URLSearchParams(location.search);
  const isExport = params.has('export') || params.get('mode') === 'export';
  const requested = params.get('screen') || (location.hash.match(/screen=([A-Z0-9]+)/) || [])[1];

  function render() {
    const root = document.getElementById('stage');
    if (!root) return;
    root.innerHTML = (RENDER[state.current] || P00)() + (state.modal ? modalHtml() : '');
    updateChrome();
  }
  function updateChrome() {
    if (isExport) return;
    const m = screenMeta(state.current);
    const el = id => document.getElementById(id);
    el('stageCode').textContent = m.id; el('stageTitle').textContent = m.title; el('stageSub').textContent = m.sub; el('screenDesc').innerHTML = m.desc;
    document.querySelectorAll('.nav-item').forEach(n => n.classList.toggle('active', n.dataset.id === state.current));
    document.body.dataset.screen = state.current;
  }
  function buildNav(filter) {
    const q = (filter || '').trim().toLowerCase();
    const host = document.getElementById('sidenav');
    if (!host) return;
    host.innerHTML = '<input class="search" placeholder="⌕  搜索页面 / 屏幕编号" aria-label="搜索页面" value="' + (filter || '').replace(/"/g, '&quot;') + '">' +
      NAV_GROUPS.map(g => {
        const items = g.ids.map(id => screenMeta(id)).filter(m => !q || (m.id + ' ' + m.title + ' ' + m.sub).toLowerCase().includes(q));
        return items.length ? '<div class="nav-group"><div class="nav-group-title">' + g.icon + ' &nbsp;' + g.name + '</div>' + items.map(m => '<button class="nav-item ' + (m.id === state.current ? 'active' : '') + '" data-id="' + m.id + '" onclick="go(\'' + m.id + '\')"><span class="code">' + m.id + '</span>' + m.title + '</button>').join('') + '</div>' : '';
      }).join('') + '<div style="padding:9px;color:#526d7f;font-size:10.5px;line-height:1.7;border-top:1px solid #183043;margin-top:7px">离线设计原型 v1.0<br>仅评审视觉与交互，数值为示意。<br>不连接 PLC，不读写 EBPro 工程。</div>';
    const inp = host.querySelector('.search');
    if (inp) inp.addEventListener('input', e => { buildNav(e.target.value); const n = document.querySelector('.search'); if (n) { n.focus(); n.setSelectionRange(n.value.length, n.value.length); } });
  }
  function fitStage() {
    if (isExport) return;
    const shell = document.getElementById('stageShell');
    const w = shell.clientWidth - 20; // bezel padding
    const scale = Math.min(1, w / 800);
    const stage = document.getElementById('stage');
    stage.style.transform = 'scale(' + scale + ')';
    stage.style.transformOrigin = 'top left';
    document.getElementById('stageShell').style.height = (480 * scale + 20) + 'px';
    document.getElementById('stageShell').style.width = (800 * scale + 20) + 'px';
  }
  let autoTimer = null;
  function toggleAuto() {
    const btn = document.getElementById('autoBtn');
    if (autoTimer) { clearInterval(autoTimer); autoTimer = null; if (btn) btn.textContent = '自动巡播：关'; return; }
    if (btn) btn.textContent = '自动巡播：开';
    autoTimer = setInterval(() => { const i = SCREENS.findIndex(s => s.id === state.current); go(SCREENS[(i + 1) % SCREENS.length].id); }, 2600);
  }

  window.go = go; window.closeModal = closeModal; window.okModal = okModal; window.toggleAuto = toggleAuto;
  window.render = render; window.selectHead = selectHead; window.cycleRecipe = cycleRecipe; window.cycleDischarge = cycleDischarge;
  window.mhCommand = mhCommand; window.adj = adj; window.mhSave = mhSave; window.scAction = scAction; window.scCommand = scCommand;
  window.s01Tab = s01Tab; window.saveS01 = saveS01; window.pickRecipe = pickRecipe; window.calAction = calAction; window.toast = toast;

  if (isExport) document.body.classList.add('export');
  if (requested && RENDER[requested]) state.current = requested;
  if (params.get('recSel')) state.recSel = Math.max(0, Math.min(19, +params.get('recSel')));
  if (params.get('head')) state.head = Math.max(0, Math.min(7, +params.get('head')));
  if (params.get('modal') && state.current === 'M00') { state.modal = { title: '确认立即急停？', danger: true, text: '将向 <b>0x0042</b> 写入 <b>1</b>，立即停止供料与振动，并锁定执行器输出。', info: '这是最高优先级命令。执行后请检查现场，确认安全后使用 <b>复位 0x0043</b> 清除报警状态。', confirm: '立即急停', cancel: '取消', onOk: null }; }
  buildNav('');
  render();
  if (params.has('boxes')) {
    const stage = document.getElementById('stage');
    const sr = stage.getBoundingClientRect();
    const cleanColor = s => s.replace(/\s+/g, '');
    const out = { screen: state.current, shapes: [], texts: [], clicks: [] };
    for (const el of stage.querySelectorAll('*')) {
      if (el.closest('svg')) continue;
      const r = el.getBoundingClientRect(), cs = getComputedStyle(el);
      if (r.width < 0.5 || r.height < 0.5 || cs.visibility === 'hidden' || +cs.opacity === 0) continue;
      const rect = { x: +(r.left - sr.left).toFixed(2), y: +(r.top - sr.top).toFixed(2), w: +r.width.toFixed(2), h: +r.height.toFixed(2) };
      const bg = cs.backgroundColor, bi = cs.backgroundImage;
      const bgVisible = (bg && bg !== 'transparent' && !bg.endsWith(', 0)') && bg !== 'rgba(0, 0, 0, 0)') || (bi && bi !== 'none');
      const widths = [cs.borderTopWidth, cs.borderRightWidth, cs.borderBottomWidth, cs.borderLeftWidth].map(parseFloat);
      const colors = [cs.borderTopColor, cs.borderRightColor, cs.borderBottomColor, cs.borderLeftColor];
      const bordered = widths.some(w => w > 0) && colors.some(c => c !== 'rgba(0, 0, 0, 0)' && c !== 'transparent');
      if (bgVisible || bordered) out.shapes.push({ ...rect, tag: el.tagName, cls: el.className && el.className.baseVal !== undefined ? '' : String(el.className || ''), bg, bgImage: bi, bgVisible, borderWidths: widths, borderColors: colors, radius: cs.borderTopLeftRadius, opacity: cs.opacity });
    }
    // Clickable hit boxes for the native EBPro touch layer.  Only the
    // prototype's real controls are exported, never the decorative SVG art.
    for (const el of stage.querySelectorAll('[onclick]')) {
      const r = el.getBoundingClientRect(), cs = getComputedStyle(el);
      if (r.width < 1 || r.height < 1 || cs.visibility === 'hidden' || +cs.opacity === 0) continue;
      const action = el.getAttribute('onclick') || '';
      const nav = action.match(/^\s*go\(['"]([A-Z0-9]+)['"]\)\s*;?\s*$/);
      out.clicks.push({ x: +(r.left - sr.left).toFixed(2), y: +(r.top - sr.top).toFixed(2), w: +r.width.toFixed(2), h: +r.height.toFixed(2),
        action, target: nav ? nav[1] : null, tag: el.tagName, cls: String(el.className || ''),
        text: (el.innerText || '').replace(/\s+/g, ' ').trim().slice(0, 60) });
    }
    const walker = document.createTreeWalker(stage, NodeFilter.SHOW_TEXT);
    let node;
    while ((node = walker.nextNode())) {
      const txt = (node.nodeValue || '').replace(/\s+/g, ' ').trim();
      if (!txt || node.parentElement.closest('svg')) continue;
      const range = document.createRange();
      range.selectNodeContents(node);
      const cs = getComputedStyle(node.parentElement);
      if (cs.visibility === 'hidden' || +cs.opacity === 0) continue;
      const rects = Array.from(range.getClientRects()).filter(r => r.width >= 0.5 && r.height >= 0.5);
      if (!rects.length) continue;
      if (rects.length === 1) {
        const r = rects[0];
        out.texts.push({ text: txt, x: +(r.left - sr.left).toFixed(2), y: +(r.top - sr.top).toFixed(2), w: +r.width.toFixed(2), h: +r.height.toFixed(2), color: cs.color, fontSize: cs.fontSize, fontWeight: cs.fontWeight, fontFamily: cs.fontFamily, letterSpacing: cs.letterSpacing, tag: node.parentElement.tagName, cls: String(node.parentElement.className || '') });
      } else {
        // A wrapped paragraph returns one client rect per line. Split its characters into
        // line fragments, rather than drawing the entire paragraph once for every line.
        const raw = node.nodeValue || '';
        const lines = new Map();
        for (let i = 0; i < raw.length; i++) {
          const ch = raw[i];
          const cr = document.createRange();
          cr.setStart(node, i); cr.setEnd(node, i + 1);
          const rr = cr.getBoundingClientRect();
          if (rr.width < 0.05 && rr.height < 0.5) { if (lines.size) lines.get([...lines.keys()].pop()).text += ch; continue; }
          const key = Math.round(rr.top - sr.top);
          if (!lines.has(key)) lines.set(key, { text: '', x: rr.left, right: rr.right, y: rr.top, h: rr.height });
          const g = lines.get(key); g.text += ch; g.x = Math.min(g.x, rr.left); g.right = Math.max(g.right, rr.right);
        }
        for (const g of lines.values()) {
          const ftxt = g.text.replace(/\s+/g, ' ').trim();
          if (!ftxt) continue;
          out.texts.push({ text: ftxt, x: +(g.x - sr.left).toFixed(2), y: +(g.y - sr.top).toFixed(2), w: +(g.right - g.x - 1).toFixed(2), h: +g.h.toFixed(2), color: cs.color, fontSize: cs.fontSize, fontWeight: cs.fontWeight, fontFamily: cs.fontFamily, letterSpacing: cs.letterSpacing, tag: node.parentElement.tagName, cls: String(node.parentElement.className || '') });
        }
      }
    }
    const pre = document.createElement('pre');
    pre.id = 'layoutData';
    pre.style.display = 'none';
    pre.textContent = JSON.stringify(out).replace(/</g, '\\u003c');
    document.body.appendChild(pre);
  }
  fitStage();
  window.addEventListener('resize', fitStage);
  window.addEventListener('hashchange', () => { const m = location.hash.match(/screen=([A-Z0-9]+)/); if (m && m[1] !== state.current) { state.current = m[1]; state.modal = null; render(); } });
  window.addEventListener('keydown', e => {
    if (e.key === 'Escape' && state.modal) { closeModal(); return; }
    if (e.key === 'ArrowRight' || e.key === 'ArrowLeft') { const i = SCREENS.findIndex(s => s.id === state.current); const n = (i + (e.key === 'ArrowRight' ? 1 : -1) + SCREENS.length) % SCREENS.length; go(SCREENS[n].id); }
  });
})();
