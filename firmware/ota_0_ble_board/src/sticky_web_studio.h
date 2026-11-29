#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <FreeInkDisplay.h>
#include <InputManager.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "sticky_board.h"
#include "sticky_gfx.h"
#include "sticky_i18n.h"
#include "sticky_preferences.h"
#include "sticky_qr.h"
#include "sticky_sd_bridge.h"
#include "sticky_sleep_image.h"
#include "sticky_time.h"

#if __has_include("sticky_wifi_secrets.h")
#include "sticky_wifi_secrets.h"
#endif

#ifndef STICKY_AP_SSID
#define STICKY_AP_SSID "reTerminal-Sticky-Setup"
#endif

#ifndef STICKY_AP_PASSWORD
#define STICKY_AP_PASSWORD ""
#endif

#ifndef STICKY_AP_HIDDEN
#define STICKY_AP_HIDDEN 0
#endif

namespace sticky_web_studio {

static constexpr size_t kSleepBinBytes = 48000u;
static constexpr unsigned long kStudioIdleTimeoutMs = 600000UL;  // 10 min

// Minimal embedded HTML5 Web Studio (works standalone without Raspberry Pi).
// Bilingual (zh-TW / en-US), DOM-escaped, with power profile & secure AP controls.
static const char kStudioHtml[] PROGMEM = R"HTML(<!doctype html><html><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Sticky Web Studio</title>
<style>
body{font-family:system-ui,-apple-system,sans-serif;max-width:720px;margin:12px auto;padding:0 12px;background:#f4f4f0;color:#111}
h1{font-size:20px;margin:8px 0}h2{font-size:16px;margin:10px 0 8px}h3{font-size:14px;margin:12px 0 6px}
.tabs{display:flex;flex-wrap:wrap;gap:6px;margin:8px 0}
.tab{background:#fff;color:#111;border:2px solid #111;padding:7px 12px;border-radius:6px;font-weight:700;cursor:pointer;font-size:13px}
.tab.active{background:#111;color:#fff}
.pane{display:none}.pane.active{display:block}
.card{background:#fff;border:2px solid #111;padding:12px;margin:10px 0;border-radius:8px}
label{display:block;font-size:12px;font-weight:700;margin:8px 0 3px}
select,input[type=number],input[type=text],input[type=password]{width:100%;padding:7px;border:1px solid #333;border-radius:4px;box-sizing:border-box}
button{background:#111;color:#fff;border:0;padding:9px 13px;border-radius:6px;font-weight:600;cursor:pointer;margin:6px 6px 0 0}
button.sec{background:#fff;color:#111;border:2px solid #111}
.row{display:flex;gap:10px;flex-wrap:wrap}.row>*{flex:1;min-width:140px}
#pv{max-width:240px;border:1px solid #111;margin-top:8px;display:block}
.memo{border-top:1px solid #ddd;padding:7px 0;display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap}
.memo-col{display:block}.small{font-size:12px;color:#555}
#st{padding:8px;background:#eef;border-radius:6px;font-size:13px;margin:8px 0}
</style></head><body>
<h1 id="t_h1">reTerminal Sticky 整合設定中心</h1>
<div id="st">...</div>
<div class="tabs">
  <button class="tab active" onclick="showTab('sys',this)" id="tab_sys">共用與電源</button>
  <button class="tab" onclick="showTab('board',this)" id="tab_board">看板與股票</button>
  <button class="tab" onclick="showTab('voice',this)" id="tab_voice">語音與家電</button>
  <button class="tab" onclick="showTab('book',this)" id="tab_book">書櫃與傳書</button>
  <button class="tab" onclick="showTab('net',this)" id="tab_net">網路與端點</button>
</div>

<div class="pane active" id="p_sys">
<div class="card"><h2 id="t_pref">三系統共用偏好、電源與熱點安全</h2>
<div class="row">
  <div><label id="t_pp">省電模式</label><select id="power_profile"><option value="eco">省電 (Eco)</option><option value="balanced">標準 (Balanced)</option><option value="active">高響應 (Active)</option></select></div>
  <div><label id="t_rm">螢幕翻轉模式</label><select id="rot_mode"><option value="0">自動四向 (0°/90°/180°/270°)</option><option value="1">自動直立 (0°/180°)</option><option value="2">鎖定 0° (直)</option><option value="3">鎖定 90° (橫)</option><option value="4">鎖定 180° (倒直)</option><option value="5">鎖定 270° (橫)</option></select></div>
</div>
<div class="row">
  <div><label id="t_buz">按鍵嗶嗶提示音</label><select id="buz_en"><option value="1">開啟</option><option value="0">靜音 (全時)</option></select></div>
  <div><label id="t_qm">夜間免打擾靜音 (嗶聲/語音)</label><select id="quiet_en"><option value="1">開啟</option><option value="0">關閉</option></select></div>
</div>
<div class="row">
  <div><label id="t_cqp">夜間時鐘暫停 (省電)</label><select id="clk_qp"><option value="0">全時跳分 (夜間照常)</option><option value="1">夜間停鐘 (僅休眠段暫停)</option></select></div>
  <div><label id="t_qhr">夜間休眠時段 (起 ~ 迄 小時)</label><div style="display:flex;gap:6px"><input id="q_sh" type="number" min="0" max="23" value="22"><input id="q_eh" type="number" min="0" max="23" value="7"></div></div>
</div>
<div class="row">
  <div><label id="t_fs">極速切槽 (跳過轉場圖)</label><select id="fast_sw"><option value="0">關閉 (顯示轉場)</option><option value="1">開啟 (立即重啟)</option></select></div>
  <div><label id="t_hlock">純家電面板鎖定 (ota_1 待機不回時鐘)</label><select id="home_lock"><option value="0">關閉 (閒置回時鐘)</option><option value="1">開啟 (鎖定家電面板)</option></select></div>
</div>
<div class="row">
  <div><label id="t_loc">介面語系</label><select id="locale"><option value="zh-TW">繁體中文</option><option value="en-US">English</option></select></div>
  <div><label id="t_aph">隱藏熱點 SSID</label><select id="ap_hidden"><option value="0">否 (公開名稱)</option><option value="1">是 (非公開)</option></select></div>
</div>
<div class="row">
  <div><label id="t_tz">時區 (IANA)</label><input id="tz" type="text" placeholder="Asia/Taipei"></div>
  <div></div>
</div>
<div class="row">
  <div><label id="t_aps">熱點名稱 (SSID)</label><input id="ap_ssid" type="text" placeholder="reTerminal-Sticky-Setup"></div>
  <div><label id="t_app">熱點密碼 (>=8碼，留空不變)</label><input id="ap_pass" type="password" placeholder="********"></div>
</div>
<button id="b_save" onclick="saveCfg()">儲存系統設定</button>
<button id="b_rpin" class="sec" onclick="resetApPin()">重設回隨機 PIN</button></div>
</div>

<div class="pane" id="p_board">
<div class="card"><h2 id="t_brd">時鐘與看板設定</h2>
<div class="row">
  <div><label id="t_sm">休眠關機畫面</label><select id="sleep_mode"><option value="calendar">萬年日曆</option><option value="image">自訂圖片</option></select></div>
  <div><label id="t_cv">時鐘頁預設</label><select id="clock_view"><option value="0">純設計時鐘</option><option value="1">語音備忘錄</option></select></div>
</div>
<div class="row">
  <div><label id="t_dc">白天輪播含時鐘</label><select id="day_clk"><option value="0">否</option><option value="1">是</option></select></div>
  <div><label id="t_rot">輪播秒數</label><input id="rot" type="number" min="10" max="600" value="20"></div>
  <div><label id="t_imu">雙擊翻頁</label><select id="imu"><option value="0">關閉</option><option value="1">開啟</option></select></div>
</div>
<button onclick="saveCfg()">儲存看板設定</button></div>

<div class="card"><h2 id="t_stk">台美股看板清單 (3 頁 × 4 檔)</h2>
<div id="stk_slots"></div>
<button onclick="saveStocks()">儲存股票清單</button></div>

<div class="card"><h2 id="t_img">自訂休眠圖片上傳 (抖動點陣)</h2>
<input id="f" type="file" accept="image/*">
<div class="row">
  <div><label id="t_ori">圖片方向</label><select id="art_ori" onchange="renderPreview()"><option value="port">直式 (480×800)</option><option value="land">橫式 (800×480)</option></select></div>
  <div><label id="t_fit">縮放</label><select id="fit" onchange="renderPreview()"><option value="crop">滿版裁切</option><option value="contain">留白完整</option></select></div>
  <div><label id="t_inv">反相</label><select id="inv" onchange="renderPreview()"><option value="0">否</option><option value="1">反轉黑白</option></select></div>
</div>
<canvas id="cv" width="480" height="800" style="display:none"></canvas>
<img id="pv" alt="Preview">
<div><button id="b_up" onclick="uploadArt()">轉換並寫入休眠圖片</button><button id="b_clr" class="sec" onclick="clearArt()">清除自訂圖</button></div></div>

<div class="card"><h2><span id="t_mem">SD 卡語音備忘錄</span> <button class="sec" onclick="flushQ()"><span id="b_fl">補傳離線佇列</span> (<span id="qc">0</span>)</button></h2>
<div id="memos" class="small">...</div></div>
</div>

<div class="pane" id="p_voice">
<div class="card"><h2 id="t_vopt">語音助理預設</h2>
<div class="row">
  <div><label id="t_vtxt">僅文字回覆 (靜音不播報)</label><select id="v_txt"><option value="0">關閉 (播放小愛 TTS)</option><option value="1">開啟 (僅顯示文字)</option></select></div>
  <div><label id="t_vad">錄音靜音自動結束</label><select id="vad_auto"><option value="0">關閉 (僅裁頭尾)</option><option value="1">開啟 (靜音 2.2s 結束)</option></select></div>
</div>
<button onclick="saveCfg()">儲存語音設定</button></div>

<div class="card"><h2 id="t_ha">Home Assistant 家電設定 (ota_1 免重編)</h2>
<div class="small" id="t_hahint">留空沿用預設；儲存後切入語音助理 (ota_1) 自動套用。</div>
<label id="t_hawth">室外天氣實體 (weather.*)</label><input id="ha_wth" type="text" placeholder="weather.home">
<div id="ha_slots"></div>
<div class="row">
  <div><label>音響指令 1</label><input id="ha_c0" type="text" placeholder="播放輕音樂"></div>
  <div><label>音響指令 2</label><input id="ha_c1" type="text" placeholder="播報今日新聞"></div>
  <div><label>音響指令 3</label><input id="ha_c2" type="text" placeholder="查詢明日天氣"></div>
</div>
<button id="b_ha" onclick="saveHa()">儲存 HA 設定到 NVS</button></div>
</div>

<div class="pane" id="p_book">
<div class="card"><h2 id="t_bup">電子書與字型上傳 (直寫 SD 卡)</h2>
<div class="row">
  <div><label>目標資料夾</label><select id="sd_dir" onchange="loadSdFiles()"><option value="/books">/books (電子書 EPUB/TXT/XTC)</option><option value="/fonts">/fonts (自訂字型 OTF/TTF)</option><option value="/">/ (SD 卡根目錄)</option></select></div>
  <div><label>選擇檔案 (支援大檔串流)</label><input id="sd_file" type="file" multiple></div>
</div>
<button onclick="uploadSdFiles()">開始上傳至 SD 卡</button>
<button class="sec" onclick="loadSdFiles()">重新整理列表</button>
<div id="sd_list" class="small" style="margin-top:8px">...</div></div>

<div class="card"><h2 id="t_rset">書櫃底層閱讀設定 (/.crosspoint/settings.json)</h2>
<div class="row">
  <div><label>字體大小 (pt)</label><input id="r_fs" type="number" min="10" max="40" value="16"></div>
  <div><label>行距倍率</label><select id="r_lh"><option value="0">1.0x</option><option value="1">1.1x</option><option value="2">1.2x (預設)</option><option value="3">1.3x</option><option value="4">1.45x</option></select></div>
  <div><label>頁面邊距</label><input id="r_mg" type="number" min="0" max="40" value="10"></div>
</div>
<div class="row">
  <div><label>閱讀方向</label><select id="r_ori"><option value="0">直式 (0°)</option><option value="1">橫式 (90°)</option><option value="2">倒直 (180°)</option><option value="3">反向橫式 (270°)</option></select></div>
  <div><label>無操作休眠 (分鐘，255=永不)</label><input id="r_slp" type="number" min="1" max="255" value="10"></div>
  <div><label>側鍵翻頁順序</label><select id="r_sb"><option value="0">上頁 / 下頁</option><option value="1">下頁 / 上頁</option><option value="2">停用</option></select></div>
</div>
<div class="row">
  <div><label>段落額外間距</label><select id="r_ep"><option value="0">關</option><option value="1">開</option></select></div>
  <div><label>文字抗鋸齒</label><select id="r_aa"><option value="1">開</option><option value="0">關</option></select></div>
  <div><label>OPDS 下載資料夾</label><input id="r_opds" type="text" placeholder="/books"></div>
</div>
<button onclick="saveReaderCfg()">儲存書櫃底層設定</button></div>
</div>

<div class="pane" id="p_net">
<div class="card"><h2 id="t_srv">雲端 / 樹莓派端點 (免重編)</h2>
<label id="t_nurl">語音筆記上傳網址 (Note URL)</label><input id="note_url" type="text" placeholder="https://.../reading-note">
<label id="t_surl">看板同步網址 (Sync URL)</label><input id="sync_url" type="text" placeholder="https://.../sticky-ble-sync">
<label id="t_ntok">Bearer Token (留空不變更)</label><input id="note_tok" type="password" placeholder="********">
<button id="b_srv" onclick="saveSrv()">儲存端點設定</button></div>

<div class="card"><h2 id="t_wifi">SD 卡多組 Wi-Fi (/sticky/wifi_profiles.json)</h2>
<div id="wlist" class="small">...</div>
<div class="row">
  <div><label>SSID</label><input id="w_ssid" type="text" placeholder="HomeWiFi"></div>
  <div><label>Password</label><input id="w_pass" type="password" placeholder="password"></div>
</div>
<button id="b_wadd" onclick="addWifi()">新增 Wi-Fi</button></div>
</div>

<script>
const $=id=>document.getElementById(id);
let EN=false, loadedImg=null;
function showTab(name,btn){
  document.querySelectorAll('.pane').forEach(p=>p.classList.remove('active'));
  document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));
  $('p_'+name).classList.add('active'); btn.classList.add('active');
}
const TXT={
  zh:{h1:'reTerminal Sticky 整合設定中心',saved:'設定已儲存！',fail:'操作失敗: ',del:'刪除',edit:'編輯',empty:'尚無 SD 備忘錄',pick:'請先選擇圖片',uploading:'上傳 48KB 點陣圖中...',upOk:'已寫入 SD 卡與休眠快取！',cleared:'已清除並切回日曆休眠',flushing:'正在補傳離線音訊...'},
  en:{h1:'reTerminal Sticky Web Studio',saved:'Saved!',fail:'Failed: ',del:'Delete',edit:'Edit',empty:'No SD memos yet.',pick:'Select an image first',uploading:'Uploading 48KB bitmap...',upOk:'Saved to SD & flash cache!',cleared:'Cleared; reverted to calendar sleep',flushing:'Uploading queued notes...'}
};
function L(){return EN?TXT.en:TXT.zh;}
function note(m){$('st').textContent=m;}
function buildSlots(){
  const box=$('ha_slots');
  if(box.childElementCount===0){
    for(let i=0;i<6;i++){
      const r=document.createElement('div'); r.className='row';
      r.innerHTML='<div><label>Slot '+(i+1)+' Name</label><input id="ha_l'+i+'" type="text"></div><div><label>Entity ID</label><input id="ha_e'+i+'" type="text"></div>';
      box.appendChild(r);
    }
  }
  const sbox=$('stk_slots');
  if(sbox.childElementCount===0){
    for(let p=0;p<3;p++){
      const h=document.createElement('h3'); h.textContent=(EN?'Stock Page ':'第 ')+(p+1)+(EN?'':' 頁');
      const rt=document.createElement('div'); rt.className='row';
      rt.innerHTML='<div><label>Page Title</label><input id="sp_t'+p+'" type="text"></div><div><label>Subtitle</label><input id="sp_n'+p+'" type="text"></div>';
      sbox.append(h,rt);
      for(let i=0;i<4;i++){
        const r=document.createElement('div'); r.className='row';
        r.innerHTML='<div><label>Code '+(i+1)+'</label><input id="sp_c'+p+'_'+i+'" type="text"></div><div><label>Name</label><input id="sp_m'+p+'_'+i+'" type="text"></div>';
        sbox.appendChild(r);
      }
    }
  }
}
function renderWifis(list){
  const box=$('wlist'); box.textContent='';
  if(!list||!list.length){box.textContent=EN?'No SD Wi-Fi profiles yet.':'尚無 SD Wi-Fi 設定。';return;}
  list.forEach(s=>{
    const d=document.createElement('div'); d.className='memo';
    const sp=document.createElement('span'); sp.textContent=s;
    const bx=document.createElement('button'); bx.className='sec'; bx.textContent=L().del;
    bx.onclick=()=>delWifi(s);
    d.append(sp,bx); box.appendChild(d);
  });
}
function renderMemos(list){
  const box=$('memos'); box.textContent='';
  if(!list||!list.length){box.textContent=L().empty;return;}
  list.forEach(m=>{
    const d=document.createElement('div'); d.className='memo memo-col';
    const b=document.createElement('b'); b.textContent=m.title||'';
    const ts=document.createElement('div'); ts.className='small'; ts.textContent=m.ts||'';
    const bd=document.createElement('div'); bd.textContent=m.body||'';
    const acts=document.createElement('div');
    const be=document.createElement('button'); be.className='sec'; be.textContent=L().edit; be.onclick=()=>editMemo(m);
    const bx=document.createElement('button'); bx.className='sec'; bx.textContent=L().del; bx.onclick=()=>delMemo(m.id);
    acts.append(be,bx); d.append(b,ts,bd,acts); box.appendChild(d);
  });
}
async function editMemo(m){
  const nt=prompt(EN?'Edit Title:':'編輯標題：',m.title||''); if(nt===null)return;
  const nb=prompt(EN?'Edit Content:':'編輯內容：',m.body||''); if(nb===null)return;
  const r=await (await fetch('/api/memo/update',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({id:m.id,title:nt,body:nb})})).json();
  note(r.ok?L().saved:(L().fail+(r.error||''))); refresh();
}
async function delMemo(id){
  if(!id)return;
  const r=await (await fetch('/api/memo/delete',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({id})})).json();
  note(r.ok?L().saved:(L().fail+(r.error||''))); refresh();
}
async function loadSdFiles(){
  const dir=$('sd_dir').value;
  const r=await (await fetch('/api/sd/files?dir='+encodeURIComponent(dir))).json();
  const box=$('sd_list'); box.textContent='';
  if(!r.ok){box.textContent=L().fail+(r.error||'');return;}
  if(!r.entries||!r.entries.length){box.textContent=EN?'Directory empty':'資料夾目前無檔案';return;}
  r.entries.forEach(e=>{
    const d=document.createElement('div'); d.className='memo';
    const sp=document.createElement('span'); sp.textContent=(e.dir?'[DIR] ':'')+e.name+(e.dir?'':' ('+Math.round(e.size/1024)+' KB)');
    const bx=document.createElement('button'); bx.className='sec'; bx.textContent=L().del;
    bx.onclick=async()=>{
      const p=(dir==='/'?'':dir)+'/'+e.name;
      const dr=await (await fetch('/api/sd/delete',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({path:p})})).json();
      note(dr.ok?L().saved:(L().fail+(dr.error||''))); loadSdFiles();
    };
    d.append(sp,bx); box.appendChild(d);
  });
}
async function uploadSdFiles(){
  const files=$('sd_file').files;
  if(!files||!files.length){note(EN?'Select file(s) first':'請先選擇檔案');return;}
  const dir=$('sd_dir').value;
  for(const f of files){
    note((EN?'Uploading ':'上傳中: ')+f.name+'...');
    const fd=new FormData(); fd.append('file',f,f.name);
    const r=await (await fetch('/api/sd/upload?dir='+encodeURIComponent(dir),{method:'POST',body:fd})).json();
    if(!r.ok){note(L().fail+(r.error||''));return;}
  }
  $('sd_file').value=''; note(EN?'Upload complete!':'SD 卡上傳完成！'); loadSdFiles();
}
async function saveReaderCfg(){
  const body={fontSize:Number($('r_fs').value),lineHeight:Number($('r_lh').value),screenMargin:Number($('r_mg').value),orientation:Number($('r_ori').value),sleepTimeoutMinutes:Number($('r_slp').value),sideButtonLayout:Number($('r_sb').value),extraParagraphSpacing:Number($('r_ep').value),textAntiAliasing:Number($('r_aa').value),opdsDownloadFolder:$('r_opds').value.trim()};
  const r=await (await fetch('/api/reader-settings',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)})).json();
  note(r.ok?L().saved:(L().fail+(r.error||'')));
}
async function saveStocks(){
  const pages=[];
  for(let p=0;p<3;p++){
    const items=[];
    for(let i=0;i<4;i++) items.push({c:$('sp_c'+p+'_'+i).value.trim(),n:$('sp_m'+p+'_'+i).value.trim()});
    pages.push({p:p+1,title:$('sp_t'+p).value.trim(),note:$('sp_n'+p).value.trim(),items});
  }
  const r=await (await fetch('/api/stocks',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({pages})})).json();
  note(r.ok?L().saved:(L().fail+(r.error||'')));
}
async function refresh(){
  try{
    buildSlots();
    const s=await (await fetch('/api/state')).json();
    EN=String(s.locale||'zh-TW').toLowerCase().startsWith('en');
    $('t_h1').textContent=L().h1;
    $('sleep_mode').value=s.sleep_mode||'calendar';
    $('clock_view').value=String(s.clock_view||0);
    $('power_profile').value=s.power_profile||'balanced';
    $('day_clk').value=s.day_include_clock?'1':'0';
    $('locale').value=s.locale||'zh-TW';
    $('tz').value=s.timezone||'Asia/Taipei';
    $('rot').value=s.rotate_sec||20;
    $('imu').value=s.imu_tap_wake?'1':'0';
    $('rot_mode').value=String(s.rot_mode||0);
    $('vad_auto').value=s.vad_auto_stop?'1':'0';
    $('home_lock').value=s.home_panel_lock?'1':'0';
    $('v_txt').value=s.voice_text_only?'1':'0';
    $('quiet_en').value=(s.quiet_enabled===false)?'0':'1';
    $('clk_qp').value=s.clock_quiet_pause?'1':'0';
    $('q_sh').value=(s.quiet_start_hour!==undefined)?s.quiet_start_hour:22;
    $('q_eh').value=(s.quiet_end_hour!==undefined)?s.quiet_end_hour:7;
    $('buz_en').value=(s.buzzer_enabled===false)?'0':'1';
    $('fast_sw').value=s.fast_switch?'1':'0';
    $('ap_hidden').value=s.ap_hidden?'1':'0';
    $('ap_ssid').value=s.ap_ssid||'';
    $('note_url').value=s.note_url||'';
    $('sync_url').value=s.ble_sync_url||'';
    $('qc').textContent=s.pending_queue||0;
    note((EN?'Online | Sleep: ':'裝置在線 | 休眠: ')+(s.sleep_mode==='image'?(EN?'Image':'自訂圖'):(EN?'Calendar':'日曆'))+' | Power: '+(s.power_profile||'balanced'));
    const [ms,wf,ha,stks,rd]=await Promise.all([
      fetch('/api/memos').then(r=>r.json()),
      fetch('/api/wifi').then(r=>r.json()),
      fetch('/api/ha-config').then(r=>r.json()),
      fetch('/api/stocks').then(r=>r.json()),
      fetch('/api/reader-settings').then(r=>r.json())
    ]);
    renderMemos(ms.memos||[]);
    renderWifis(wf.ssids||[]);
    $('ha_wth').value=ha.weather_entity||'';
    for(let i=0;i<6;i++){$('ha_l'+i).value=(ha.labels&&ha.labels[i])||'';$('ha_e'+i).value=(ha.entities&&ha.entities[i])||'';}
    for(let i=0;i<3;i++) $('ha_c'+i).value=(ha.spk_cmds&&ha.spk_cmds[i])||'';
    if(stks.pages){
      stks.pages.forEach((pg,p)=>{if(p<3){$('sp_t'+p).value=pg.title||'';$('sp_n'+p).value=pg.note||'';(pg.items||[]).forEach((it,i)=>{if(i<4){$('sp_c'+p+'_'+i).value=it.c||'';$('sp_m'+p+'_'+i).value=it.n||'';}});}});
    }
    if(rd.ok){
      $('r_fs').value=rd.fontSize??16; $('r_lh').value=String(rd.lineHeight??2); $('r_mg').value=rd.screenMargin??10;
      $('r_ori').value=String(rd.orientation??0); $('r_slp').value=rd.sleepTimeoutMinutes??10; $('r_sb').value=String(rd.sideButtonLayout??0);
      $('r_ep').value=String(rd.extraParagraphSpacing??0); $('r_aa').value=String(rd.textAntiAliasing??1); $('r_opds').value=rd.opdsDownloadFolder||'';
    }
    loadSdFiles();
  }catch(e){note(L().fail+e);}
}
async function saveCfg(){
  const rm=Number($('rot_mode').value);
  const qsh=Math.max(0,Math.min(23,Number($('q_sh').value)||22)), qeh=Math.max(0,Math.min(23,Number($('q_eh').value)||7));
  const body={sleep_mode:$('sleep_mode').value,clock_view:Number($('clock_view').value),power_profile:$('power_profile').value,day_include_clock:$('day_clk').value==='1',home_panel_lock:$('home_lock').value==='1',locale:$('locale').value,timezone:$('tz').value.trim(),rotate_sec:Number($('rot').value),imu_tap_wake:$('imu').value==='1',rot_mode:rm,flip_180:(rm===4),vad_auto_stop:$('vad_auto').value==='1',voice_text_only:$('v_txt').value==='1',quiet_enabled:$('quiet_en').value==='1',clock_quiet_pause:$('clk_qp').value==='1',quiet_start_hour:qsh,quiet_end_hour:qeh,buzzer_enabled:$('buz_en').value==='1',fast_switch:$('fast_sw').value==='1',ap_hidden:$('ap_hidden').value==='1',ap_ssid:$('ap_ssid').value.trim()};
  const pw=$('ap_pass').value.trim();
  if(pw.length>0){if(pw.length<8){note(EN?'Password must be >= 8 chars':'密碼須至少 8 碼');return;} body.ap_password=pw;}
  const r=await (await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)})).json();
  if(r.ok){$('ap_pass').value=''; note(L().saved); refresh();} else note(L().fail+(r.error||''));
}
async function resetApPin(){
  const r=await (await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ap_password_clear:true})})).json();
  note(r.ok?L().saved:(L().fail+(r.error||''))); refresh();
}
async function saveSrv(){
  const body={note_url:$('note_url').value.trim(),ble_sync_url:$('sync_url').value.trim()};
  const tok=$('note_tok').value.trim(); if(tok.length>0) body.note_token=tok;
  const r=await (await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)})).json();
  if(r.ok){$('note_tok').value=''; note(L().saved);} else note(L().fail+(r.error||''));
}
async function addWifi(){
  const ssid=$('w_ssid').value.trim(),pass=$('w_pass').value; if(!ssid){note('SSID required');return;}
  const r=await (await fetch('/api/wifi',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({action:'add',ssid,password:pass})})).json();
  if(r.ok){$('w_ssid').value='';$('w_pass').value='';note(L().saved);refresh();} else note(L().fail+(r.error||''));
}
async function delWifi(ssid){
  const r=await (await fetch('/api/wifi',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({action:'delete',ssid})})).json();
  note(r.ok?L().saved:(L().fail+(r.error||''))); refresh();
}
async function saveHa(){
  const labels=[],entities=[],spk_cmds=[];
  for(let i=0;i<6;i++){labels.push($('ha_l'+i).value.trim());entities.push($('ha_e'+i).value.trim());}
  for(let i=0;i<3;i++) spk_cmds.push($('ha_c'+i).value.trim());
  const r=await (await fetch('/api/ha-config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({weather_entity:$('ha_wth').value.trim(),labels,entities,spk_cmds})})).json();
  note(r.ok?L().saved:(L().fail+(r.error||'')));
}
function renderPreview(){
  if(!loadedImg)return;
  const land=$('art_ori').value==='land',W=land?800:480,H=land?480:800,cv=$('cv');
  cv.width=W; cv.height=H; const ctx=cv.getContext('2d');
  ctx.fillStyle='#fff'; ctx.fillRect(0,0,W,H);
  const sw=loadedImg.width,sh=loadedImg.height,s=($('fit').value==='crop')?Math.max(W/sw,H/sh):Math.min(W/sw,H/sh);
  const dw=sw*s,dh=sh*s; ctx.drawImage(loadedImg,(W-dw)/2,(H-dh)/2,dw,dh);
  const id=ctx.getImageData(0,0,W,H),d=id.data,g=new Float32Array(W*H),inv=$('inv').value==='1';
  for(let i=0;i<g.length;i++){let v=0.299*d[i*4]+0.587*d[i*4+1]+0.114*d[i*4+2]; g[i]=inv?(255-v):v;}
  for(let y=0;y<H;y++)for(let x=0;x<W;x++){
    const p=y*W+x,old=g[p],nv=old<128?0:255,err=old-nv; g[p]=nv;
    if(x+1<W)g[p+1]+=err*7/16;
    if(y+1<H){if(x>0)g[p+W-1]+=err*3/16; g[p+W]+=err*5/16; if(x+1<W)g[p+W+1]+=err/16;}
    d[p*4]=d[p*4+1]=d[p*4+2]=nv; d[p*4+3]=255;
  }
  ctx.putImageData(id,0,0); $('pv').src=cv.toDataURL('image/png');
}
$('f').onchange=e=>{
  const file=e.target.files[0]; if(!file)return;
  const img=new Image();
  img.onload=()=>{loadedImg=img; renderPreview();};
  img.src=URL.createObjectURL(file);
};
async function uploadArt(){
  if(!$('f').files[0]){note(L().pick);return;}
  renderPreview();
  await new Promise(r=>setTimeout(r,80));
  const land=$('art_ori').value==='land',W=land?800:480,H=land?480:800;
  const ctx=$('cv').getContext('2d'),d=ctx.getImageData(0,0,W,H).data,bin=new Uint8Array(48000);
  for(let py=0;py<480;py++){
    for(let px=0;px<800;px++){
      const sx=land?(799-px):(479-py), sy=land?(479-py):px;
      if(d[(sy*W+sx)*4]>=128) bin[py*100+(px>>3)]|=(0x80>>(px&7));
    }
  }
  const fd=new FormData(); fd.append('bin',new Blob([bin],{type:'application/octet-stream'}),'sleep_screen.bin');
  note(L().uploading);
  const r=await (await fetch('/api/sleep-image',{method:'POST',body:fd})).json();
  note(r.ok?L().upOk:(L().fail+(r.error||''))); refresh();
}
async function clearArt(){await fetch('/api/sleep-image/clear',{method:'POST'}); note(L().cleared); refresh();}
async function flushQ(){note(L().flushing); const r=await (await fetch('/api/queue/flush',{method:'POST'})).json(); note((EN?'Flushed ':'補傳完成: ')+(r.flushed||0)+(EN?', left ':', 剩餘 ')+(r.remaining||0)); refresh();}
refresh();
</script></body></html>)HTML";

struct Callbacks {
  bool (*connectSta)() = nullptr;
  void (*shutdownWifi)() = nullptr;
  int (*flushQueue)(int* outRemaining) = nullptr;
  void (*onPrefsUpdated)(const sticky_sd_bridge::Ota0Preferences& cfg) = nullptr;
  void (*beepFn)(uint16_t freq, uint16_t ms) = nullptr;
  void (*getStocksJson)(std::string& outJson) = nullptr;
  bool (*setStocksJson)(const std::string& inJson) = nullptr;
};

class WebStudioSession {
 public:
  bool active = false;

  bool start(freeink::FreeInkDisplay& display, sticky_gfx::Canvas& canvas,
             const sticky_sd_bridge::Ota0Preferences& curCfg, const Callbacks& cb) {
    cb_ = cb;
    cfg_ = curCfg;
    const auto& tr = sticky_i18n::trBundle();

    canvas.clear(true);
    const int cw = canvas.width();
    const int ch = canvas.height();
    const int bw = std::min(460, cw - 40);
    const int bx = (cw - bw) / 2;
    const int by = (ch - 260) / 2;
    canvas.drawRect(bx, by, bw, 260, 2, true);
    canvas.fillRect(bx, by, bw, 52, true);
    canvas.drawText(kFont26, bx + 16, by + 14, tr.title_web_studio, false, true);
    canvas.drawCenteredText(kFont20, cw / 2, by + 110, tr.msg_web_connecting, true);
    display.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);

    resolveApCredentials();
    staConnected_ = (cb_.connectSta != nullptr) ? cb_.connectSta() : false;
    WiFi.mode(staConnected_ ? WIFI_AP_STA : WIFI_AP);
    // Strict WPA2-PSK (>=8 chars) + optional hidden SSID (never open AP)
    WiFi.softAP(apSsid_, apPass_, 1, apHidden_ ? 1 : 0, 4);
    delay(120);

    staIp_[0] = '\0';
    if (staConnected_ && WiFi.status() == WL_CONNECTED) {
      snprintf(staIp_, sizeof(staIp_), "%s", WiFi.localIP().toString().c_str());
    }
    snprintf(apIp_, sizeof(apIp_), "%s", WiFi.softAPIP().toString().c_str());

    if (!server_) {
      server_.reset(new WebServer(80));
      registerRoutes();
    }
    server_->begin();
    active = true;
    startMs_ = millis();
    lastHttpMs_ = startMs_;
    dirtyScreen_ = true;
    renderScreen(display, canvas);
    return true;
  }

  bool tick(freeink::FreeInkDisplay& display, sticky_gfx::Canvas& canvas, InputManager& input,
            bool okShort, bool upPressed, bool downPressed, bool hasTap, int tapX, int tapY) {
    if (!active) return false;
    if (server_) server_->handleClient();

    const unsigned long now = millis();
    const bool exitTap = canvas.isLandscape()
                             ? (hasTap && tapX >= 20 && tapX <= 460 && tapY >= 380 && tapY <= 470)
                             : (hasTap && tapX >= 20 && tapX <= 460 && tapY >= 640 && tapY <= 780);
    if (okShort || upPressed || downPressed || exitTap) {
      if (cb_.beepFn) cb_.beepFn(1600, 30);
      stop();
      return false;
    }
    if ((now - lastHttpMs_) >= kStudioIdleTimeoutMs) {
      stop();
      return false;
    }
    if (dirtyScreen_) {
      renderScreen(display, canvas);
    }
    (void)input;
    return true;
  }

  void stop() {
    if (sdUploadFile_) {
      sdUploadFile_.close();
    }
    sdUploadMount_.reset();
    if (server_) {
      server_->stop();
      server_.reset();
    }
    uploadBuf_.reset();
    uploadLen_ = 0;
    WiFi.softAPdisconnect(true);
    if (cb_.shutdownWifi) cb_.shutdownWifi();
    active = false;
  }

 private:
  Callbacks cb_;
  sticky_sd_bridge::Ota0Preferences cfg_;
  std::unique_ptr<WebServer> server_;
  std::unique_ptr<uint8_t[]> uploadBuf_;
  size_t uploadLen_ = 0;
  bool uploadTooBig_ = false;
  std::unique_ptr<sticky_sd_bridge::ScopedSdMount> sdUploadMount_;
  File sdUploadFile_;
  bool sdUploadOk_ = false;
  bool staConnected_ = false;
  bool dirtyScreen_ = false;
  bool apHidden_ = false;
  unsigned long startMs_ = 0;
  unsigned long lastHttpMs_ = 0;
  char apSsid_[36] = "reTerminal-Sticky-Setup";
  char apPass_[68] = "";
  char staIp_[24] = "";
  char apIp_[24] = "192.168.4.1";

  void touchActivity() { lastHttpMs_ = millis(); }

  static std::string escapeWifiQr(const char* in) {
    std::string out;
    if (!in) return out;
    for (const char* p = in; *p; ++p) {
      if (*p == '\\' || *p == ';' || *p == ',' || *p == ':' || *p == '"') out += '\\';
      out += *p;
    }
    return out;
  }

  void generateEphemeralPin(char* dst, size_t dstSz) {
    static constexpr char kAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    constexpr size_t kLen = 8;
    const size_t n = std::min(kLen, dstSz - 1);
    for (size_t i = 0; i < n; ++i) {
      dst[i] = kAlphabet[esp_random() % (sizeof(kAlphabet) - 1)];
    }
    dst[n] = '\0';
  }

  void resolveApCredentials() {
    char nvsSsid[36] = "";
    char nvsPass[68] = "";
    sticky_prefs::getApSsid(nvsSsid, sizeof(nvsSsid));
    sticky_prefs::getApPassword(nvsPass, sizeof(nvsPass));

    if (!sticky_time::isPlaceholderOrEmpty(cfg_.apSsid)) {
      snprintf(apSsid_, sizeof(apSsid_), "%s", cfg_.apSsid);
    } else if (!sticky_time::isPlaceholderOrEmpty(nvsSsid)) {
      snprintf(apSsid_, sizeof(apSsid_), "%s", nvsSsid);
    } else if (!sticky_time::isPlaceholderOrEmpty(STICKY_AP_SSID)) {
      snprintf(apSsid_, sizeof(apSsid_), "%s", STICKY_AP_SSID);
    } else {
      snprintf(apSsid_, sizeof(apSsid_), "%s", "reTerminal-Sticky-Setup");
    }

    if (!sticky_time::isPlaceholderOrEmpty(cfg_.apPassword) && strlen(cfg_.apPassword) >= 8) {
      snprintf(apPass_, sizeof(apPass_), "%s", cfg_.apPassword);
    } else if (!sticky_time::isPlaceholderOrEmpty(nvsPass) && strlen(nvsPass) >= 8) {
      snprintf(apPass_, sizeof(apPass_), "%s", nvsPass);
    } else if (!sticky_time::isPlaceholderOrEmpty(STICKY_AP_PASSWORD) && strlen(STICKY_AP_PASSWORD) >= 8) {
      snprintf(apPass_, sizeof(apPass_), "%s", STICKY_AP_PASSWORD);
    } else {
      generateEphemeralPin(apPass_, sizeof(apPass_));
    }

    apHidden_ = cfg_.apHidden || sticky_prefs::getApHidden() || (STICKY_AP_HIDDEN != 0);
  }

  void drawWifiQr(sticky_gfx::Canvas& canvas, int centerX, int topY, int maxBoxPx) const {
    const std::string payload = "WIFI:T:WPA;S:" + escapeWifiQr(apSsid_) + ";P:" + escapeWifiQr(apPass_) +
                                ";H:" + std::string(apHidden_ ? "true" : "false") + ";;";
    sticky_qr::QrMatrix qr;
    if (!sticky_qr::encodeText(payload.c_str(), qr) || qr.size <= 0) return;

    const int quiet = 2;
    const int totalMods = qr.size + quiet * 2;
    const int scale = std::max(2, maxBoxPx / totalMods);
    const int boxPx = totalMods * scale;
    const int x0 = centerX - boxPx / 2;
    const int y0 = topY;

    canvas.fillRect(x0, y0, boxPx, boxPx, false);
    canvas.drawRect(x0 - 2, y0 - 2, boxPx + 4, boxPx + 4, 1, true);
    for (int my = 0; my < qr.size; ++my) {
      for (int mx = 0; mx < qr.size; ++mx) {
        if (qr.get(mx, my)) {
          canvas.fillRect(x0 + (mx + quiet) * scale, y0 + (my + quiet) * scale, scale, scale, true);
        }
      }
    }
  }

  void renderScreen(freeink::FreeInkDisplay& display, sticky_gfx::Canvas& canvas) {
    const auto& tr = sticky_i18n::trBundle();
    canvas.clear(true);
    char line[96];
    if (!canvas.isLandscape()) {
      canvas.drawRect(20, 24, 440, 622, 2, true);
      canvas.fillRect(20, 24, 440, 52, true);
      canvas.drawText(kFont26, 36, 36, tr.title_web_studio, false, true);

      int y = 92;
      snprintf(line, sizeof(line), "AP: %s %s", apSsid_, apHidden_ ? tr.lbl_ap_hidden_tag : "");
      canvas.drawText(kFont20, 36, y, line, true, true);
      y += 30;
      snprintf(line, sizeof(line), tr.lbl_ap_pass_fmt, apPass_);
      canvas.drawText(kFont26, 36, y, line, true, true);
      y += 38;
      snprintf(line, sizeof(line), "URL: http://%s/", apIp_);
      canvas.drawText(kFont20, 36, y, line, true);
      y += 28;

      if (staIp_[0] != '\0') {
        snprintf(line, sizeof(line), "LAN: http://%s/", staIp_);
        canvas.drawText(kFont20, 36, y, line, true, true);
        y += 30;
      } else {
        canvas.drawText(kFont20, 36, y, tr.lbl_wifi_disc, true);
        y += 30;
      }

      canvas.drawHLine(36, y + 2, 408, 1, true);
      y += 14;
      drawWifiQr(canvas, 240, y, 224);
      y += 238;
      canvas.drawCenteredText(kFont20, 240, y, tr.msg_ap_scan_qr, true);

      canvas.fillRect(24, 668, 432, 76, true);
      canvas.drawCenteredText(kFont26, 240, 690, tr.btn_web_exit, false, true);
    } else {
      canvas.drawRect(20, 20, 760, 440, 2, true);
      canvas.fillRect(20, 20, 760, 52, true);
      canvas.drawText(kFont26, 36, 32, tr.title_web_studio, false, true);

      int y = 94;
      snprintf(line, sizeof(line), "AP: %s %s", apSsid_, apHidden_ ? tr.lbl_ap_hidden_tag : "");
      canvas.drawText(kFont20, 36, y, line, true, true, 430);
      y += 36;
      snprintf(line, sizeof(line), tr.lbl_ap_pass_fmt, apPass_);
      canvas.drawText(kFont26, 36, y, line, true, true, 430);
      y += 42;
      snprintf(line, sizeof(line), "URL: http://%s/", apIp_);
      canvas.drawText(kFont20, 36, y, line, true);
      y += 34;
      if (staIp_[0] != '\0') {
        snprintf(line, sizeof(line), "LAN: http://%s/", staIp_);
        canvas.drawText(kFont20, 36, y, line, true, true, 430);
      } else {
        canvas.drawText(kFont20, 36, y, tr.lbl_wifi_disc, true);
      }

      canvas.drawVLine(486, 86, 356, 1, true);
      drawWifiQr(canvas, 634, 102, 232);
      canvas.drawCenteredText(kFont20, 634, 352, tr.msg_ap_scan_qr, true);

      canvas.fillRect(32, 386, 434, 64, true);
      canvas.drawCenteredText(kFont26, 249, 404, tr.btn_web_exit, false, true);
    }

    display.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
    dirtyScreen_ = false;
  }

  void registerRoutes() {
    server_->on("/", HTTP_GET, [this]() {
      touchActivity();
      server_->send_P(200, "text/html; charset=utf-8", kStudioHtml);
    });

    server_->on("/api/state", HTTP_GET, [this]() {
      touchActivity();
      JsonDocument doc;
      doc["ok"] = true;
      doc["sleep_mode"] = (cfg_.sleepMode == 1) ? "image" : "calendar";
      doc["clock_view"] = cfg_.clockView;
      doc["power_profile"] = sticky_prefs::powerProfileCode(
          static_cast<sticky_prefs::PowerProfile>(cfg_.powerProfile));
      doc["day_include_clock"] = cfg_.dayIncludeClock;
      doc["rotate_sec"] = cfg_.rotateSec;
      doc["imu_tap_wake"] = cfg_.imuTapWake;
      doc["rot_mode"] = cfg_.rotMode;
      doc["active_rot"] = cfg_.activeRot;
      doc["flip_180"] = cfg_.flip180;
      doc["vad_auto_stop"] = cfg_.vadAutoStop;
      doc["home_panel_lock"] = sticky_prefs::getHomePanelLock();
      doc["voice_text_only"] = sticky_prefs::getVoiceTextOnly();
      doc["quiet_enabled"] = cfg_.quietEnabled;
      doc["clock_quiet_pause"] = cfg_.clockQuietPause;
      doc["quiet_start_hour"] = cfg_.quietStartHour;
      doc["quiet_end_hour"] = cfg_.quietEndHour;
      doc["buzzer_enabled"] = cfg_.buzzerEnabled;
      doc["fast_switch"] = cfg_.fastSwitch;
      doc["ap_hidden"] = apHidden_;
      doc["ap_ssid"] = apSsid_;
      doc["note_url"] = cfg_.noteUrl;
      doc["ble_sync_url"] = cfg_.bleSyncUrl;
      doc["locale"] = cfg_.locale[0] ? cfg_.locale : sticky_i18n::localeCode(sticky_i18n::activeLocale());
      doc["timezone"] = cfg_.timezone[0] ? cfg_.timezone : "Asia/Taipei";
      doc["pending_queue"] = sticky_sd_bridge::countQueuedWavs();
      doc["has_sleep_img"] = sticky_sleep_image::hasValidFlashImage();
      std::string out;
      serializeJson(doc, out);
      server_->send(200, "application/json", out.c_str());
    });

    server_->on("/api/memos", HTTP_GET, [this]() {
      touchActivity();
      std::vector<sticky_sd_bridge::MemoItem> items;
      sticky_sd_bridge::loadMemosList(items, 20);
      JsonDocument doc;
      doc["ok"] = true;
      JsonArray arr = doc["memos"].to<JsonArray>();
      for (const auto& m : items) {
        JsonObject o = arr.add<JsonObject>();
        o["id"] = m.id;
        o["ts"] = m.ts;
        o["title"] = m.title;
        o["body"] = m.body;
        o["uploaded"] = m.uploaded;
      }
      std::string out;
      serializeJson(doc, out);
      server_->send(200, "application/json", out.c_str());
    });

    server_->on("/api/config", HTTP_POST, [this]() {
      touchActivity();
      JsonDocument doc;
      if (deserializeJson(doc, server_->arg("plain")) != DeserializationError::Ok) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
        return;
      }
      if (doc["sleep_mode"].is<const char*>()) {
        const char* sm = doc["sleep_mode"] | "calendar";
        cfg_.sleepMode = (strcmp(sm, "image") == 0 || strcmp(sm, "custom") == 0) ? 1 : 0;
      }
      if (!doc["clock_view"].isNull()) {
        cfg_.clockView = ((doc["clock_view"] | 0) == 1) ? 1 : 0;
      }
      if (doc["power_profile"].is<const char*>()) {
        cfg_.powerProfile = static_cast<uint8_t>(
            sticky_prefs::parsePowerProfile(doc["power_profile"] | "balanced"));
      }
      if (!doc["day_include_clock"].isNull()) {
        cfg_.dayIncludeClock = doc["day_include_clock"] | false;
      }
      if (!doc["rotate_sec"].isNull()) {
        cfg_.rotateSec = static_cast<uint16_t>(std::max<int>(10, std::min<int>(600, doc["rotate_sec"] | 20)));
      }
      if (!doc["imu_tap_wake"].isNull()) {
        cfg_.imuTapWake = doc["imu_tap_wake"] | false;
      }
      if (!doc["rot_mode"].isNull()) {
        const int rm = doc["rot_mode"] | 0;
        cfg_.rotMode = static_cast<uint8_t>((rm >= 0 && rm <= 5) ? rm : 0);
        sticky_prefs::setRotationMode(static_cast<sticky_prefs::RotationMode>(cfg_.rotMode));
        if (cfg_.rotMode >= 2 && cfg_.rotMode <= 5) {
          cfg_.activeRot = static_cast<uint8_t>(cfg_.rotMode - 2);
          cfg_.flip180 = (cfg_.activeRot == 2);
          sticky_prefs::setActiveRot(cfg_.activeRot);
        }
      } else if (!doc["flip_180"].isNull()) {
        cfg_.flip180 = doc["flip_180"] | false;
        cfg_.activeRot = cfg_.flip180 ? 2 : 0;
        sticky_prefs::setActiveRot(cfg_.activeRot);
      }
      if (!doc["vad_auto_stop"].isNull()) {
        cfg_.vadAutoStop = doc["vad_auto_stop"] | false;
        sticky_prefs::setVadAutoStop(cfg_.vadAutoStop);
      }
      if (!doc["home_panel_lock"].isNull()) {
        sticky_prefs::setHomePanelLock(doc["home_panel_lock"] | false);
      }
      if (!doc["voice_text_only"].isNull()) {
        sticky_prefs::setVoiceTextOnly(doc["voice_text_only"] | false);
      }
      if (!doc["quiet_enabled"].isNull()) {
        cfg_.quietEnabled = doc["quiet_enabled"] | true;
        sticky_prefs::setQuietEnabled(cfg_.quietEnabled);
      }
      if (!doc["clock_quiet_pause"].isNull()) {
        cfg_.clockQuietPause = doc["clock_quiet_pause"] | false;
        sticky_prefs::setClockQuietPause(cfg_.clockQuietPause);
      }
      if (!doc["quiet_start_hour"].isNull() || !doc["quiet_end_hour"].isNull()) {
        const uint8_t qs = static_cast<uint8_t>((doc["quiet_start_hour"] | cfg_.quietStartHour) % 24);
        const uint8_t qe = static_cast<uint8_t>((doc["quiet_end_hour"] | cfg_.quietEndHour) % 24);
        cfg_.quietStartHour = qs;
        cfg_.quietEndHour = qe;
        sticky_prefs::setQuietHours(qs, qe);
      }
      if (!doc["buzzer_enabled"].isNull()) {
        cfg_.buzzerEnabled = doc["buzzer_enabled"] | true;
        sticky_prefs::setBuzzerEnabled(cfg_.buzzerEnabled);
      }
      if (!doc["fast_switch"].isNull()) {
        cfg_.fastSwitch = doc["fast_switch"] | false;
        sticky_prefs::setFastSwitch(cfg_.fastSwitch);
      }
      if (!doc["ap_hidden"].isNull()) {
        cfg_.apHidden = doc["ap_hidden"] | false;
        apHidden_ = cfg_.apHidden;
        sticky_prefs::setApHidden(cfg_.apHidden);
      }
      if (doc["ap_ssid"].is<const char*>()) {
        const char* ss = doc["ap_ssid"] | "";
        if (strlen(ss) >= 1 && strlen(ss) <= 31) {
          snprintf(cfg_.apSsid, sizeof(cfg_.apSsid), "%s", ss);
          snprintf(apSsid_, sizeof(apSsid_), "%s", ss);
          sticky_prefs::setApSsid(cfg_.apSsid);
        }
      }
      if (doc["ap_password_clear"] | false) {
        cfg_.apPassword[0] = '\0';
        sticky_prefs::setApPassword("");
      } else if (doc["ap_password"].is<const char*>()) {
        const char* pw = doc["ap_password"] | "";
        if (strlen(pw) >= 8 && strlen(pw) <= 63) {
          snprintf(cfg_.apPassword, sizeof(cfg_.apPassword), "%s", pw);
          sticky_prefs::setApPassword(cfg_.apPassword);
        }
      }
      if (doc["note_url"].is<const char*>()) {
        snprintf(cfg_.noteUrl, sizeof(cfg_.noteUrl), "%s", doc["note_url"] | "");
        sticky_prefs::setNoteUrl(cfg_.noteUrl);
      }
      if (doc["ble_sync_url"].is<const char*>()) {
        snprintf(cfg_.bleSyncUrl, sizeof(cfg_.bleSyncUrl), "%s", doc["ble_sync_url"] | "");
        sticky_prefs::setSyncUrl(cfg_.bleSyncUrl);
      }
      if (doc["note_token"].is<const char*>()) {
        const char* tk = doc["note_token"] | "";
        if (tk[0] != '\0') {
          snprintf(cfg_.noteToken, sizeof(cfg_.noteToken), "%s", tk);
          sticky_prefs::setNoteToken(cfg_.noteToken);
        }
      }
      if (doc["locale"].is<const char*>()) {
        snprintf(cfg_.locale, sizeof(cfg_.locale), "%s", doc["locale"] | "zh-TW");
      }
      if (doc["timezone"].is<const char*>()) {
        snprintf(cfg_.timezone, sizeof(cfg_.timezone), "%s", doc["timezone"] | "Asia/Taipei");
      }

      sticky_prefs::setSleepMode(cfg_.sleepMode == 1 ? sticky_prefs::SleepMode::CustomImage
                                                     : sticky_prefs::SleepMode::Calendar);
      sticky_prefs::setClockViewMode(cfg_.clockView == 1 ? sticky_prefs::ClockViewMode::MemoView
                                                         : sticky_prefs::ClockViewMode::PureClock);
      sticky_prefs::setPowerProfile(static_cast<sticky_prefs::PowerProfile>(cfg_.powerProfile));
      sticky_prefs::setDayIncludeClock(cfg_.dayIncludeClock);
      sticky_prefs::setClockQuietPause(cfg_.clockQuietPause);
      sticky_prefs::setQuietHours(cfg_.quietStartHour, cfg_.quietEndHour);
      cfg_.prefsRev = sticky_prefs::bumpPrefsRev();
      sticky_sd_bridge::saveOta0Preferences(cfg_);
      if (cb_.onPrefsUpdated) cb_.onPrefsUpdated(cfg_);
      dirtyScreen_ = true;
      server_->send(200, "application/json", "{\"ok\":true}");
    });

    server_->on(
        "/api/sleep-image", HTTP_POST,
        [this]() {
          touchActivity();
          if (uploadTooBig_ || uploadLen_ != kSleepBinBytes || !uploadBuf_) {
            uploadBuf_.reset();
            uploadLen_ = 0;
            server_->send(400, "application/json", "{\"ok\":false,\"error\":\"need 48000 bytes\"}");
            return;
          }
          sticky_sd_bridge::writeBinaryExact(sticky_sleep_image::kSdSleepBinPath, uploadBuf_.get(), kSleepBinBytes);
          sticky_sleep_image::saveToFlash(uploadBuf_.get(), sticky_sleep_image::kFlagOriginSd);
          uploadBuf_.reset();
          uploadLen_ = 0;
          cfg_.sleepMode = 1;
          sticky_sd_bridge::saveOta0Preferences(cfg_);
          sticky_prefs::setSleepMode(sticky_prefs::SleepMode::CustomImage);
          if (cb_.onPrefsUpdated) cb_.onPrefsUpdated(cfg_);
          dirtyScreen_ = true;
          server_->send(200, "application/json", "{\"ok\":true}");
        },
        [this]() {
          HTTPUpload& up = server_->upload();
          touchActivity();
          if (up.status == UPLOAD_FILE_START) {
            uploadBuf_.reset(static_cast<uint8_t*>(
                heap_caps_malloc(kSleepBinBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
            if (!uploadBuf_) uploadBuf_.reset(new (std::nothrow) uint8_t[kSleepBinBytes]);
            uploadLen_ = 0;
            uploadTooBig_ = !uploadBuf_;
          } else if (up.status == UPLOAD_FILE_WRITE) {
            if (!uploadTooBig_ && uploadBuf_) {
              if (uploadLen_ + up.currentSize > kSleepBinBytes) {
                uploadTooBig_ = true;
              } else {
                memcpy(uploadBuf_.get() + uploadLen_, up.buf, up.currentSize);
                uploadLen_ += up.currentSize;
              }
            }
          }
        });

    server_->on("/api/sleep-image/clear", HTTP_POST, [this]() {
      touchActivity();
      sticky_sd_bridge::removeFileIfExists(sticky_sleep_image::kSdSleepBinPath);
      sticky_sleep_image::clearFlash();
      cfg_.sleepMode = 0;
      sticky_sd_bridge::saveOta0Preferences(cfg_);
      sticky_prefs::setSleepMode(sticky_prefs::SleepMode::Calendar);
      if (cb_.onPrefsUpdated) cb_.onPrefsUpdated(cfg_);
      dirtyScreen_ = true;
      server_->send(200, "application/json", "{\"ok\":true}");
    });

    server_->on("/api/memo/update", HTTP_POST, [this]() {
      touchActivity();
      JsonDocument doc;
      if (deserializeJson(doc, server_->arg("plain")) != DeserializationError::Ok) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
        return;
      }
      const bool ok = sticky_sd_bridge::updateMemoOnSd(
          doc["id"] | "", doc["title"] | "", doc["body"] | "");
      server_->send(ok ? 200 : 404, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"not found\"}");
    });

    server_->on("/api/memo/delete", HTTP_POST, [this]() {
      touchActivity();
      JsonDocument doc;
      if (deserializeJson(doc, server_->arg("plain")) != DeserializationError::Ok) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
        return;
      }
      const bool ok = sticky_sd_bridge::deleteMemoOnSd(doc["id"] | "");
      server_->send(ok ? 200 : 404, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"not found\"}");
    });

    server_->on("/api/wifi", HTTP_GET, [this]() {
      touchActivity();
      std::vector<std::pair<std::string, std::string>> profiles;
      sticky_sd_bridge::loadWifiProfiles(profiles);
      JsonDocument doc;
      doc["ok"] = true;
      JsonArray arr = doc["ssids"].to<JsonArray>();
      for (const auto& p : profiles) arr.add(p.first);
      std::string out;
      serializeJson(doc, out);
      server_->send(200, "application/json", out.c_str());
    });

    server_->on("/api/wifi", HTTP_POST, [this]() {
      touchActivity();
      JsonDocument doc;
      if (deserializeJson(doc, server_->arg("plain")) != DeserializationError::Ok) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
        return;
      }
      const char* act = doc["action"] | "";
      const char* ssid = doc["ssid"] | "";
      if (ssid[0] == '\0') {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"empty ssid\"}");
        return;
      }
      std::vector<std::pair<std::string, std::string>> profiles;
      sticky_sd_bridge::loadWifiProfiles(profiles);
      if (strcmp(act, "delete") == 0) {
        profiles.erase(
            std::remove_if(profiles.begin(), profiles.end(),
                           [ssid](const auto& p) { return p.first == ssid; }),
            profiles.end());
      } else {
        const char* pass = doc["password"] | "";
        bool updated = false;
        for (auto& p : profiles) {
          if (p.first == ssid) {
            p.second = pass;
            updated = true;
            break;
          }
        }
        if (!updated && profiles.size() < 8) {
          profiles.emplace_back(ssid, pass);
        }
      }
      const bool ok = sticky_sd_bridge::saveWifiProfiles(profiles);
      server_->send(ok ? 200 : 500, "application/json",
                    ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"sd write failed\"}");
    });

    server_->on("/api/ha-config", HTTP_GET, [this]() {
      touchActivity();
      JsonDocument doc;
      doc["ok"] = true;
      char buf[64] = "";
      sticky_prefs::getHaWeatherEntity(buf, sizeof(buf));
      doc["weather_entity"] = buf;
      JsonArray lbls = doc["labels"].to<JsonArray>();
      JsonArray ents = doc["entities"].to<JsonArray>();
      for (int i = 0; i < 6; ++i) {
        buf[0] = '\0';
        sticky_prefs::getHaDevLabel(i, buf, sizeof(buf));
        lbls.add(buf);
        buf[0] = '\0';
        sticky_prefs::getHaDevEntity(i, buf, sizeof(buf));
        ents.add(buf);
      }
      JsonArray cmds = doc["spk_cmds"].to<JsonArray>();
      for (int i = 0; i < 3; ++i) {
        buf[0] = '\0';
        sticky_prefs::getHaSpkCmd(i, buf, sizeof(buf));
        cmds.add(buf);
      }
      std::string out;
      serializeJson(doc, out);
      server_->send(200, "application/json", out.c_str());
    });

    server_->on("/api/ha-config", HTTP_POST, [this]() {
      touchActivity();
      JsonDocument doc;
      if (deserializeJson(doc, server_->arg("plain")) != DeserializationError::Ok) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
        return;
      }
      if (doc["weather_entity"].is<const char*>()) {
        sticky_prefs::setHaWeatherEntity(doc["weather_entity"] | "");
      }
      if (doc["labels"].is<JsonArrayConst>()) {
        int i = 0;
        for (JsonVariantConst v : doc["labels"].as<JsonArrayConst>()) {
          if (i >= 6) break;
          sticky_prefs::setHaDevLabel(i++, v | "");
        }
      }
      if (doc["entities"].is<JsonArrayConst>()) {
        int i = 0;
        for (JsonVariantConst v : doc["entities"].as<JsonArrayConst>()) {
          if (i >= 6) break;
          sticky_prefs::setHaDevEntity(i++, v | "");
        }
      }
      if (doc["spk_cmds"].is<JsonArrayConst>()) {
        int i = 0;
        for (JsonVariantConst v : doc["spk_cmds"].as<JsonArrayConst>()) {
          if (i >= 3) break;
          sticky_prefs::setHaSpkCmd(i++, v | "");
        }
      }
      server_->send(200, "application/json", "{\"ok\":true}");
    });

    server_->on("/api/queue/flush", HTTP_POST, [this]() {
      touchActivity();
      int rem = sticky_sd_bridge::countQueuedWavs();
      int flushed = (cb_.flushQueue && staConnected_) ? cb_.flushQueue(&rem) : 0;
      JsonDocument doc;
      doc["ok"] = true;
      doc["flushed"] = flushed;
      doc["remaining"] = rem;
      std::string out;
      serializeJson(doc, out);
      dirtyScreen_ = true;
      server_->send(200, "application/json", out.c_str());
    });

    server_->on("/api/stocks", HTTP_GET, [this]() {
      touchActivity();
      if (!cb_.getStocksJson) {
        server_->send(200, "application/json", "{\"pages\":[]}");
        return;
      }
      std::string out;
      cb_.getStocksJson(out);
      server_->send(200, "application/json", out.c_str());
    });

    server_->on("/api/stocks", HTTP_POST, [this]() {
      touchActivity();
      const bool ok = cb_.setStocksJson && cb_.setStocksJson(server_->arg("plain").c_str());
      dirtyScreen_ = true;
      server_->send(ok ? 200 : 400, "application/json",
                    ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"invalid stock json\"}");
    });

    server_->on("/api/reader-settings", HTTP_GET, [this]() {
      touchActivity();
      JsonDocument doc;
      std::string raw;
      if (sticky_sd_bridge::readTextFile("/.crosspoint/settings.json", raw, 16384)) {
        deserializeJson(doc, raw);
      }
      doc["ok"] = true;
      if (doc["fontSize"].isNull()) doc["fontSize"] = 16;
      if (doc["lineHeight"].isNull()) doc["lineHeight"] = 2;
      if (doc["screenMargin"].isNull()) doc["screenMargin"] = 10;
      if (doc["orientation"].isNull()) doc["orientation"] = 0;
      if (doc["sleepTimeoutMinutes"].isNull()) doc["sleepTimeoutMinutes"] = 10;
      if (doc["sideButtonLayout"].isNull()) doc["sideButtonLayout"] = 0;
      if (doc["extraParagraphSpacing"].isNull()) doc["extraParagraphSpacing"] = 0;
      if (doc["textAntiAliasing"].isNull()) doc["textAntiAliasing"] = 1;
      if (doc["opdsDownloadFolder"].isNull()) doc["opdsDownloadFolder"] = "/books";
      std::string out;
      serializeJson(doc, out);
      server_->send(200, "application/json", out.c_str());
    });

    server_->on("/api/reader-settings", HTTP_POST, [this]() {
      touchActivity();
      JsonDocument patch;
      if (deserializeJson(patch, server_->arg("plain")) != DeserializationError::Ok) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
        return;
      }
      JsonDocument doc;
      std::string raw;
      if (sticky_sd_bridge::readTextFile("/.crosspoint/settings.json", raw, 16384)) {
        deserializeJson(doc, raw);
      }
      static constexpr const char* kKeys[] = {
          "fontSize", "lineHeight", "screenMargin", "orientation",
          "sleepTimeoutMinutes", "sideButtonLayout", "extraParagraphSpacing", "textAntiAliasing"};
      for (const char* k : kKeys) {
        if (!patch[k].isNull()) doc[k] = patch[k].as<int>();
      }
      if (patch["opdsDownloadFolder"].is<const char*>()) {
        doc["opdsDownloadFolder"] = patch["opdsDownloadFolder"] | "";
      }
      doc.remove("ok");
      sticky_sd_bridge::ensureDirPath("/.crosspoint");
      std::string out;
      serializeJsonPretty(doc, out);
      const bool ok = sticky_sd_bridge::writeTextFile("/.crosspoint/settings.json", out.c_str(), out.size());
      server_->send(ok ? 200 : 500, "application/json",
                    ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"sd write failed\"}");
    });

    server_->on("/api/sd/files", HTTP_GET, [this]() {
      touchActivity();
      String dir = server_->hasArg("dir") ? server_->arg("dir") : "/books";
      if (!dir.startsWith("/") || dir.indexOf("..") >= 0) dir = "/books";
      std::vector<sticky_sd_bridge::SdDirEntry> entries;
      const bool ok = sticky_sd_bridge::listDirectory(dir.c_str(), entries, 80);
      JsonDocument doc;
      doc["ok"] = ok;
      doc["dir"] = dir;
      JsonArray arr = doc["entries"].to<JsonArray>();
      for (const auto& e : entries) {
        JsonObject o = arr.add<JsonObject>();
        o["name"] = e.name;
        o["size"] = e.size;
        o["dir"] = e.isDir;
      }
      std::string out;
      serializeJson(doc, out);
      server_->send(ok ? 200 : 500, "application/json", out.c_str());
    });

    server_->on(
        "/api/sd/upload", HTTP_POST,
        [this]() {
          touchActivity();
          if (sdUploadFile_) sdUploadFile_.close();
          sdUploadMount_.reset();
          const bool ok = sdUploadOk_;
          sdUploadOk_ = false;
          server_->send(ok ? 200 : 500, "application/json",
                        ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"sd upload failed\"}");
        },
        [this]() {
          HTTPUpload& up = server_->upload();
          touchActivity();
          if (up.status == UPLOAD_FILE_START) {
            if (sdUploadFile_) sdUploadFile_.close();
            sdUploadMount_.reset();
            sdUploadOk_ = false;
            String dir = server_->hasArg("dir") ? server_->arg("dir") : "/books";
            if (!dir.startsWith("/") || dir.indexOf("..") >= 0) dir = "/books";
            String fname = up.filename;
            const int slash = fname.lastIndexOf('/');
            if (slash >= 0) fname = fname.substring(slash + 1);
            const int bslash = fname.lastIndexOf('\\');
            if (bslash >= 0) fname = fname.substring(bslash + 1);
            if (fname.isEmpty() || fname.indexOf("..") >= 0) return;
            if (!sticky_sd_bridge::ensureDirPath(dir.c_str())) return;
            sdUploadMount_.reset(new sticky_sd_bridge::ScopedSdMount());
            if (!sdUploadMount_->ok()) {
              sdUploadMount_.reset();
              return;
            }
            String fullPath = (dir == "/") ? ("/" + fname) : (dir + "/" + fname);
            sdUploadFile_ = SD.open(fullPath.c_str(), FILE_WRITE);
            sdUploadOk_ = static_cast<bool>(sdUploadFile_);
          } else if (up.status == UPLOAD_FILE_WRITE) {
            if (sdUploadOk_ && sdUploadFile_ && up.currentSize > 0) {
              if (sdUploadFile_.write(up.buf, up.currentSize) != up.currentSize) {
                sdUploadOk_ = false;
              }
            }
          } else if (up.status == UPLOAD_FILE_END || up.status == UPLOAD_FILE_ABORTED) {
            if (sdUploadFile_) sdUploadFile_.close();
            sdUploadMount_.reset();
            if (up.status == UPLOAD_FILE_ABORTED) sdUploadOk_ = false;
          }
        });

    server_->on("/api/sd/delete", HTTP_POST, [this]() {
      touchActivity();
      JsonDocument doc;
      if (deserializeJson(doc, server_->arg("plain")) != DeserializationError::Ok) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
        return;
      }
      const char* p = doc["path"] | "";
      const bool ok = sticky_sd_bridge::deleteSdPath(p);
      server_->send(ok ? 200 : 400, "application/json",
                    ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"delete failed\"}");
    });
  }
};

}  // namespace sticky_web_studio
