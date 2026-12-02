"""Self-contained HTML5 Studio frontend for Sticky Pi Web Portal (matches device Web Studio)."""

STUDIO_HTML = r"""<!doctype html>
<html lang="zh-Hant">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>reTerminal Sticky Studio</title>
<style>
  :root{--bg:#f4f4f1;--card:#fff;--ink:#161616;--muted:#666;--line:#d8d8d2;--acc:#111}
  *{box-sizing:border-box} body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.5 -apple-system,BlinkMacSystemFont,"Noto Sans TC",sans-serif}
  header{background:#111;color:#fff;padding:14px 20px;display:flex;flex-wrap:wrap;gap:10px;align-items:center;justify-content:space-between}
  header h1{margin:0;font-size:18px;letter-spacing:.3px}
  .wrap{max-width:980px;margin:18px auto;padding:0 14px;display:grid;gap:16px}
  .tabs{display:flex;gap:8px;flex-wrap:wrap}
  .tab{border:1px solid #444;background:transparent;color:#eee;padding:6px 12px;border-radius:999px;cursor:pointer;font-size:13px}
  .tab.active{background:#fff;color:#111;border-color:#fff;font-weight:600}
  .card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:16px}
  .card h2{margin:0 0 12px;font-size:16px;border-bottom:1px solid var(--line);padding-bottom:8px}
  .row{display:grid;grid-template-columns:160px 1fr;gap:10px;align-items:center;margin:10px 0}
  @media(max-width:640px){.row{grid-template-columns:1fr}}
  select,input[type=text],input[type=number],input[type=password]{width:100%;padding:8px 10px;border:1px solid var(--line);border-radius:8px;background:#fff;font-size:14px}
  button{background:var(--acc);color:#fff;border:0;border-radius:8px;padding:9px 14px;cursor:pointer;font-size:14px}
  button.sec{background:#e9e9e3;color:#111}
  button.danger{background:#a32020}
  .bar{display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin-top:10px}
  .grid2{display:grid;grid-template-columns:1fr 240px;gap:16px;align-items:start}
  @media(max-width:720px){.grid2{grid-template-columns:1fr}}
  .epd{width:240px;height:400px;border:2px solid #111;border-radius:6px;background:#fff;object-fit:contain;display:block}
  .memo{border:1px solid var(--line);border-radius:10px;padding:12px;margin:10px 0;background:#fafaf7}
  .memo-hdr{display:flex;justify-content:space-between;gap:8px;font-weight:600;margin-bottom:6px}
  .meta{color:var(--muted);font-size:12px}
  .status{font-size:13px;color:#2c5e2e;min-height:1.2em}
  .hidden{display:none}
  table{width:100%;border-collapse:collapse;font-size:14px}
  th,td{padding:8px 6px;border-bottom:1px solid var(--line);text-align:left}
  .top-grid{display:grid;grid-template-columns:1fr 252px;gap:14px;align-items:start}
  @media(max-width:740px){.top-grid{grid-template-columns:1fr}}
  .sc-grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:10px;margin:8px 0 16px}
  @media(max-width:540px){.sc-grid{grid-template-columns:1fr}}
  .sc-card{border:2px solid #161817;border-radius:12px;padding:10px 12px;background:#fafaf7;cursor:pointer;transition:background .15s}
  .sc-card:hover{background:#eceeed}
  .sc-code{font-family:ui-monospace,monospace;font-weight:700;font-size:15px}
  .sc-price{font-family:ui-monospace,monospace;font-weight:700;font-size:18px;margin-top:4px}
</style>
</head>
<body>
<header>
  <h1>reTerminal Sticky 控制中心</h1>
  <div class="tabs">
    <button class="tab active" onclick="showTab('prefs',this)">休眠與時鐘</button>
    <button class="tab" onclick="showTab('art',this)">自訂休眠圖片</button>
    <button class="tab" onclick="showTab('memos',this)">AI 語音備忘錄</button>
    <button class="tab" onclick="showTab('stocks',this)">台美股清單</button>
    <button class="tab" onclick="showTab('metrics',this);loadMetrics()">系統監控與電量</button>
    <a class="tab" href="/ui-studio/" style="text-decoration:none;border-color:#777">UI 視覺化編輯器 ↗</a>
    <a class="tab" href="https://buymeacoffee.com/taurus.lhw" target="_blank" rel="noopener noreferrer" style="text-decoration:none;background:#FFDD00;color:#111;border-color:#FFDD00;font-weight:700">☕ 贊助作者</a>
  </div>
</header>

<div class="wrap">
  <div class="top-grid">
    <div class="card" id="authCard">
      <div class="row">
        <label>存取權杖 (Bearer Token)</label>
        <div class="bar" style="margin:0">
          <input id="tok" type="password" placeholder="掃碼 #token=... 自動登入；本機可留空">
          <button onclick="saveTok()">套用並載入</button>
        </div>
      </div>
      <div class="status" id="msg"></div>
      <div class="meta" style="margin-top:6px">提示：網址支援 <code>#token=您的權杖</code> 片段自動登入（不會寫入伺服器存取日誌）。</div>
    </div>
    <div class="card" style="padding:12px;text-align:center">
      <div class="meta" style="font-weight:700;margin-bottom:6px;color:#161817">目前螢幕即時快照 (240×400)</div>
      <canvas id="liveSnapCanvas" width="240" height="400" class="epd" style="margin:0 auto"></canvas>
    </div>
  </div>

  <div class="card pane" id="pane-prefs">
    <h2>深睡「行日曆」與時鐘看板設定</h2>
    <div class="row"><label>深度休眠顯示模式</label>
      <select id="sleep_mode">
        <option value="calendar">款式 2 行日曆（純日曆、每日 00:00 自動換日）</option>
        <option value="image">自訂休眠圖片（靜態桌布、完全不喚醒）</option>
      </select>
    </div>
    <div class="row"><label>系統 0 時鐘頁面</label>
      <select id="clock_view">
        <option value="0">純粹設計感大時鐘（隱藏備忘錄框，有新訊時角標提示）</option>
        <option value="1">時鐘 ＋ AI 語音備忘錄瀏覽卡片</option>
      </select>
    </div>
    <div class="row"><label>省電模式（三系統共用）</label>
      <select id="power_profile">
        <option value="eco">省電 (Eco：30s休眠 / 5分跳鐘 / 夜間停更)</option>
        <option value="balanced">標準 (Balanced：45s休眠 / 1分跳鐘 / 夜間停更)</option>
        <option value="active">高響應 (Active：120s休眠 / 全天候更新)</option>
      </select>
    </div>
    <div class="row"><label>白天盤中自動輪動</label>
      <select id="day_include_clock">
        <option value="false">僅輪動股票 1~3 頁（預設）</option>
        <option value="true">股票 1~3 頁 ＋ 時鐘頁一起輪動</option>
      </select>
    </div>
    <div class="row"><label>純家電控制面板鎖定 (ota_1)</label>
      <select id="home_panel_lock">
        <option value="false">關閉（閒置自動退回時鐘看板）</option>
        <option value="true">開啟（常駐 / 休眠皆保持家電面板）</option>
      </select>
    </div>
    <div class="row"><label>螢幕方向（三系統共用）</label>
      <select id="rot_mode">
        <option value="0">自動四向旋轉（直/橫全向）</option>
        <option value="1">僅直立自動翻轉 (0°/180°)</option>
        <option value="2">鎖定直式 (0°)</option>
        <option value="3">鎖定橫式 (90°)</option>
        <option value="4">鎖定倒置直式 (180°)</option>
        <option value="5">鎖定反向橫式 (270°)</option>
      </select>
    </div>
    <div class="row"><label>嗶嗶提示音（三系統共用）</label>
      <select id="buzzer_enabled">
        <option value="true">開啟（按鍵與提示音效，夜間自動靜音）</option>
        <option value="false">全面靜音（關閉所有嗶嗶提示聲）</option>
      </select>
    </div>
    <div class="row"><label>端側 VAD 靜音結束</label>
      <select id="vad_auto_stop">
        <option value="false">關閉（預設：僅裁剪頭尾靜音）</option>
        <option value="true">開啟（靜音 2.2 秒自動結束）</option>
      </select>
    </div>
    <div class="row"><label>Pi 時段自動切頁排程</label>
      <select id="schedule_enabled">
        <option value="false">關閉（手動切頁為主）</option>
        <option value="true">開啟（晨間時鐘 → 台股 → 午後時鐘 → 美股夜盤）</option>
      </select>
    </div>
    <div class="row"><label>自動輪動秒數</label><input id="rotate_sec" type="number" min="10" max="600" value="20"></div>
    <div class="row"><label>介面語系</label>
      <select id="locale"><option value="zh-TW">繁體中文 (zh-TW)</option><option value="en-US">English (en-US)</option></select>
    </div>
    <div class="row"><label>時區 (IANA)</label><input id="timezone" type="text" value="Asia/Taipei"></div>
    <div id="envInfo" class="meta" style="margin:6px 0"></div>
    <div class="bar">
      <button onclick="savePrefs()">儲存並推播設定到 Sticky</button>
      <button class="sec" onclick="postCtrl({action:'force_refresh'})">立即重抓股價</button>
      <button class="sec" onclick="setPage(0)">切到時鐘頁</button>
      <button class="sec" onclick="setPage(1)">股1</button>
      <button class="sec" onclick="setPage(2)">股2</button>
      <button class="sec" onclick="setPage(3)">股3</button>
    </div>
    <h3 style="margin-top:16px">今日行程／待辦（顯示於看板時鐘頁，每行一筆，如 14:00 專案評審）</h3>
    <textarea id="agendaTxt" rows="3" style="width:100%;padding:8px;border:1px solid var(--line);border-radius:8px;font:inherit"></textarea>
    <div class="bar"><button class="sec" onclick="saveAgenda()">更新今日行程</button></div>
  </div>

  <div class="card pane hidden" id="pane-art">
    <h2>上傳與預覽自訂休眠圖片 (480×800 1-bit E-Ink 抖動)</h2>
    <div class="grid2">
      <div>
        <div class="row"><label>選擇圖片檔</label><input id="imgFile" type="file" accept="image/*"></div>
        <div class="row"><label>裁切模式</label>
          <select id="imgFit"><option value="crop">滿版置中裁切 (Crop)</option><option value="contain">完整留白縮放 (Contain)</option></select>
        </div>
        <div class="row"><label>黑白色反轉</label>
          <select id="imgInv"><option value="false">否</option><option value="true">反轉黑白</option></select>
        </div>
        <div class="bar">
          <button onclick="uploadArt(false)">轉換並儲存圖檔（同時切換為圖片休眠可另選）</button>
          <button class="sec" onclick="uploadArt(true)">存圖並立即透過 USB (/dev/ttyACM0) 寫入</button>
        </div>
        <p class="meta">提示：即使目前使用「行日曆」作為休眠畫面，這裡仍可預先存好自訂圖片，隨時在「休眠與時鐘」分頁切換！</p>
      </div>
      <div>
        <img id="artPreview" class="epd" alt="目前無自訂圖片預覽">
      </div>
    </div>
  </div>

  <div class="card pane hidden" id="pane-memos">
    <h2>語音備忘錄與閱讀 AI 筆記（SD 卡 / Nextcloud / OpenClaw 同步）</h2>
    <div class="bar"><button class="sec" onclick="loadState()">重新整理清單</button></div>
    <div class="bar" style="margin:0 0 10px"><button class="sec" onclick="exportNotesMd()">⬇ 依書名匯出 Markdown 筆記 (.md)</button></div>
    <div id="memoList"></div>
  </div>

  <div class="card pane hidden" id="pane-stocks">
    <h2>台美股看板設定（日間 3 頁 ＋ 夜間美股替換頁）</h2>
    <div id="fetchInfo" class="meta" style="margin-bottom:8px"></div>
    <div id="stockTables"></div>
    <h3 style="margin-top:16px">修改單一股票欄位</h3>
    <div class="row"><label>目標分頁</label>
      <select id="st_p">
        <option value="1">第 1 頁（日間大盤／核心）</option>
        <option value="2">第 2 頁（日間權值／金融）</option>
        <option value="3">第 3 頁（日間全球焦點）</option>
        <option value="4">夜間美股（美東開盤自動替換第 3 頁）</option>
      </select>
    </div>
    <div class="row"><label>欄位 (1~4)</label><input id="st_s" type="number" min="1" max="4" value="1"></div>
    <div class="row"><label>代號 (如 2330 / NVDA / USD/TWD)</label><input id="st_c" type="text" list="stockSuggestList" oninput="searchStockSuggest(this.value)" placeholder="2330 / NVDA"><datalist id="stockSuggestList"></datalist></div>
    <div class="row"><label>名稱 (可留空自動查)</label><input id="st_n" type="text" placeholder=""></div>
    <div class="bar">
      <button onclick="saveStockSlot()">更新並推送</button>
      <button class="sec" onclick="testStock()">即時試抓驗證</button>
      <button class="sec" onclick="swapDay3UsNight()">⇄ 互換日間第 3 頁 ↔ 夜間美股頁</button>
    </div>
  </div>

  <div class="card pane hidden" id="pane-metrics">
    <h2>系統監控、電量曲線與語音耗時 (Telemetry)</h2>
    <div class="bar"><button class="sec" onclick="loadMetrics()">立即更新統計</button></div>
    <div id="metricsSummary" class="memo" style="margin-top:12px">尚無監控紀錄（待下次 BLE 推播或語音互動寫入）。</div>
    <div id="metricsTable"></div>
  </div>
</div>

<script>
const el = id => document.getElementById(id);
(function(){
  const m = /(?:#|&)token=([^&]+)/.exec(window.location.hash || '');
  if (m && m[1]) {
    try { localStorage.setItem('sticky_tok', decodeURIComponent(m[1]).trim()); } catch(e) {}
    try { history.replaceState(null, '', window.location.pathname + window.location.search); } catch(e) {}
  }
})();
el('tok').value = localStorage.getItem('sticky_tok') || '';
function hdrs(json=true){
  const h = {}; const t = el('tok').value.trim();
  if(t) h['Authorization'] = 'Bearer ' + t;
  if(json) h['Content-Type'] = 'application/json';
  return h;
}
function saveTok(){ localStorage.setItem('sticky_tok', el('tok').value.trim()); loadState(); }
function note(m, err=false){ const s=el('msg'); s.style.color=err?'#a32020':'#2c5e2e'; s.textContent=m; }
function showTab(name, btn){
  document.querySelectorAll('.pane').forEach(p=>p.classList.add('hidden'));
  document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));
  el('pane-'+name).classList.remove('hidden'); btn.classList.add('active');
}
async function api(url, opts={}){
  const r = await fetch(url, opts);
  const d = await r.json().catch(()=>({ok:false,error:'HTTP '+r.status}));
  if(!r.ok || d.ok===false) throw new Error(d.error || ('HTTP '+r.status));
  return d;
}
async function loadState(){
  try{
    const d = await api('/api/studio/state', {headers: hdrs(false)});
    const c = d.control || {};
    el('sleep_mode').value = c.sleep_mode || 'calendar';
    el('clock_view').value = String(c.clock_view ?? 0);
    el('power_profile').value = c.power_profile || 'balanced';
    el('day_include_clock').value = String(!!c.day_include_clock);
    el('home_panel_lock').value = String(!!c.home_panel_lock);
    el('rot_mode').value = String(c.rot_mode ?? (c.flip_180 ? 4 : 0));
    el('buzzer_enabled').value = String(c.buzzer_enabled !== false);
    el('vad_auto_stop').value = String(!!c.vad_auto_stop);
    el('schedule_enabled').value = String(!!c.schedule_enabled);
    el('rotate_sec').value = c.rotate_sec || 20;
    el('locale').value = c.locale || d.locale || 'zh-TW';
    el('timezone').value = c.timezone || d.timezone || 'Asia/Taipei';
    const ev = d.env || {};
    const wTxt = (ev.weather_tmin !== undefined) ? `${ev.weather_tmin}°~${ev.weather_tmax}° (${ev.weather_pop||0}%)` : '未同步';
    const hTxt = ev.holiday_label ? `今日假日：${ev.holiday_label}` : `當月假日遮罩：0x${(ev.holiday_mask||0).toString(16)}`;
    el('envInfo').textContent = `天氣：${wTxt} | ${hTxt}`;
    el('agendaTxt').value = (d.agenda || []).map(a => (a.t ? (a.t + ' ') : '') + (a.s || '')).join('\n');
    renderMemos(d.memos || []);
    renderStocks(d.pages || [], d.us_night_page || null);
    renderLiveSnapshot(d);
    el('fetchInfo').textContent = '抓取狀態：' + (d.fetch_status || 'OK') + ' | 更新時間：' + (d.cached_at || '');
    refreshArtPreview();
    note('已載入最新狀態 (' + (d.cached_at||'') + ')');
  }catch(e){ note('讀取失敗: ' + e.message, true); }
}
async function refreshArtPreview(){
  const t = el('tok').value.trim();
  const q = t ? ('?token=' + encodeURIComponent(t) + '&_=' + Date.now()) : ('?_=' + Date.now());
  el('artPreview').src = '/api/studio/sleep-image.png' + q;
}
async function postCtrl(payload){
  try{
    await api('/sticky-ha-control', {method:'POST', headers:hdrs(true), body:JSON.stringify(payload)});
    note('已套用指令並排入同步！');
    await loadState();
  }catch(e){ note('失敗: ' + e.message, true); }
}
function savePrefs(){
  postCtrl({
    action:'set_preferences',
    sleep_mode: el('sleep_mode').value,
    clock_view: Number(el('clock_view').value),
    power_profile: el('power_profile').value,
    day_include_clock: el('day_include_clock').value === 'true',
    home_panel_lock: el('home_panel_lock').value === 'true',
    flip_180: Number(el('rot_mode').value) === 4,
    rot_mode: Number(el('rot_mode').value),
    buzzer_enabled: el('buzzer_enabled').value === 'true',
    vad_auto_stop: el('vad_auto_stop').value === 'true',
    schedule_enabled: el('schedule_enabled').value === 'true',
    rotate_sec: Number(el('rotate_sec').value),
    locale: el('locale').value,
    timezone: el('timezone').value.trim(),
  });
}
function saveAgenda(){ postCtrl({action:'set_agenda', text: el('agendaTxt').value}); }
function setPage(p){ postCtrl({action:'set_page', page:p}); }
async function uploadArt(usbPush){
  const f = el('imgFile').files[0];
  if(!f){ note('請先選擇圖片檔案', true); return; }
  const fd = new FormData();
  fd.append('image', f);
  fd.append('fit', el('imgFit').value);
  fd.append('invert', el('imgInv').value);
  fd.append('usb_push', usbPush ? '1' : '0');
  try{
    note('處理中...');
    const d = await api('/api/studio/sleep-image', {method:'POST', headers:hdrs(false), body:fd});
    refreshArtPreview();
    note('休眠圖片已儲存' + (d.usb_pushed ? '並已透過 USB 寫入裝置！' : '（下次 Wi-Fi 同步或切換模式即套用）'));
  }catch(e){ note('上傳失敗: ' + e.message, true); }
}
function renderMemos(list){
  const box = el('memoList'); box.innerHTML = '';
  if(!list.length){ box.innerHTML = '<p class="meta">目前尚無語音備忘錄。</p>'; return; }
  const t = el('tok').value.trim();
  list.forEach(m=>{
    const div = document.createElement('div'); div.className='memo';
    const aud = m.audio_name ? ('/api/studio/audio/' + encodeURIComponent(m.audio_name) + (t ? '?token='+encodeURIComponent(t):'')) : '';
    div.innerHTML = `<div class="memo-hdr"><span>${esc(m.title||'語音備忘錄')}</span><span class="meta">${esc(m.ts||'')} · ${esc(m.note_type||'memo')}</span></div>`
      + `<div>${esc(m.summary_short||m.summary||'')}</div>`
      + (m.transcript ? `<div class="meta" style="margin-top:6px">逐字稿：${esc(m.transcript)}</div>` : '')
      + (aud ? `<audio controls preload="none" src="${aud}" style="width:100%;margin-top:8px"></audio>` : '')
      + `<div class="bar"><button class="sec" onclick="pushMemo('${escA(m.title||'AI 備忘錄')}','${escA(m.summary_short||m.summary||m.transcript||'')}')">推播到看板</button>`
      + `<button class="sec" onclick="editMemo('${escA(m.id||'')}','${escA(m.title||'')}','${escA(m.summary_short||m.summary||'')}')">編輯</button>`
      + `<button class="danger" onclick="delMemo('${escA(m.id||'')}')">刪除</button></div>`;
    box.appendChild(div);
  });
}
function pushMemo(title, body){ postCtrl({action:'push_notice', title, body}); }
async function editMemo(id, curTitle, curBody){
  if(!id) return;
  const title = prompt('編輯標題：', curTitle);
  if(title === null) return;
  const body = prompt('編輯摘要內容：', curBody);
  if(body === null) return;
  try{ await api('/api/studio/memos/' + encodeURIComponent(id), {method:'PUT', headers:hdrs(true), body:JSON.stringify({title, body})}); loadState(); }
  catch(e){ note('編輯失敗: ' + e.message, true); }
}
async function delMemo(id){
  if(!id) return;
  try{ await api('/api/studio/memos/' + encodeURIComponent(id), {method:'DELETE', headers:hdrs(false)}); loadState(); }
  catch(e){ note('刪除失敗: ' + e.message, true); }
}
function pickStockSlot(page, slot, code, name){
  el('st_p').value = String(page);
  el('st_s').value = String(slot);
  el('st_c').value = code || '';
  el('st_n').value = name || '';
  el('st_c').focus();
  note(`已選取第 ${page} 頁第 ${slot} 格 (${code || '空'})，修改後按「更新並推送」即可生效。`);
}
async function searchStockSuggest(q){
  try{
    const d = await api('/api/studio/stock-search?q=' + encodeURIComponent(q || ''), {headers: hdrs(false)});
    const dl = el('stockSuggestList');
    if(!dl) return;
    dl.innerHTML = (d.items || []).map(it => `<option value="${escA(it.code)}">${esc(it.code)} · ${esc(it.name)}</option>`).join('');
  }catch(_e){}
}
function renderLiveSnapshot(d){
  const cv = el('liveSnapCanvas'); if(!cv) return;
  const ctx = cv.getContext('2d'); if(!ctx) return;
  ctx.fillStyle = '#eceeed'; ctx.fillRect(0,0,240,400);
  ctx.fillStyle = '#161817'; ctx.strokeStyle = '#161817';
  const now = new Date();
  const hhmm = now.toTimeString().slice(0,5);
  ctx.font = '700 11px sans-serif'; ctx.fillText((d.timezone||'Asia/Taipei') + ' · ' + (d.locale||'zh-TW'), 10, 18);
  ctx.fillRect(10, 24, 220, 1.5);
  ctx.font = '800 54px ui-monospace,monospace'; ctx.fillText(hhmm, 14, 86);
  const env = d.env || {};
  const wTxt = (env.weather_tmin !== undefined) ? `屋外 ${env.weather_tmin}°~${env.weather_tmax}°C  降雨 ${env.weather_pop||0}%` : '等待氣象更新';
  ctx.font = '600 12px sans-serif'; ctx.fillText(wTxt, 12, 108);
  ctx.fillRect(10, 118, 220, 1);
  const p1 = (d.pages && d.pages[0] && d.pages[0].items) ? d.pages[0].items : [];
  ctx.font = '700 11px sans-serif'; ctx.fillText('看板股市預覽 (P1)', 12, 134);
  p1.slice(0,4).forEach((it, idx)=>{
    const cx = 10 + (idx % 2) * 112, cy = 142 + Math.floor(idx / 2) * 66;
    ctx.strokeRect(cx, cy, 106, 58);
    ctx.font = '700 11px ui-monospace,monospace'; ctx.fillText(String(it[0]||''), cx+6, cy+16);
    ctx.font = '700 14px ui-monospace,monospace'; ctx.fillText(String(it[2]||'--'), cx+6, cy+36);
    ctx.font = '600 11px sans-serif'; ctx.fillText(String(it[3]||''), cx+6, cy+51);
  });
  ctx.fillRect(10, 280, 220, 1);
  ctx.font = '700 11px sans-serif'; ctx.fillText('最新語音備忘錄', 12, 296);
  const memos = d.memos || [];
  if(memos.length === 0){
    ctx.font = '11px sans-serif'; ctx.fillText('(尚無備忘錄)', 12, 316);
  } else {
    memos.slice(0,3).forEach((m, i)=>{
      const line = String(m.title || m.body || '').slice(0, 18);
      ctx.font = '11px sans-serif'; ctx.fillText('• ' + line, 12, 316 + i*22);
    });
  }
}
function renderStocks(pages, usNight){
  const box = el('stockTables'); box.innerHTML = '';
  pages.forEach(p=>{
    const cards = (p.items||[]).map((it,idx)=>`<div class="sc-card" onclick="pickStockSlot(${p.p},${idx+1},'${escA(it[0])}','${escA(it[1])}')"><div style="display:flex;justify-content:space-between"><span class="sc-code">${esc(it[0])}</span><span><button class="sec" style="padding:2px 6px;font-size:11px" onclick="moveStockSlot(event,${p.p},${idx+1},-1)">▲</button> <button class="sec" style="padding:2px 6px;font-size:11px" onclick="moveStockSlot(event,${p.p},${idx+1},1)">▼</button></span></div><div class="meta">${esc(it[1])}</div><div class="sc-price">${esc(it[2])} <span style="font-size:13px">${esc(it[3])}</span></div></div>`).join('');
    box.innerHTML += `<h3>第 ${p.p} 頁：${esc(p.title||'')} <span class="meta">(${esc(p.ts||'')})</span></h3><div class="sc-grid">${cards}</div>`;
  });
  if(usNight && Array.isArray(usNight.items)){
    const cards = usNight.items.map((it,idx)=>`<div class="sc-card" onclick="pickStockSlot(4,${idx+1},'${escA(it.code||'')}','${escA(it.name||'')}')"><div style="display:flex;justify-content:space-between"><span class="sc-code">${esc(it.code||'')}</span><span><button class="sec" style="padding:2px 6px;font-size:11px" onclick="moveStockSlot(event,4,${idx+1},-1)">▲</button> <button class="sec" style="padding:2px 6px;font-size:11px" onclick="moveStockSlot(event,4,${idx+1},1)">▼</button></span></div><div class="meta">${esc(it.name||'')}</div><div class="meta" style="margin-top:4px">YF: ${esc(it.yf||'')}</div></div>`).join('');
    box.innerHTML += `<h3>夜間美股替換清單（自動取代第 3 頁）：${esc(usNight.title||'')}</h3><div class="sc-grid">${cards}</div>`;
  }
}
function exportNotesMd(){ const t = el('tok').value.trim(); const u = '/api/studio/export-notes.md' + (t ? ('?token=' + encodeURIComponent(t)) : ''); window.open(u, '_blank'); }
function swapDay3UsNight(){ postCtrl({action:'swap_day3_us_night'}); }
function moveStockSlot(e, page, slot, dir){ e.stopPropagation(); postCtrl({action:'move_stock_slot', page, slot, dir}); }
function saveStockSlot(){
  postCtrl({action:'update_stock_slot', page:Number(el('st_p').value), slot:Number(el('st_s').value), code:el('st_c').value, name:el('st_n').value});
}
async function testStock(){
  try{
    note('試抓即時報價中...');
    const d = await api('/sticky-ha-control', {method:'POST', headers:hdrs(true), body:JSON.stringify({action:'test_stock', code:el('st_c').value, name:el('st_n').value})});
    note(`試抓成功：${d.spec.code} (${d.spec.name}) = ${d.price} (${d.change})`);
  }catch(e){ note('試抓失敗: ' + e.message, true); }
}
function esc(s){ return String(s).replace(/[&<>"]/g, c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c])); }
function escA(s){ return esc(s).replace(/'/g, '&#39;'); }
async function loadMetrics(){
  try{
    const m = await api('/api/studio/metrics', {headers: hdrs(false)});
    const o = m.latest_ota0 || {};
    const v = m.voice || {};
    const batTxt = (o.bat !== undefined) ? `${o.bat}% (${o.mv||0}mV, ${o.ma||0}mA, ${o.mah||0}mAh${o.usb?' · USB':o.chg?' · 充電':''})` : '尚無 BLE 遙測';
    const epdTxt = (o.ew !== undefined) ? `局刷=${o.ew||0} / 全刷=${o.ef||0} / 跳過=${o.es||0} (局刷比=${m.epd_win_ratio_pct ?? '--'}%, 累計=${o.em||0}ms)` : '--';
    const wakeTxt = (o.wt !== undefined) ? `計時=${o.wt||0} / 按鍵=${o.wb||0} / IMU=${o.wi||0} (Awake=${((o.aw||0)/1000).toFixed(1)}s)` : '--';
    const drainTxt = (m.drain_pct_hr !== null && m.drain_pct_hr !== undefined) ? `${m.drain_pct_hr}% / hr` : '--';
    el('metricsSummary').innerHTML = `<div><b>電量感測 (BQ27220)：</b>${esc(batTxt)} · <b>實測耗電率：</b>${esc(drainTxt)}</div>`
      + `<div><b>電子紙效能：</b>${esc(epdTxt)}</div>`
      + `<div><b>喚醒與活躍時間：</b>${esc(wakeTxt)}</div>`
      + `<div><b>語音管線延遲 (${v.count||0}次)：</b>平均 Gemini=${v.avg_gemini_ms||0}ms | HA=${v.avg_ha_ms||0}ms | 總計=${v.avg_total_ms||0}ms</div>`;
    const rows = (m.recent || []).slice().reverse().map(r => {
      const t = new Date((r.ts||0)*1000).toLocaleTimeString('zh-TW', {hour12:false});
      const det = (r.src==='ota0') ? `bat=${r.bat}% mv=${r.mv} ma=${r.ma} mah=${r.mah} ew=${r.ew} ef=${r.ef}`
                                    : `${r.intent||r.ep||''} gem=${r.gemini_ms||0}ms ha=${r.ha_ms||0}ms tot=${r.total_ms||0}ms`;
      return `<tr><td>${esc(t)}</td><td>${esc(r.src||'')}</td><td>${esc(det)}</td></tr>`;
    }).join('');
    el('metricsTable').innerHTML = rows ? `<table><tr><th>時間</th><th>來源</th><th>明細</th></tr>${rows}</table>` : '';
  }catch(e){ note('讀取監控失敗: ' + e.message, true); }
}
loadState();
</script>
</body>
</html>
"""
