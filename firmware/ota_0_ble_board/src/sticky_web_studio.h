#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <FreeInkDisplay.h>
#include <InputManager.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <NimBLEDevice.h>
#include <esp_ota_ops.h>
#include <esp_random.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "sticky_board.h"
#include "sticky_gfx.h"
#include "sticky_i18n.h"
#include "sticky_photo_clock.h"
#include "sticky_preferences.h"
#include "sticky_qr.h"
#include "sticky_sd_bridge.h"
#include "sticky_sleep_image.h"
#include <Wire.h>
#include <sys/time.h>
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
static constexpr size_t kSleepGray4Bytes = 96000u;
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
  <div><label id="t_fs">系統轉場</label><select id="fast_sw"><option value="0">開</option><option value="1">關</option></select></div>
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
<button id="b_rpin" class="sec" onclick="resetApPin()">重設回隨機 PIN</button>
<button class="sec" onclick="syncPhoneTime()">🕒 同步手機時間至裝置</button>
<button class="sec" onclick="clearBleBonds()">🔐 清除已綁定藍芽裝置</button>
<button class="sec" onclick="factoryReset()">♻️ 恢復出廠預設設定</button>
<div id="about_bar" class="small" style="margin-top:8px">韌體版本：v2.9.0 ｜ 90% 智慧護電池：啟用中</div></div>
</div>

<div class="pane" id="p_board">
<div class="card"><h2 id="t_brd">時鐘與看板設定</h2>
<div class="row">
  <div><label id="t_sm">休眠關機畫面</label><select id="sleep_mode"><option value="calendar">萬年日曆</option><option value="image">自訂圖片</option></select></div>
  <div><label id="t_cv">時鐘頁預設</label><select id="clock_view"><option value="0">純設計時鐘</option><option value="1">語音備忘錄</option></select></div>
  <div><label id="t_cs">時鐘中景插畫</label><select id="clk_scene"><option value="0">內建北歐木屋 (極速省電)</option><option value="1">SD 自訂插畫 (/sticky/clock_scene.bin)</option><option value="2">4 灰階相框腕錶輪播 (SD 相簿)</option></select></div>
</div>
<div class="row">
  <div><label>輪播規則 (假日與開盤)</label><select id="car_mode"><option value="0">僅開盤日盤中輪播 (週六日/假日固定)</option><option value="1">插電全天候自動輪播</option><option value="2">關閉輪播 (固定停留於目前頁)</option></select></div>
  <div><label>開機預設首頁</label><select id="def_pg"><option value="0">頁 0：時鐘 / 相框</option><option value="1">頁 1：股市看板 1</option><option value="2">頁 2：股市看板 2</option><option value="3">頁 3：股市看板 3</option></select></div>
  <div><label id="t_dc">輪播包含時鐘頁</label><select id="day_clk"><option value="0">否</option><option value="1">是</option></select></div>
</div>
<div class="row">
  <div><label id="t_rot">輪播秒數</label><input id="rot" type="number" min="10" max="600" value="20"></div>
  <div><label>時制 (12H/24H)</label><select id="use_12h"><option value="0">24 小時制</option><option value="1">12 小時制</option></select></div>
  <div><label>時鐘 4G 全清頻率</label><select id="clk_scrub"><option value="10">每 10 分鐘 (高對比)</option><option value="30">每 30 分鐘</option><option value="60">每整點 (極致無閃)</option></select></div>
</div>
<div class="row">
  <div><label>溫度單位</label><select id="tmp_f"><option value="0">攝氏 (°C)</option><option value="1">華氏 (°F)</option></select></div>
  <div><label>插電溫度補償 (°C)</label><input id="th_comp" type="number" step="0.1" min="-5.0" max="2.0" value="-1.8"></div>
  <div><label>翻面朝下快速休眠</label><select id="fd_slp"><option value="1">開啟</option><option value="0">關閉</option></select></div>
</div>
<div class="row">
  <div><label>緯度 (日出日落)</label><input id="lat_deg" type="number" step="0.0001" value="25.0330"></div>
  <div><label>經度 (日出日落)</label><input id="lon_deg" type="number" step="0.0001" value="121.5654"></div>
  <div><label>低電量保護門檻</label><select id="lb_pct"><option value="5">5% (預設)</option><option value="10">10%</option><option value="15">15%</option></select></div>
</div>
<div class="row">
  <div><label id="t_imu">雙擊翻頁</label><select id="imu"><option value="0">關閉</option><option value="1">開啟</option></select></div>
  <div style="display:flex;align-items:flex-end"><button class="sec" onclick="fillBrowserGeo()">📍 取得目前定位</button></div>
</div>
<button onclick="saveCfg()">儲存看板設定</button></div>

<div class="card"><h2 id="t_stk">台美股看板清單 (3 頁 × 4 檔)</h2>
<div id="stk_slots"></div>
<button onclick="saveStocks()">儲存股票清單</button></div>

<div class="card"><h2 id="t_img">自訂休眠圖片上傳 (真 4 灰階)</h2>
<input id="f" type="file" accept="image/*">
<div class="row">
  <div><label id="t_ori">圖片方向</label><select id="art_ori" onchange="renderPreview()"><option value="port">直式 (480×800)</option><option value="land">橫式 (800×480)</option></select></div>
  <div><label id="t_fit">縮放</label><select id="fit" onchange="renderPreview()"><option value="crop">滿版裁切</option><option value="contain">留白完整</option></select></div>
  <div><label id="t_inv">反相</label><select id="inv" onchange="renderPreview()"><option value="0">否</option><option value="1">反轉黑白</option></select></div>
</div>
<canvas id="cv" width="480" height="800" style="display:none"></canvas>
<img id="pv" alt="Preview">
<div><button id="b_up" onclick="uploadArt()">轉換並寫入休眠圖片</button><button id="b_clr" class="sec" onclick="clearArt()">清除自訂圖</button></div></div>

<div class="card"><h2 id="t_scn">時鐘頁中景插畫上傳 (SD 卡 432×152 真 4 灰階)</h2>
<div class="small">僅於進頁與整點重繪 4 灰階底圖時讀取一次 SD 卡，平時每分鐘局刷零耗電。</div>
<input id="f_scn" type="file" accept="image/*" onchange="previewScene()">
<canvas id="cv_scn" width="432" height="152" style="width:100%;max-width:432px;border:1px solid #111;margin-top:8px;display:block;background:#eceeed"></canvas>
<div><button onclick="uploadScene()">轉換 4G 並寫入記憶卡中景</button><button class="sec" onclick="clearScene()">改回內建北歐木屋</button></div></div>

<div class="card"><h2 id="t_pc">4 灰階相框腕錶時鐘 (拖拉自訂位置＋相簿輪播)</h2>
<div class="small">可上傳多張相片轉真 4 灰階，並在畫布上直接拖拉圓形紙針腕錶／極簡數位框的位置與比例。</div>
<div class="row">
  <div><label>時鐘樣式</label><select id="pc_style" onchange="drawPcPreview()"><option value="0">圓形紙針腕錶 (Analog)</option><option value="1">極簡矩形數位 (Digital)</option></select></div>
  <div><label>預覽方向</label><select id="pc_ori" onchange="loadPcImagePreview()"><option value="port">直式 (480×800)</option><option value="land">橫式 (800×480)</option></select></div>
  <div><label>輪播週期</label><select id="pc_rot"><option value="0">每小時整點輪播</option><option value="1">每天換一張</option><option value="2">僅手動點擊換張</option></select></div>
</div>
<div class="row">
  <div><label>錶盤 / 卡片尺寸 (<span id="pc_sz_v">55</span>%)</label><input id="pc_sz" type="range" min="0" max="100" value="55" oninput="$('pc_sz_v').textContent=this.value;drawPcPreview()"></div>
  <div><label>中心 X% (<span id="pc_cx_v">50</span>%)</label><input id="pc_cx" type="range" min="15" max="85" value="50" oninput="$('pc_cx_v').textContent=this.value;drawPcPreview()"></div>
  <div><label>中心 Y% (<span id="pc_cy_v">70</span>%)</label><input id="pc_cy" type="range" min="15" max="85" value="70" oninput="$('pc_cy_v').textContent=this.value;drawPcPreview()"></div>
