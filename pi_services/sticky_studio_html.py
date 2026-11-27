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
  </div>
</header>

<div class="wrap">
  <div class="card" id="authCard">
    <div class="row">
      <label>存取權杖 (Bearer Token)</label>
      <div class="bar" style="margin:0">
        <input id="tok" type="password" placeholder="若由本機 127.0.0.1 開啟可留空；遠端請輸入 STICKY_SYNC_TOKEN">
        <button onclick="saveTok()">套用並載入</button>
      </div>
    </div>
    <div class="status" id="msg"></div>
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
    <div class="row"><label>白天盤中自動輪動</label>
      <select id="day_include_clock">
        <option value="false">僅輪動股票 1~3 頁（預設）</option>
        <option value="true">股票 1~3 頁 ＋ 時鐘頁一起輪動</option>
      </select>
    </div>
    <div class="row"><label>自動輪動秒數</label><input id="rotate_sec" type="number" min="10" max="600" value="20"></div>
    <div class="row"><label>介面語系</label>
      <select id="locale"><option value="zh-TW">繁體中文 (zh-TW)</option><option value="en-US">English (en-US)</option></select>
    </div>
    <div class="row"><label>時區 (IANA)</label><input id="timezone" type="text" value="Asia/Taipei"></div>
    <div class="bar">
      <button onclick="savePrefs()">儲存並推播設定到 Sticky</button>
      <button class="sec" onclick="postCtrl({action:'force_refresh'})">立即重抓股價</button>
      <button class="sec" onclick="setPage(0)">切到時鐘頁</button>
      <button class="sec" onclick="setPage(1)">股1</button>
      <button class="sec" onclick="setPage(2)">股2</button>
      <button class="sec" onclick="setPage(3)">股3</button>
    </div>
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
    <div id="memoList"></div>
  </div>

  <div class="card pane hidden" id="pane-stocks">
    <h2>台美股看板設定（3 頁 × 4 格）</h2>
    <div id="stockTables"></div>
    <h3 style="margin-top:16px">修改單一股票欄位</h3>
    <div class="row"><label>分頁 (1~3)</label><input id="st_p" type="number" min="1" max="3" value="1"></div>
    <div class="row"><label>欄位 (1~4)</label><input id="st_s" type="number" min="1" max="4" value="1"></div>
    <div class="row"><label>代號 (如 2330 / NVDA)</label><input id="st_c" type="text" placeholder="2330"></div>
    <div class="row"><label>名稱 (可留空自動查)</label><input id="st_n" type="text" placeholder=""></div>
    <div class="bar"><button onclick="saveStockSlot()">更新並推送</button></div>
  </div>
</div>

<script>
const el = id => document.getElementById(id);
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
    el('day_include_clock').value = String(!!c.day_include_clock);
    el('rotate_sec').value = c.rotate_sec || 20;
    el('locale').value = c.locale || d.locale || 'zh-TW';
    el('timezone').value = c.timezone || d.timezone || 'Asia/Taipei';
    renderMemos(d.memos || []);
    renderStocks(d.pages || []);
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
    day_include_clock: el('day_include_clock').value === 'true',
    rotate_sec: Number(el('rotate_sec').value),
    locale: el('locale').value,
    timezone: el('timezone').value.trim(),
  });
}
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
      + `<button class="danger" onclick="delMemo('${escA(m.id||'')}')">刪除</button></div>`;
    box.appendChild(div);
  });
}
function pushMemo(title, body){ postCtrl({action:'push_notice', title, body}); }
async function delMemo(id){
  if(!id) return;
  try{ await api('/api/studio/memos/' + encodeURIComponent(id), {method:'DELETE', headers:hdrs(false)}); loadState(); }
  catch(e){ note('刪除失敗: ' + e.message, true); }
}
function renderStocks(pages){
  const box = el('stockTables'); box.innerHTML = '';
  pages.forEach(p=>{
    const rows = (p.items||[]).map((it,idx)=>`<tr><td>${idx+1}</td><td><b>${esc(it[0])}</b></td><td>${esc(it[1])}</td><td>${esc(it[2])}</td><td>${esc(it[3])}</td></tr>`).join('');
    box.innerHTML += `<h3>第 ${p.p} 頁：${esc(p.title||'')} (${esc(p.ts||'')})</h3><table><tr><th>#</th><th>代號</th><th>名稱</th><th>報價</th><th>漲跌</th></tr>${rows}</table>`;
  });
}
function saveStockSlot(){
  postCtrl({action:'update_stock_slot', page:Number(el('st_p').value), slot:Number(el('st_s').value), code:el('st_c').value, name:el('st_n').value});
}
function esc(s){ return String(s).replace(/[&<>"]/g, c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c])); }
function escA(s){ return esc(s).replace(/'/g, '&#39;'); }
loadState();
</script>
</body>
</html>
"""