</div>
<div class="row" style="margin:6px 0">
  <label style="display:flex;align-items:center;gap:6px"><input id="pc_astro" type="checkbox" checked onchange="drawPcPreview()" style="width:auto"> 日月相副盤 / 標示</label>
  <label style="display:flex;align-items:center;gap:6px"><input id="pc_date" type="checkbox" checked onchange="drawPcPreview()" style="width:auto"> 日期 (MM/DD 週X)</label>
  <label style="display:flex;align-items:center;gap:6px"><input id="pc_lunar" type="checkbox" onchange="drawPcPreview()" style="width:auto"> 農民曆</label>
  <label style="display:flex;align-items:center;gap:6px"><input id="pc_env" type="checkbox" checked onchange="drawPcPreview()" style="width:auto"> 室內溫濕度</label>
</div>
<canvas id="cv_pc" width="240" height="400" style="width:240px;max-width:100%;border:1px solid #111;border-radius:8px;display:block;margin:8px auto;touch-action:none;cursor:grab;background:#e4e4e4"></canvas>
<div class="row">
  <div><label>批次加入相片 (可多選)</label><input id="f_pc" type="file" accept="image/*" multiple onchange="loadPcImagePreview()"></div>
  <div style="display:flex;align-items:flex-end;gap:6px"><button onclick="uploadPcPhotos()">轉 4G 上傳至相簿</button><button onclick="savePcConfig()">套用版面並啟用</button></div>
</div>
<div id="pc_list" class="small" style="margin-top:8px">...</div></div>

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
<div id="sd_prog_wrap" style="display:none;margin-top:8px"><progress id="sd_prog" value="0" max="100" style="width:100%;height:14px"></progress><div id="sd_prog_txt" class="small"></div></div>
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

<div class="card"><h2 id="t_ota">Wi-Fi 遠端更新韌體 (免插 USB 線)</h2>
<div class="small">可直接從本機網頁刷入 ota_1 或 ota_2；若要免插線更新 ota_0 本身，請切入 ota_1 後透過 ESPHome / HA <code>flash_ota_url</code> 遠端更新。</div>
<div class="row">
  <div><label>目標分區</label><select id="ota_slot"><option value="1">ota_1 (語音助理與家電)</option><option value="2">ota_2 (CrossMux 電子書)</option></select></div>
  <div><label>韌體檔案 (.bin)</label><input id="ota_file" type="file" accept=".bin"></div>
</div>
<label style="display:flex;align-items:center;gap:6px;margin:6px 0"><input id="ota_reb" type="checkbox" checked style="width:auto"> 刷入完成後立即重啟切換至目標分區</label>
<button onclick="flashOtaSlot()">開始 Wi-Fi OTA 燒錄</button></div>
</div>

<script>
const $=id=>document.getElementById(id);
(function(){
  const _origFetch=window.fetch.bind(window);
  function askPin(){
    const p=prompt((typeof EN!=='undefined'&&EN)?'Enter 8-char AP PIN shown on Sticky screen to save over home Wi-Fi:':'透過家裡 Wi-Fi 修改設定，請輸入 Sticky 螢幕顯示的 8 碼 AP 密碼：');
    if(p&&p.trim()){sessionStorage.setItem('sticky_pin',p.trim());return p.trim();}
    return '';
  }
  window.fetch=async function(input,init){
    init=init?Object.assign({},init):{};
    const m=(init.method||'GET').toUpperCase();
    if(m!=='GET'&&m!=='HEAD'){
      const h=new Headers(init.headers||{});
      const pin=sessionStorage.getItem('sticky_pin');
      if(pin&&!h.has('X-Sticky-Pin'))h.set('X-Sticky-Pin',pin);
      init.headers=h;
    }
    let res=await _origFetch(input,init);
    if(res.status===403&&m!=='GET'){
      const pin=askPin();
      if(pin){
        const h=new Headers(init.headers||{});
        h.set('X-Sticky-Pin',pin);
        init.headers=h;
        res=await _origFetch(input,init);
      }
    }
    return res;
  };
  const _origOpen=XMLHttpRequest.prototype.open;
  const _origSend=XMLHttpRequest.prototype.send;
  XMLHttpRequest.prototype.open=function(m,u){this._m=(m||'GET').toUpperCase();return _origOpen.apply(this,arguments);};
  XMLHttpRequest.prototype.send=function(){
    if(this._m&&this._m!=='GET'){
      let pin=sessionStorage.getItem('sticky_pin');
      if(!pin&&location.hostname&&!location.hostname.startsWith('192.168.4.')){pin=askPin();}
      if(pin){try{this.setRequestHeader('X-Sticky-Pin',pin);}catch(e){}}
    }
    return _origSend.apply(this,arguments);
  };
})();
let EN=false, loadedImg=null;
function showTab(name,btn){
  document.querySelectorAll('.pane').forEach(p=>p.classList.remove('active'));
  document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));
  $('p_'+name).classList.add('active'); btn.classList.add('active');
}
const TXT={
  zh:{h1:'reTerminal Sticky 整合設定中心',saved:'設定已儲存！',fail:'操作失敗: ',del:'刪除',edit:'編輯',empty:'尚無 SD 備忘錄',pick:'請先選擇圖片',uploading:'上傳 96KB 真 4 灰階圖中...',upOk:'已寫入 SD 卡與休眠快取！',cleared:'已清除並切回日曆休眠',flushing:'正在補傳離線音訊...'},
  en:{h1:'reTerminal Sticky Web Studio',saved:'Saved!',fail:'Failed: ',del:'Delete',edit:'Edit',empty:'No SD memos yet.',pick:'Select an image first',uploading:'Uploading 96KB 4-gray image...',upOk:'Saved to SD & flash cache!',cleared:'Cleared; reverted to calendar sleep',flushing:'Uploading queued notes...'}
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
  const pw=$('sd_prog_wrap'), pb=$('sd_prog'), pt=$('sd_prog_txt');
  if(pw)pw.style.display='block';
  for(let idx=0;idx<files.length;idx++){
    const f=files[idx];
    note((EN?'Uploading ':'上傳中: ')+f.name+' ('+(idx+1)+'/'+files.length+')...');
    const r=await new Promise((resolve)=>{
      const xhr=new XMLHttpRequest();
      xhr.open('POST','/api/sd/upload?dir='+encodeURIComponent(dir));
      xhr.upload.onprogress=(ev)=>{
        if(ev.lengthComputable&&pb&&pt){
          const pct=Math.round((ev.loaded*100)/ev.total);
          pb.value=pct;
          pt.textContent=(EN?'Uploading ':'正在寫入 SD 卡：')+f.name+' — '+pct+'% ('+(idx+1)+'/'+files.length+')';
        }
      };
      xhr.onload=()=>{try{resolve(JSON.parse(xhr.responseText||'{}'));}catch(e){resolve({ok:false,error:'invalid response'});}};
      xhr.onerror=()=>resolve({ok:false,error:'network error'});
      const fd=new FormData(); fd.append('file',f,f.name);
      xhr.send(fd);
    });
    if(!r.ok){if(pw)pw.style.display='none';note(L().fail+(r.error||''));return;}
  }
  if(pw)pw.style.display='none';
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

function previewScene(){
  const inp=$('f_scn');if(!inp||!inp.files||!inp.files[0])return;
  const img=new Image();
  img.onload=()=>{
    const cv=$('cv_scn'),ctx=cv.getContext('2d');
    ctx.fillStyle='#ffffff';ctx.fillRect(0,0,432,152);
    const sc=Math.max(432/img.width,152/img.height);
    const dw=img.width*sc,dh=img.height*sc;
    ctx.drawImage(img,(432-dw)/2,(152-dh)/2,dw,dh);
    const id=ctx.getImageData(0,0,432,152),d=id.data;
    const g=new Float32Array(432*152);
    for(let i=0;i<g.length;i++)g[i]=0.299*d[i*4]+0.587*d[i*4+1]+0.114*d[i*4+2];
    const lv=[0,85,170,255];
    for(let y=0;y<152;y++)for(let x=0;x<432;x++){
      const idx=y*432+x,old=Math.max(0,Math.min(255,g[idx]));
      let best=lv[0],bd=999;
      for(const v of lv){const dd=Math.abs(old-v);if(dd<bd){bd=dd;best=v;}}
      const err=old-best;g[idx]=best;
      if(x+1<432)g[idx+1]+=err*7/16;
      if(y+1<152){if(x>0)g[idx+431]+=err*3/16;g[idx+432]+=err*5/16;if(x+1<432)g[idx+433]+=err/16;}
      d[idx*4]=d[idx*4+1]=d[idx*4+2]=best;d[idx*4+3]=255;
    }
    ctx.putImageData(id,0,0);
  };
  img.src=URL.createObjectURL(inp.files[0]);
}
async function uploadScene(){
  const cv=$('cv_scn'),d=cv.getContext('2d').getImageData(0,0,432,152).data;
  const out=new Uint8Array(8+432*152);
  out[0]=0x53;out[1]=0x54;out[2]=0x4B;out[3]=0x53;
  out[4]=432&255;out[5]=(432>>8)&255;out[6]=152&255;out[7]=(152>>8)&255;
  for(let i=0;i<432*152;i++){
    const v=d[i*4];
    out[8+i]=(v>=213)?0:(v>=128)?1:(v>=43)?2:3;
  }
  note(EN?'Uploading 4G scene to SD...':'正在寫入 4 灰階中景插畫到記憶卡...');
  const fd=new FormData();fd.append('bin',new Blob([out],{type:'application/octet-stream'}),'clock_scene.bin');
  const r=await fetch('/api/clock-scene',{method:'POST',body:fd});
  const j=await r.json();
  if(j.ok&&$('clk_scene'))$('clk_scene').value='1';
  note(j.ok?(EN?'Scene saved to SD!':'已存至 SD 卡並啟用自訂中景！'):('Failed: '+(j.error||'')));
}
async function clearScene(){
  const r=await fetch('/api/clock-scene',{method:'DELETE'});
  const j=await r.json();
  if(j.ok&&$('clk_scene'))$('clk_scene').value='0';
  note(j.ok?(EN?'Switched back to Nordic Cabin':'已切換回內建北歐木屋'):'Error');
}

async function refresh(){
  try{
    buildSlots();
    const s=await (await fetch('/api/state')).json();
    EN=String(s.locale||'zh-TW').toLowerCase().startsWith('en');
    $('t_h1').textContent=L().h1;
    $('sleep_mode').value=s.sleep_mode||'calendar';
    $('clock_view').value=String(s.clock_view||0);
    if($('clk_scene'))$('clk_scene').value=String(s.clock_scene||0);
    if($('car_mode'))$('car_mode').value=String(s.carousel_mode||0);
    if($('def_pg'))$('def_pg').value=String(s.default_page||0);
    if($('use_12h'))$('use_12h').value=s.use_12h?'1':'0';
    if($('clk_scrub'))$('clk_scrub').value=String(s.clock_scrub_min||10);
    if($('tmp_f'))$('tmp_f').value=s.temp_unit_f?'1':'0';
    if($('th_comp'))$('th_comp').value=String((s.thermal_comp_c!==undefined)?s.thermal_comp_c:-1.8);
    if($('fd_slp'))$('fd_slp').value=(s.face_down_sleep===false)?'0':'1';
    if($('lat_deg')&&s.lat!==undefined)$('lat_deg').value=Number(s.lat).toFixed(4);
    if($('lon_deg')&&s.lon!==undefined)$('lon_deg').value=Number(s.lon).toFixed(4);
    if($('lb_pct'))$('lb_pct').value=String(s.low_bat_pct||5);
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
    if($('about_bar'))$('about_bar').textContent=(EN?'FW ':'韌體版本：')+(s.fw_version||'v2.9.0')+(EN?' | 90% Smart Battery Care: ON | SD: ':' ｜ 智慧 90% 護電池：常駐開啟 ｜ SD 卡：')+(s.sd_present?(EN?'Ready':'已插入'):(EN?'Not detected':'未偵測'))+(s.sd_errors>0?(EN?' (SD Err:'+s.sd_errors+')':' (SD 異常:'+s.sd_errors+')'):'');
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
    const haReady=(ha.entities||[]).some(v=>v&&v.trim().length>0);
    if($('t_hahint')) $('t_hahint').textContent=haReady?(EN?'Showing active HA config (clear a field and save to restore ota_1 default; switch to ota_1 to apply).':'目前顯示為使用中的設定（留空儲存可還原 ota_1 預設；修改後切入 ota_1 自動套用）。'):(EN?'No shared NVS HA list yet: switch to Voice & HA (ota_1) once to auto-sync active devices here, or enter them below.':'尚未偵測到共用 NVS 家電清單：請先切換進入「語音助理 (ota_1)」一次，即可自動同步目前啟用設備到此頁，或直接於下方手動輸入。');
    if(stks.pages){
      stks.pages.forEach((pg,p)=>{if(p<3){$('sp_t'+p).value=pg.title||'';$('sp_n'+p).value=pg.note||'';(pg.items||[]).forEach((it,i)=>{if(i<4){$('sp_c'+p+'_'+i).value=it.c||'';$('sp_m'+p+'_'+i).value=it.n||'';}});}});
    }
    if(rd.ok){
      $('r_fs').value=rd.fontSize??16; $('r_lh').value=String(rd.lineHeight??2); $('r_mg').value=rd.screenMargin??10;
      $('r_ori').value=String(rd.orientation??0); $('r_slp').value=rd.sleepTimeoutMinutes??10; $('r_sb').value=String(rd.sideButtonLayout??0);
      $('r_ep').value=String(rd.extraParagraphSpacing??0); $('r_aa').value=String(rd.textAntiAliasing??1); $('r_opds').value=rd.opdsDownloadFolder||'';
    }
    loadSdFiles();
    loadPcAlbum();
  }catch(e){note(L().fail+e);}
}
async function saveCfg(){
  const rm=Number($('rot_mode').value);
  const qsh=Math.max(0,Math.min(23,Number($('q_sh').value)||22)), qeh=Math.max(0,Math.min(23,Number($('q_eh').value)||7));
  const body={sleep_mode:$('sleep_mode').value,clock_view:Number($('clock_view').value),
    clock_scene:$('clk_scene')?Number($('clk_scene').value):0,carousel_mode:$('car_mode')?Number($('car_mode').value):0,default_page:$('def_pg')?Number($('def_pg').value):0,use_12h:$('use_12h')?$('use_12h').value==='1':false,clock_scrub_min:$('clk_scrub')?Number($('clk_scrub').value):10,temp_unit_f:$('tmp_f')?$('tmp_f').value==='1':false,thermal_comp_c:$('th_comp')?Number($('th_comp').value):-1.8,face_down_sleep:$('fd_slp')?$('fd_slp').value==='1':true,lat:$('lat_deg')?Number($('lat_deg').value):25.033,lon:$('lon_deg')?Number($('lon_deg').value):121.5654,low_bat_pct:$('lb_pct')?Number($('lb_pct').value):5,power_profile:$('power_profile').value,day_include_clock:$('day_clk').value==='1',home_panel_lock:$('home_lock').value==='1',locale:$('locale').value,timezone:$('tz').value.trim(),rotate_sec:Number($('rot').value),imu_tap_wake:$('imu').value==='1',rot_mode:rm,flip_180:(rm===4),vad_auto_stop:$('vad_auto').value==='1',voice_text_only:$('v_txt').value==='1',quiet_enabled:$('quiet_en').value==='1',clock_quiet_pause:$('clk_qp').value==='1',quiet_start_hour:qsh,quiet_end_hour:qeh,buzzer_enabled:$('buz_en').value==='1',fast_switch:$('fast_sw').value==='1',ap_hidden:$('ap_hidden').value==='1',ap_ssid:$('ap_ssid').value.trim()};
  const pw=$('ap_pass').value.trim();
  if(pw.length>0){if(pw.length<8){note(EN?'Password must be >= 8 chars':'密碼須至少 8 碼');return;} body.ap_password=pw;}
  const r=await (await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)})).json();
  if(r.ok){$('ap_pass').value=''; note(L().saved); refresh();} else note(L().fail+(r.error||''));
}
function fillBrowserGeo(){
  if(!navigator.geolocation){note(EN?'Geolocation not supported':'瀏覽器不支援定位');return;}
  navigator.geolocation.getCurrentPosition(p=>{
    $('lat_deg').value=p.coords.latitude.toFixed(4);
    $('lon_deg').value=p.coords.longitude.toFixed(4);
    note(EN?'Location filled! Click Save.':'已填入目前經緯度，請按「儲存看板設定」套用！');
  },e=>note(L().fail+e.message));
}
async function clearBleBonds(){
  if(!confirm(EN?'Revoke all paired Bluetooth devices? Next connection will require a new 6-digit PIN.':'確定要清除所有已配對綁定的藍芽裝置嗎？下次連線將重新要求 6 位數螢幕密碼。'))return;
  const r=await (await fetch('/api/ble-clear-bonds',{method:'POST'})).json();
  note(r.ok?(EN?'BLE bonds cleared!':'已清除所有藍芽綁定！'):(L().fail+(r.error||'')));
}
async function factoryReset(){
  if(!confirm(EN?'Reset all NVS/config preferences to defaults? (SD books & photos are kept)':'確定要恢復出廠預設設定嗎？（不會刪除 SD 卡內的電子書與相片）'))return;
  const r=await (await fetch('/api/factory-reset',{method:'POST'})).json();
  note(r.ok?(EN?'Reset complete, rebooting...':'已恢復預設，裝置即將重啟...'):(L().fail+(r.error||'')));
}
async function syncPhoneTime(){
  const epoch=Math.floor(Date.now()/1000);
  const tz=($('tz')&&$('tz').value.trim())||'Asia/Taipei';
  const r=await (await fetch('/api/time',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({epoch,timezone:tz})})).json();
  note(r.ok?(EN?'RTC time synced from browser!':'已將手機／電腦時間同步至裝置硬體時鐘！'):(L().fail+(r.error||'')));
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
  const lv=[0,85,170,255];
  for(let y=0;y<H;y++)for(let x=0;x<W;x++){
    const p=y*W+x,old=Math.max(0,Math.min(255,g[p]));
    let nv=lv[0],bd=999;
    for(const v of lv){const dd=Math.abs(old-v);if(dd<bd){bd=dd;nv=v;}}
    const err=old-nv; g[p]=nv;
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
  const ctx=$('cv').getContext('2d'),d=ctx.getImageData(0,0,W,H).data,bin=new Uint8Array(96000);
  for(let py=0;py<480;py++){
    for(let px=0;px<800;px++){
      const sx=land?(799-px):(479-py), sy=land?(479-py):px;
      const v=d[(sy*W+sx)*4], hw=(v>=213)?3:(v>=128)?2:(v>=43)?1:0;
      const m=0x80>>(px&7), off=py*100+(px>>3);
      if(hw&1) bin[off]|=m;
      if(hw&2) bin[48000+off]|=m;
    }
  }
  const fd=new FormData(); fd.append('bin',new Blob([bin],{type:'application/octet-stream'}),'sleep_screen.bin');
  note(L().uploading);
  const r=await (await fetch('/api/sleep-image',{method:'POST',body:fd})).json();
  note(r.ok?L().upOk:(L().fail+(r.error||''))); refresh();
}
let pcImg=null, pcBgCanvas=null;
function loadPcImagePreview(){
  const inp=$('f_pc');
  const land=$('pc_ori').value==='land', W=land?800:480, H=land?480:800;
  const cv=$('cv_pc');
  cv.width=land?400:240; cv.height=land?240:400; cv.style.width=(land?'400px':'240px');
  if(!pcBgCanvas){pcBgCanvas=document.createElement('canvas');}
  pcBgCanvas.width=cv.width; pcBgCanvas.height=cv.height;
  const bctx=pcBgCanvas.getContext('2d');
  if(inp&&inp.files&&inp.files[0]){
    const img=new Image();
    img.onload=()=>{
      pcImg=img;
      bctx.fillStyle='#fff'; bctx.fillRect(0,0,pcBgCanvas.width,pcBgCanvas.height);
      const sc=Math.max(pcBgCanvas.width/img.width,pcBgCanvas.height/img.height);
      const dw=img.width*sc, dh=img.height*sc;
      bctx.drawImage(img,(pcBgCanvas.width-dw)/2,(pcBgCanvas.height-dh)/2,dw,dh);
      const id=bctx.getImageData(0,0,pcBgCanvas.width,pcBgCanvas.height), d=id.data;
      const lv=[0,85,170,255];
      for(let i=0;i<d.length;i+=4){
        const v=0.299*d[i]+0.587*d[i+1]+0.114*d[i+2];
        let best=lv[0],bd=999;
        for(const q of lv){const dd=Math.abs(v-q);if(dd<bd){bd=dd;best=q;}}
        d[i]=d[i+1]=d[i+2]=best; d[i+3]=255;
      }
      bctx.putImageData(id,0,0);
      drawPcPreview();
    };
    img.src=URL.createObjectURL(inp.files[0]);
  } else {
    bctx.fillStyle='#cfcfcf'; bctx.fillRect(0,0,pcBgCanvas.width,pcBgCanvas.height);
    bctx.fillStyle='#888'; bctx.font='12px sans-serif'; bctx.textAlign='center';
    bctx.fillText(EN?'Select photo to preview':'選擇相片即時預覽拖拉排版',pcBgCanvas.width/2,pcBgCanvas.height/2);
    drawPcPreview();
  }
}
function drawPcPreview(){
  const cv=$('cv_pc'); if(!cv)return;
  const ctx=cv.getContext('2d'), s=0.5;
  if(pcBgCanvas) ctx.drawImage(pcBgCanvas,0,0); else{ctx.fillStyle='#ddd';ctx.fillRect(0,0,cv.width,cv.height);}
  const cw=cv.width/s, ch=cv.height/s;
  const style=Number($('pc_style').value), sz=Number($('pc_sz').value);
  const cxPct=Number($('pc_cx').value), cyPct=Number($('pc_cy').value);
  const showAstro=$('pc_astro').checked, showDate=$('pc_date').checked, showLunar=$('pc_lunar').checked, showEnv=$('pc_env').checked;
  if(style===0){
    const maxR=(cw>ch)?136:144, r=(68+(sz*(maxR-68))/100)*s;
    const cx=Math.max(r+5,Math.min(cv.width-r-5,cv.width*cxPct/100));
    const cy=Math.max(r+5,Math.min(cv.height-r-5,cv.height*cyPct/100));
    ctx.fillStyle='#fff'; ctx.beginPath(); ctx.arc(cx,cy,r,0,Math.PI*2); ctx.fill();
    ctx.strokeStyle='#111'; ctx.lineWidth=2; ctx.stroke();
    for(let i=0;i<12;i++){
      const a=(i*30-90)*Math.PI/180, maj=(i%3===0);
      ctx.beginPath(); ctx.lineWidth=maj?2:1;
      ctx.moveTo(cx+Math.cos(a)*(r-(maj?8:5)),cy+Math.sin(a)*(r-(maj?8:5)));
      ctx.lineTo(cx+Math.cos(a)*(r-2),cy+Math.sin(a)*(r-2)); ctx.stroke();
    }
    if(showAstro){
      const sy=cy+r*0.42, sr=Math.max(7,r*0.22);
      ctx.fillStyle='#111'; ctx.beginPath(); ctx.arc(cx,sy,sr,0,Math.PI*2); ctx.fill();
      ctx.fillStyle='#fff'; ctx.beginPath(); ctx.arc(cx-2,sy,sr*0.5,0,Math.PI*2); ctx.fill();
    }
    if(r>=45&&(showDate||showEnv)){
      ctx.fillStyle='#111'; ctx.font='10px sans-serif'; ctx.textAlign='center';
      ctx.fillText((showDate?'11/30 ':'')+(showEnv?'25°':''),cx,cy-r*0.36);
    }
    ctx.strokeStyle='#111'; ctx.lineWidth=3;
    ctx.beginPath(); ctx.moveTo(cx,cy); ctx.lineTo(cx+r*0.45,cy-r*0.18); ctx.stroke();
    ctx.lineWidth=2;
    ctx.beginPath(); ctx.moveTo(cx,cy); ctx.lineTo(cx-r*0.15,cy-r*0.68); ctx.stroke();
  } else {
    const maxW=(cw>ch)?384:416, cardW=(224+(sz*(maxW-224))/100)*s;
    const large=(sz>=45&&cardW>=152);
    const cardH=(16+(large?92:68)+((showAstro||showEnv)?28:0)+((showDate||showLunar)?30:0))*s;
    const cx=Math.max(cardW/2+4,Math.min(cv.width-cardW/2-4,cv.width*cxPct/100));
    const cy=Math.max(cardH/2+4,Math.min(cv.height-cardH/2-4,cv.height*cyPct/100));
    const x=cx-cardW/2, y=cy-cardH/2;
    ctx.fillStyle='#fff'; ctx.strokeStyle='#111'; ctx.lineWidth=1.5;
    ctx.beginPath(); ctx.roundRect(x,y,cardW,cardH,6); ctx.fill(); ctx.stroke();
    ctx.fillStyle='#111'; ctx.textAlign='center';
    if(showAstro||showEnv){ctx.font='10px sans-serif'; ctx.fillText((showAstro?'☾ ':'')+(showEnv?'25.3° 50%':''),cx,y+12);}
    ctx.font='bold '+(large?36:26)+'px sans-serif';
    ctx.fillText('23:45',cx,y+((showAstro||showEnv)?48:38));
    if(showDate||showLunar){ctx.font='10px sans-serif'; ctx.fillText((showDate?'11/30 週一 ':'')+(showLunar?'農10/22':''),cx,y+cardH-6);}
  }
}
(function initPcDrag(){
  const cv=$('cv_pc'); if(!cv)return;
  let drag=false;
  const upd=e=>{
    const r=cv.getBoundingClientRect();
    const xp=Math.max(15,Math.min(85,Math.round(((e.clientX-r.left)/r.width)*100)));
    const yp=Math.max(15,Math.min(85,Math.round(((e.clientY-r.top)/r.height)*100)));
    $('pc_cx').value=xp; $('pc_cy').value=yp;
    $('pc_cx_v').textContent=xp; $('pc_cy_v').textContent=yp;
    drawPcPreview();
  };
  cv.addEventListener('pointerdown',e=>{drag=true;cv.setPointerCapture(e.pointerId);upd(e);});
  cv.addEventListener('pointermove',e=>{if(drag)upd(e);});
  cv.addEventListener('pointerup',()=>{drag=false;});
})();
async function loadPcAlbum(){
  const r=await (await fetch('/api/clock-photos')).json();
  if(!r.ok)return;
  const c=r.config||{};
  $('pc_style').value=String(c.style||0);
  $('pc_cx').value=c.cx_pct||50; $('pc_cx_v').textContent=$('pc_cx').value;
  $('pc_cy').value=c.cy_pct||70; $('pc_cy_v').textContent=$('pc_cy').value;
  $('pc_sz').value=(c.size_pct!==undefined)?c.size_pct:55; $('pc_sz_v').textContent=$('pc_sz').value;
  $('pc_astro').checked=(c.show_astro!==false);
  $('pc_date').checked=(c.show_date!==false);
  $('pc_lunar').checked=(c.show_lunar===true);
  $('pc_env').checked=(c.show_env!==false);
  $('pc_rot').value=String(c.rotate_mode||0);
  loadPcImagePreview();
  const box=$('pc_list'); box.textContent='';
  const list=r.photos||[];
  if(!list.length){box.textContent=EN?'No photos in /sticky/clock_photos':'相簿尚無相片';return;}
  list.forEach((fn,idx)=>{
    const d=document.createElement('div'); d.className='memo';
    const sp=document.createElement('span'); sp.textContent=(idx+1)+'. '+fn;
    const bx=document.createElement('button'); bx.className='sec'; bx.textContent=L().del;
    bx.onclick=async()=>{
      const dr=await (await fetch('/api/clock-photos/delete',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({name:fn})})).json();
      note(dr.ok?L().saved:(L().fail+(dr.error||''))); loadPcAlbum();
    };
    d.append(sp,bx); box.appendChild(d);
  });
}
async function savePcConfig(){
  const body={
    style:Number($('pc_style').value), cx_pct:Number($('pc_cx').value), cy_pct:Number($('pc_cy').value),
    size_pct:Number($('pc_sz').value), show_astro:$('pc_astro').checked, show_date:$('pc_date').checked,
    show_lunar:$('pc_lunar').checked, show_env:$('pc_env').checked, rotate_mode:Number($('pc_rot').value),
    enable_mode:true
  };
  const r=await (await fetch('/api/clock-photos/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)})).json();
  if(r.ok&&$('clk_scene'))$('clk_scene').value='2';
  note(r.ok?(EN?'Photo Watch layout saved!':'相框腕錶排版已儲存並啟用！'):(L().fail+(r.error||'')));
}
async function uploadPcPhotos(){
  const files=$('f_pc').files;
  if(!files||!files.length){note(L().pick);return;}
  const land=$('pc_ori').value==='land', W=land?800:480, H=land?480:800;
  const offCv=document.createElement('canvas'); offCv.width=W; offCv.height=H;
  const octx=offCv.getContext('2d');
  for(let k=0;k<files.length;k++){
    const f=files[k];
    note((EN?'Converting & uploading ':'轉檔上傳中 ')+(k+1)+'/'+files.length+': '+f.name);
    await new Promise((res,rej)=>{
      const img=new Image();
      img.onload=()=>{
        octx.fillStyle='#fff'; octx.fillRect(0,0,W,H);
        const sc=Math.max(W/img.width,H/img.height), dw=img.width*sc, dh=img.height*sc;
        octx.drawImage(img,(W-dw)/2,(H-dh)/2,dw,dh);
        const id=octx.getImageData(0,0,W,H), d=id.data, g=new Float32Array(W*H), lv=[0,85,170,255];
        for(let i=0;i<g.length;i++) g[i]=0.299*d[i*4]+0.587*d[i*4+1]+0.114*d[i*4+2];
        for(let y=0;y<H;y++)for(let x=0;x<W;x++){
          const p=y*W+x, old=Math.max(0,Math.min(255,g[p]));
          let nv=lv[0],bd=999;
          for(const v of lv){const dd=Math.abs(old-v);if(dd<bd){bd=dd;nv=v;}}
          const err=old-nv; g[p]=nv;
          if(x+1<W)g[p+1]+=err*7/16;
          if(y+1<H){if(x>0)g[p+W-1]+=err*3/16; g[p+W]+=err*5/16; if(x+1<W)g[p+W+1]+=err/16;}
          d[p*4]=d[p*4+1]=d[p*4+2]=nv; d[p*4+3]=255;
        }
        const bin=new Uint8Array(96000);
        for(let py=0;py<480;py++)for(let px=0;px<800;px++){
          const sx=land?(799-px):(479-py), sy=land?(479-py):px;
          const v=d[(sy*W+sx)*4], hw=(v>=213)?3:(v>=128)?2:(v>=43)?1:0;
          const m=0x80>>(px&7), off=py*100+(px>>3);
          if(hw&1) bin[off]|=m;
          if(hw&2) bin[48000+off]|=m;
        }
        const fd=new FormData();
        fd.append('bin',new Blob([bin],{type:'application/octet-stream'}),'p_'+Date.now()+'_'+k+'.bin');
        fetch('/api/clock-photos/upload',{method:'POST',body:fd}).then(r=>r.json()).then(j=>j.ok?res():rej(j.error)).catch(rej);
      };
      img.src=URL.createObjectURL(f);
    });
  }
  $('f_pc').value='';
  note(EN?'All photos uploaded!':'相片已全部轉 4 灰階寫入記憶卡！');
  loadPcAlbum();
}
async function flashOtaSlot(){
  const f=$('ota_file').files[0];
  if(!f){note(EN?'Select .bin file first':'請先選擇 .bin 韌體檔');return;}
  const slot=$('ota_slot').value, reb=$('ota_reb').checked?'1':'0';
  note((EN?'Flashing ota_':'正在透過 Wi-Fi 燒錄 ota_')+slot+' ('+Math.round(f.size/1024)+' KB)...');
  const fd=new FormData(); fd.append('bin',f,f.name);
  try{
    const r=await (await fetch('/api/ota-flash?slot='+slot+'&reboot='+reb,{method:'POST',body:fd})).json();
    note(r.ok?(EN?'OTA flash complete!':'OTA 燒錄成功！'+(reb==='1'?' 即將重啟...':'')):(L().fail+(r.error||'')));
  }catch(e){note(EN?'Device rebooting or connection closed':'裝置重啟中或連線已結束');}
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
  void (*onFactoryReset)() = nullptr;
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
    const char* hdrs[] = {"X-Sticky-Pin"};
    server_->collectHeaders(hdrs, 1);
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
    if (otaHandle_) {
      esp_ota_abort(otaHandle_);
      otaHandle_ = 0;
    }
    otaPart_ = nullptr;
    otaOk_ = false;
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
  std::string sdUploadTmpPath_;
  std::string sdUploadFinalPath_;
  esp_ota_handle_t otaHandle_ = 0;
  const esp_partition_t* otaPart_ = nullptr;
  bool otaOk_ = false;
  size_t otaBytes_ = 0;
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

  // Security guard: allow direct SoftAP (WPA2-authenticated 192.168.4.x) clients,
  // or require X-Sticky-Pin header matching apPass_ when accessed over home/office STA LAN.
  bool isAdminAuthorized() const {
    if (!server_) return false;
    const IPAddress rem = server_->client().remoteIP();
    const IPAddress apIp = WiFi.softAPIP();
    if (rem[0] == apIp[0] && rem[1] == apIp[1] && rem[2] == apIp[2]) {
      return true;
    }
    if (server_->hasHeader("X-Sticky-Pin") && server_->header("X-Sticky-Pin") == String(apPass_)) {
      return true;
    }
    return false;
  }

  bool authorizeAdminRequest() {
    if (isAdminAuthorized()) return true;
    if (server_) {
      server_->send(403, "application/json",
                    "{\"ok\":false,\"error\":\"Connect to Sticky AP hotspot (WPA2 PIN) to modify settings\"}");
    }
    return false;
  }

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
      doc["clock_scene"] = cfg_.clockSceneMode;
      doc["carousel_mode"] = cfg_.carouselMode;
      doc["default_page"] = cfg_.defaultPage;
      doc["use_12h"] = cfg_.use12h;
      doc["clock_scrub_min"] = cfg_.clockScrubMin;
      doc["temp_unit_f"] = cfg_.tempUnitF;
      doc["thermal_comp_c"] = cfg_.thermalCompC;
      doc["face_down_sleep"] = cfg_.faceDownSleep;
      doc["lat"] = cfg_.latDeg;
      doc["lon"] = cfg_.lonDeg;
      doc["low_bat_pct"] = cfg_.lowBatCutoffPct;
      doc["fw_version"] = "v2.9.0";
      doc["sd_present"] = sticky_board::isSdCardDetectLow();
      doc["sd_errors"] = sticky_sd_bridge::getSdErrorCount();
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
      if (!authorizeAdminRequest()) return;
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

      if (doc["clock_scene"].is<int>()) {
        cfg_.clockSceneMode = static_cast<uint8_t>(std::min(2, std::max(0, doc["clock_scene"].as<int>())));
      }
      if (doc["carousel_mode"].is<int>()) {
        cfg_.carouselMode = static_cast<uint8_t>(std::min(2, std::max(0, doc["carousel_mode"].as<int>())));
      }
      if (doc["default_page"].is<int>()) {
        cfg_.defaultPage = static_cast<uint8_t>(std::min(3, std::max(0, doc["default_page"].as<int>())));
      }
      if (doc["use_12h"].is<bool>()) cfg_.use12h = doc["use_12h"].as<bool>();
      if (doc["temp_unit_f"].is<bool>()) cfg_.tempUnitF = doc["temp_unit_f"].as<bool>();
      if (doc["face_down_sleep"].is<bool>()) cfg_.faceDownSleep = doc["face_down_sleep"].as<bool>();
      if (!doc["thermal_comp_c"].isNull()) {
        cfg_.thermalCompC = std::max(-5.0f, std::min(2.0f, doc["thermal_comp_c"].as<float>()));
      }
      if (doc["clock_scrub_min"].is<int>()) {
        const int sm = doc["clock_scrub_min"].as<int>();
        cfg_.clockScrubMin = (sm == 30 || sm == 60) ? static_cast<uint8_t>(sm) : 10u;
      }
      if (doc["low_bat_pct"].is<int>()) {
        const int lb = doc["low_bat_pct"].as<int>();
        cfg_.lowBatCutoffPct = (lb == 10 || lb == 15) ? static_cast<uint8_t>(lb) : 5u;
      }
      if (!doc["lat"].isNull() && !doc["lon"].isNull()) {
        const float la = doc["lat"].as<float>(), lo = doc["lon"].as<float>();
        if (la >= -90.0f && la <= 90.0f && lo >= -180.0f && lo <= 180.0f) {
          cfg_.latDeg = la;
          cfg_.lonDeg = lo;
        }
      }
      sticky_prefs::setClockSceneMode(cfg_.clockSceneMode);
      sticky_prefs::setDefaultPage(cfg_.defaultPage);
      sticky_prefs::setCarouselMode(cfg_.carouselMode);
      sticky_prefs::setUse12h(cfg_.use12h);
      sticky_prefs::setTempUnitF(cfg_.tempUnitF);
      sticky_prefs::setThermalCompC(cfg_.thermalCompC);
      sticky_prefs::setFaceDownSleep(cfg_.faceDownSleep);
      sticky_prefs::setClockScrubMin(cfg_.clockScrubMin);
      sticky_prefs::setLowBatCutoffPct(cfg_.lowBatCutoffPct);
      sticky_prefs::setRotateSec(cfg_.rotateSec);
      sticky_prefs::setImuTapWake(cfg_.imuTapWake);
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
          if (!authorizeAdminRequest()) { uploadBuf_.reset(); uploadLen_ = 0; return; }
          const bool validLen = (uploadLen_ == kSleepBinBytes || uploadLen_ == kSleepGray4Bytes);
          if (uploadTooBig_ || !validLen || !uploadBuf_) {
            uploadBuf_.reset();
            uploadLen_ = 0;
            server_->send(400, "application/json", "{\"ok\":false,\"error\":\"need 48000 or 96000 bytes\"}");
            return;
          }
          sticky_sd_bridge::writeBinaryExact(sticky_sleep_image::kSdSleepBinPath, uploadBuf_.get(), uploadLen_);
          sticky_sleep_image::saveToFlashEx(uploadBuf_.get(), uploadLen_, sticky_sleep_image::kFlagOriginSd);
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
            if (!isAdminAuthorized()) {
              uploadBuf_.reset();
              uploadLen_ = 0;
              uploadTooBig_ = true;
              return;
            }
            uploadBuf_.reset(static_cast<uint8_t*>(
                heap_caps_malloc(kSleepGray4Bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
            if (!uploadBuf_) uploadBuf_.reset(new (std::nothrow) uint8_t[kSleepGray4Bytes]);
            uploadLen_ = 0;
            uploadTooBig_ = !uploadBuf_;
          } else if (up.status == UPLOAD_FILE_WRITE) {
            if (!uploadTooBig_ && uploadBuf_) {
              if (uploadLen_ + up.currentSize > kSleepGray4Bytes) {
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
      if (!authorizeAdminRequest()) return;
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
      if (!authorizeAdminRequest()) return;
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
      if (!authorizeAdminRequest()) return;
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
      if (!authorizeAdminRequest()) return;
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
      if (!authorizeAdminRequest()) return;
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
      if (!authorizeAdminRequest()) return;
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
      if (!authorizeAdminRequest()) return;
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
      if (!authorizeAdminRequest()) return;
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
          if (!authorizeAdminRequest()) { if (sdUploadFile_) sdUploadFile_.close(); sdUploadMount_.reset(); sdUploadOk_ = false; return; }
          if (sdUploadFile_) sdUploadFile_.close();
          if (!sdUploadOk_ && !sdUploadTmpPath_.empty() && sdUploadMount_ && sdUploadMount_->ok()) {
            if (SD.exists(sdUploadTmpPath_.c_str())) SD.remove(sdUploadTmpPath_.c_str());
          }
          sdUploadMount_.reset();
          sdUploadTmpPath_.clear();
          sdUploadFinalPath_.clear();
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
            if (!isAdminAuthorized()) return;
            sdUploadTmpPath_.clear();
            sdUploadFinalPath_.clear();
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
            sdUploadFinalPath_ = fullPath.c_str();
            sdUploadTmpPath_ = sdUploadFinalPath_ + ".tmp";
            if (SD.exists(sdUploadTmpPath_.c_str())) SD.remove(sdUploadTmpPath_.c_str());
            sdUploadFile_ = SD.open(sdUploadTmpPath_.c_str(), FILE_WRITE);
            sdUploadOk_ = static_cast<bool>(sdUploadFile_);
          } else if (up.status == UPLOAD_FILE_WRITE) {
            if (sdUploadOk_ && sdUploadFile_ && up.currentSize > 0) {
              if (sdUploadFile_.write(up.buf, up.currentSize) != up.currentSize) {
                sdUploadOk_ = false;
              }
            }
          } else if (up.status == UPLOAD_FILE_END) {
            if (sdUploadFile_) {
              sdUploadFile_.flush();
              sdUploadFile_.close();
            }
            if (sdUploadOk_ && sdUploadMount_ && sdUploadMount_->ok() && !sdUploadTmpPath_.empty() &&
                !sdUploadFinalPath_.empty()) {
              if (SD.exists(sdUploadFinalPath_.c_str())) SD.remove(sdUploadFinalPath_.c_str());
              if (!SD.rename(sdUploadTmpPath_.c_str(), sdUploadFinalPath_.c_str())) {
                sdUploadOk_ = false;
                if (SD.exists(sdUploadTmpPath_.c_str())) SD.remove(sdUploadTmpPath_.c_str());
              }
            } else if (!sdUploadTmpPath_.empty() && sdUploadMount_ && sdUploadMount_->ok()) {
              if (SD.exists(sdUploadTmpPath_.c_str())) SD.remove(sdUploadTmpPath_.c_str());
            }
            sdUploadMount_.reset();
          } else if (up.status == UPLOAD_FILE_ABORTED) {
            if (sdUploadFile_) sdUploadFile_.close();
            if (!sdUploadTmpPath_.empty() && sdUploadMount_ && sdUploadMount_->ok()) {
              if (SD.exists(sdUploadTmpPath_.c_str())) SD.remove(sdUploadTmpPath_.c_str());
            }
            sdUploadMount_.reset();
            sdUploadOk_ = false;
          }
        });


    server_->on(
        "/api/clock-scene", HTTP_POST,
        [this]() {
          touchActivity();
          if (!authorizeAdminRequest()) { uploadBuf_.reset(); uploadLen_ = 0; return; }
          constexpr size_t kSceneBytes = 8u + 432u * 152u;
          const bool validHdr = uploadBuf_ && uploadLen_ == kSceneBytes &&
                                uploadBuf_[0] == 'S' && uploadBuf_[1] == 'T' &&
                                uploadBuf_[2] == 'K' && uploadBuf_[3] == 'S';
          if (uploadTooBig_ || !validHdr) {
            uploadBuf_.reset();
            uploadLen_ = 0;
            server_->send(400, "application/json", "{\"ok\":false,\"error\":\"invalid scene size\"}");
            return;
          }
          const bool ok = sticky_sd_bridge::writeBinaryExact(
              "/sticky/clock_scene.bin", uploadBuf_.get(), kSceneBytes);
          uploadBuf_.reset();
          uploadLen_ = 0;
          if (ok) {
            cfg_.clockSceneMode = 1;
            sticky_prefs::setClockSceneMode(1);
            cfg_.prefsRev = sticky_prefs::bumpPrefsRev();
            sticky_sd_bridge::saveOta0Preferences(cfg_);
            if (cb_.onPrefsUpdated) cb_.onPrefsUpdated(cfg_);
            dirtyScreen_ = true;
          }
          server_->send(ok ? 200 : 500, "application/json",
                        ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"sd write failed\"}");
        },
        [this]() {
          constexpr size_t kSceneBytes = 8u + 432u * 152u;
          HTTPUpload& up = server_->upload();
          touchActivity();
          if (up.status == UPLOAD_FILE_START) {
            if (!isAdminAuthorized()) {
              uploadBuf_.reset();
              uploadLen_ = 0;
              uploadTooBig_ = true;
              return;
            }
            uploadBuf_.reset(static_cast<uint8_t*>(
                heap_caps_malloc(kSceneBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
            if (!uploadBuf_) uploadBuf_.reset(new (std::nothrow) uint8_t[kSceneBytes]);
            uploadLen_ = 0;
            uploadTooBig_ = !uploadBuf_;
          } else if (up.status == UPLOAD_FILE_WRITE) {
            if (!uploadTooBig_ && uploadBuf_) {
              if (uploadLen_ + up.currentSize > kSceneBytes) {
                uploadTooBig_ = true;
              } else {
                memcpy(uploadBuf_.get() + uploadLen_, up.buf, up.currentSize);
                uploadLen_ += up.currentSize;
              }
            }
          }
        });

    server_->on("/api/clock-scene", HTTP_DELETE, [this]() {
      touchActivity();
      if (!authorizeAdminRequest()) return;
      cfg_.clockSceneMode = 0;
      sticky_prefs::setClockSceneMode(0);
      cfg_.prefsRev = sticky_prefs::bumpPrefsRev();
      sticky_sd_bridge::saveOta0Preferences(cfg_);
      sticky_sd_bridge::deleteSdPath("/sticky/clock_scene.bin");
      if (cb_.onPrefsUpdated) cb_.onPrefsUpdated(cfg_);
      dirtyScreen_ = true;
      server_->send(200, "application/json", "{\"ok\":true}");
    });

    server_->on("/api/clock-photos", HTTP_GET, [this]() {
      touchActivity();
      sticky_photo_clock::PhotoClockConfig pcfg;
      sticky_photo_clock::loadConfig(pcfg);
      std::vector<std::string> names;
      sticky_photo_clock::listPhotos(names);
      JsonDocument doc;
      doc["ok"] = true;
      JsonObject c = doc["config"].to<JsonObject>();
      c["style"] = pcfg.style;
      c["cx_pct"] = pcfg.cxPct;
      c["cy_pct"] = pcfg.cyPct;
      c["size_pct"] = pcfg.sizePct;
      c["show_astro"] = pcfg.showAstro;
      c["show_date"] = pcfg.showDate;
      c["show_lunar"] = pcfg.showLunar;
      c["show_env"] = pcfg.showEnv;
      c["rotate_mode"] = pcfg.rotateMode;
      c["photo_idx"] = pcfg.photoIdx;
      JsonArray arr = doc["photos"].to<JsonArray>();
      for (const auto& n : names) arr.add(n);
      std::string out;
      serializeJson(doc, out);
      server_->send(200, "application/json", out.c_str());
    });

    server_->on(
        "/api/clock-photos/upload", HTTP_POST,
        [this]() {
          touchActivity();
          if (!authorizeAdminRequest()) { uploadBuf_.reset(); uploadLen_ = 0; return; }
          if (uploadTooBig_ || uploadLen_ != kSleepGray4Bytes || !uploadBuf_) {
            uploadBuf_.reset();
            uploadLen_ = 0;
            server_->send(400, "application/json", "{\"ok\":false,\"error\":\"need 96000 bytes 4G photo\"}");
            return;
          }
          char path[96];
          snprintf(path, sizeof(path), "%s/ph_%lu.bin", sticky_photo_clock::kPhotoDir,
                   static_cast<unsigned long>(millis()));
          const bool ok = sticky_sd_bridge::writeBinaryExact(path, uploadBuf_.get(), kSleepGray4Bytes);
          uploadBuf_.reset();
          uploadLen_ = 0;
          server_->send(ok ? 200 : 500, "application/json",
                        ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"sd write failed\"}");
        },
        [this]() {
          HTTPUpload& up = server_->upload();
          touchActivity();
          if (up.status == UPLOAD_FILE_START) {
            if (!isAdminAuthorized()) {
              uploadBuf_.reset();
              uploadLen_ = 0;
              uploadTooBig_ = true;
              return;
            }
            uploadBuf_.reset(static_cast<uint8_t*>(
                heap_caps_malloc(kSleepGray4Bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
            if (!uploadBuf_) uploadBuf_.reset(new (std::nothrow) uint8_t[kSleepGray4Bytes]);
            uploadLen_ = 0;
            uploadTooBig_ = !uploadBuf_;
          } else if (up.status == UPLOAD_FILE_WRITE) {
            if (!uploadTooBig_ && uploadBuf_) {
              if (uploadLen_ + up.currentSize > kSleepGray4Bytes) {
                uploadTooBig_ = true;
              } else {
                memcpy(uploadBuf_.get() + uploadLen_, up.buf, up.currentSize);
                uploadLen_ += up.currentSize;
              }
            }
          }
        });

    server_->on("/api/clock-photos/config", HTTP_POST, [this]() {
      touchActivity();
      if (!authorizeAdminRequest()) return;
      JsonDocument doc;
      if (deserializeJson(doc, server_->arg("plain")) != DeserializationError::Ok) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
        return;
      }
      sticky_photo_clock::PhotoClockConfig pcfg;
      sticky_photo_clock::loadConfig(pcfg);
      if (doc["style"].is<int>()) pcfg.style = static_cast<uint8_t>(doc["style"].as<int>() & 1);
      if (doc["cx_pct"].is<int>()) pcfg.cxPct = static_cast<uint8_t>(std::max(15, std::min(85, doc["cx_pct"].as<int>())));
      if (doc["cy_pct"].is<int>()) pcfg.cyPct = static_cast<uint8_t>(std::max(15, std::min(85, doc["cy_pct"].as<int>())));
      if (doc["size_pct"].is<int>()) pcfg.sizePct = static_cast<uint8_t>(std::max(0, std::min(100, doc["size_pct"].as<int>())));
      if (doc["show_astro"].is<bool>()) pcfg.showAstro = doc["show_astro"].as<bool>();
      if (doc["show_date"].is<bool>()) pcfg.showDate = doc["show_date"].as<bool>();
      if (doc["show_lunar"].is<bool>()) pcfg.showLunar = doc["show_lunar"].as<bool>();
      if (doc["show_env"].is<bool>()) pcfg.showEnv = doc["show_env"].as<bool>();
      if (doc["rotate_mode"].is<int>()) pcfg.rotateMode = static_cast<uint8_t>(std::max(0, std::min(2, doc["rotate_mode"].as<int>())));
      const bool ok = sticky_photo_clock::saveConfig(pcfg);
      if (ok && (doc["enable_mode"] | false)) {
        cfg_.clockSceneMode = 2;
        sticky_prefs::setClockSceneMode(2);
        cfg_.prefsRev = sticky_prefs::bumpPrefsRev();
        sticky_sd_bridge::saveOta0Preferences(cfg_);
        if (cb_.onPrefsUpdated) cb_.onPrefsUpdated(cfg_);
        dirtyScreen_ = true;
      }
      server_->send(ok ? 200 : 500, "application/json",
                    ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"sd write failed\"}");
    });

    server_->on("/api/clock-photos/delete", HTTP_POST, [this]() {
      touchActivity();
      if (!authorizeAdminRequest()) return;
      JsonDocument doc;
      if (deserializeJson(doc, server_->arg("plain")) != DeserializationError::Ok) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
        return;
      }
      const char* nm = doc["name"] | "";
      if (!nm[0] || strstr(nm, "..") || strchr(nm, '/')) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"invalid name\"}");
        return;
      }
      char path[128];
      snprintf(path, sizeof(path), "%s/%s", sticky_photo_clock::kPhotoDir, nm);
      const bool ok = sticky_sd_bridge::deleteSdPath(path);
      server_->send(ok ? 200 : 400, "application/json",
                    ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"delete failed\"}");
    });

    server_->on(
        "/api/ota-flash", HTTP_POST,
        [this]() {
          touchActivity();
          if (!authorizeAdminRequest()) {
            if (otaHandle_) {
              esp_ota_abort(otaHandle_);
              otaHandle_ = 0;
            }
            otaOk_ = false;
            return;
          }
          const bool doReboot = (server_->arg("reboot") == "1");
          if (!otaOk_ || !otaPart_ || otaBytes_ == 0) {
            if (otaHandle_) {
              esp_ota_abort(otaHandle_);
              otaHandle_ = 0;
            }
            server_->send(400, "application/json", "{\"ok\":false,\"error\":\"ota flash failed\"}");
            return;
          }
          if (esp_ota_end(otaHandle_) != ESP_OK) {
            otaHandle_ = 0;
            server_->send(500, "application/json", "{\"ok\":false,\"error\":\"ota verify failed\"}");
            return;
          }
          otaHandle_ = 0;
          if (doReboot) {
            esp_ota_set_boot_partition(otaPart_);
          }
          server_->send(200, "application/json", "{\"ok\":true}");
          if (doReboot) {
            delay(250);
            ESP.restart();
          }
        },
        [this]() {
          HTTPUpload& up = server_->upload();
          touchActivity();
          if (up.status == UPLOAD_FILE_START) {
            if (otaHandle_) {
              esp_ota_abort(otaHandle_);
              otaHandle_ = 0;
            }
            otaBytes_ = 0;
            otaPart_ = nullptr;
            if (!isAdminAuthorized()) {
              otaOk_ = false;
              return;
            }
            const int slot = server_->arg("slot").toInt();
            const esp_partition_subtype_t sub =
                (slot == 2) ? ESP_PARTITION_SUBTYPE_APP_OTA_2 : ESP_PARTITION_SUBTYPE_APP_OTA_1;
            otaPart_ = esp_partition_find_first(ESP_PARTITION_TYPE_APP, sub, nullptr);
            const esp_partition_t* running = esp_ota_get_running_partition();
            otaOk_ = (otaPart_ != nullptr && otaPart_ != running &&
                      esp_ota_begin(otaPart_, OTA_SIZE_UNKNOWN, &otaHandle_) == ESP_OK);
          } else if (up.status == UPLOAD_FILE_WRITE) {
            if (otaOk_ && otaHandle_ && up.currentSize > 0) {
              if (otaBytes_ == 0 && up.buf[0] != 0xE9) {
                otaOk_ = false;
                esp_ota_abort(otaHandle_);
                otaHandle_ = 0;
                return;
              }
              if (esp_ota_write(otaHandle_, up.buf, up.currentSize) == ESP_OK) {
                otaBytes_ += up.currentSize;
              } else {
                otaOk_ = false;
              }
            }
          } else if (up.status == UPLOAD_FILE_ABORTED) {
            otaOk_ = false;
            if (otaHandle_) {
              esp_ota_abort(otaHandle_);
              otaHandle_ = 0;
            }
          }
        });

    server_->on("/api/time", HTTP_POST, [this]() {
      touchActivity();
      if (!authorizeAdminRequest()) return;
      JsonDocument doc;
      if (deserializeJson(doc, server_->arg("plain")) != DeserializationError::Ok) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
        return;
      }
      const uint32_t ep = doc["epoch"] | 0u;
      if (ep < sticky_time::kMinValidEpoch) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"invalid epoch\"}");
        return;
      }
      struct timeval tv{};
      tv.tv_sec = static_cast<time_t>(ep);
      settimeofday(&tv, nullptr);
#if SOC_I2C_NUM > 1
      Wire1.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
      sticky_time::writePcf8563Utc(static_cast<time_t>(ep), Wire1);
#else
      Wire.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
      sticky_time::writePcf8563Utc(static_cast<time_t>(ep), Wire);
#endif
      if (doc["timezone"].is<const char*>()) {
        const char* tz = doc["timezone"] | "";
        if (tz[0] != '\0') {
          snprintf(cfg_.timezone, sizeof(cfg_.timezone), "%s", tz);
          sticky_sd_bridge::saveOta0Preferences(cfg_);
        }
      }
      dirtyScreen_ = true;
      server_->send(200, "application/json", "{\"ok\":true}");
    });

    server_->on("/api/factory-reset", HTTP_POST, [this]() {
      touchActivity();
      if (!authorizeAdminRequest()) return;
      nvs_handle_t h = 0;
      if (nvs_open(sticky_i18n::kSharedNvsNs, NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
      }
      sticky_sd_bridge::removeFileIfExists(sticky_sd_bridge::kOta0ConfigPath);
      if (cb_.onFactoryReset) cb_.onFactoryReset();
      server_->send(200, "application/json", "{\"ok\":true}");
      delay(250);
      ESP.restart();
    });

    server_->on("/api/ble-clear-bonds", HTTP_POST, [this]() {
      touchActivity();
      if (!authorizeAdminRequest()) return;
      bool ok = false;
      if (NimBLEDevice::isInitialized()) {
        ok = NimBLEDevice::deleteAllBonds();
      } else {
        nvs_handle_t bh = 0;
        const esp_err_t err = nvs_open("nimble_bond", NVS_READWRITE, &bh);
        if (err == ESP_OK) {
          ok = (nvs_erase_all(bh) == ESP_OK && nvs_commit(bh) == ESP_OK);
          nvs_close(bh);
        } else if (err == ESP_ERR_NVS_NOT_FOUND) {
          ok = true;
        }
      }
      server_->send(ok ? 200 : 500, "application/json",
                    ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"ble bond clear failed\"}");
    });

    server_->on("/api/sd/delete", HTTP_POST, [this]() {
      touchActivity();
      if (!authorizeAdminRequest()) return;
      JsonDocument doc;
      if (deserializeJson(doc, server_->arg("plain")) != DeserializationError::Ok) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
        return;
      }
      const char* p = doc["path"] | "";
      if (!p[0] || p[0] != '/' || strcmp(p, "/") == 0 || strstr(p, "..") != nullptr) {
        server_->send(400, "application/json", "{\"ok\":false,\"error\":\"invalid path\"}");
        return;
      }
      const bool ok = sticky_sd_bridge::deleteSdPath(p);
      server_->send(ok ? 200 : 400, "application/json",
                    ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"delete failed\"}");
    });
  }
};

}  // namespace sticky_web_studio
