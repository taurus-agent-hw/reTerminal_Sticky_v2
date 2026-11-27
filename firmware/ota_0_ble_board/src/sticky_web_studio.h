#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <FreeInkDisplay.h>
#include <InputManager.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_heap_caps.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "sticky_board.h"
#include "sticky_gfx.h"
#include "sticky_i18n.h"
#include "sticky_preferences.h"
#include "sticky_sd_bridge.h"
#include "sticky_sleep_image.h"
#include "sticky_time.h"

namespace sticky_web_studio {

static constexpr size_t kSleepBinBytes = 48000u;
static constexpr const char* kApSsid = "reTerminal-Sticky-Setup";
static constexpr unsigned long kStudioIdleTimeoutMs = 600000UL;  // 10 min

// Minimal embedded HTML5 Web Studio (works standalone without Raspberry Pi).
// Converts uploaded PNG/JPG client-side via Canvas Floyd-Steinberg into exact
// 48,000-byte 800x480 1-bit MSB-first panel bitmap matching portrait rotation.
static const char kStudioHtml[] PROGMEM = R"HTML(<!doctype html><html lang="zh-Hant"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Sticky 本機網頁管理</title>
<style>
body{font-family:system-ui,-apple-system,sans-serif;max-width:680px;margin:16px auto;padding:0 12px;background:#f4f4f0;color:#111}
h1{font-size:20px;margin:8px 0}h2{font-size:16px;margin:14px 0 8px}
.card{background:#fff;border:2px solid #111;padding:12px;margin:12px 0;border-radius:8px}
label{display:block;font-size:13px;font-weight:600;margin:8px 0 4px}
select,input[type=number],input[type=text]{width:100%;padding:8px;border:1px solid #333;border-radius:4px;box-sizing:border-box}
button{background:#111;color:#fff;border:0;padding:10px 14px;border-radius:6px;font-weight:600;cursor:pointer;margin:6px 6px 0 0}
button.sec{background:#fff;color:#111;border:2px solid #111}
.row{display:flex;gap:10px}.row>*{flex:1}
#pv{max-width:240px;border:1px solid #111;margin-top:8px;display:block}
.memo{border-top:1px solid #ddd;padding:8px 0}.memo b{display:block}.small{font-size:12px;color:#555}
#st{padding:8px;background:#eef;border-radius:6px;font-size:13px;margin:8px 0}
</style></head><body>
<h1>reTerminal Sticky 本機網頁設定</h1>
<div id="st">讀取設定中...</div>
<div class="card"><h2>偏好與休眠模式</h2>
<div class="row">
  <div><label>休眠關機畫面</label><select id="sleep_mode"><option value="calendar">款式 2 極簡萬年日曆 (推薦)</option><option value="image">自訂圖片 (1-bit)</option></select></div>
  <div><label>時鐘頁預設</label><select id="clock_view"><option value="0">純設計大時鐘</option><option value="1">語音備忘錄清單</option></select></div>
</div>
<div class="row">
  <div><label>白天輪播包含時鐘頁</label><select id="day_clk"><option value="0">否 (只輪播股1~3)</option><option value="1">是 (含Page 0)</option></select></div>
  <div><label>介面語系</label><select id="locale"><option value="zh-TW">繁體中文</option><option value="en-US">English</option></select></div>
</div>
<div class="row">
  <div><label>輪播秒數</label><input id="rot" type="number" min="10" max="600" value="20"></div>
  <div><label>雙擊翻頁</label><select id="imu"><option value="0">關閉</option><option value="1">開啟</option></select></div>
</div>
<button onclick="saveCfg()">儲存設定到 SD 與 NVS</button></div>

<div class="card"><h2>上傳自訂休眠圖片 (480×800 抖動二值化)</h2>
<input id="f" type="file" accept="image/*">
<div class="row">
  <div><label>縮放</label><select id="fit"><option value="crop">滿版裁切 (推薦)</option><option value="contain">留白完整</option></select></div>
  <div><label>反相</label><select id="inv"><option value="0">否</option><option value="1">反轉黑白</option></select></div>
</div>
<canvas id="cv" width="480" height="800" style="display:none"></canvas>
<img id="pv" alt="預覽">
<div><button onclick="uploadArt()">轉換並寫入休眠圖片</button><button class="sec" onclick="clearArt()">清除自訂圖 (改用日曆)</button></div>
</div>

<div class="card"><h2>SD 卡語音備忘錄 <button class="sec" onclick="flushQ()">補傳離線佇列 (<span id="qc">0</span>)</button></h2>
<div id="memos" class="small">載入中...</div></div>

<script>
const $=id=>document.getElementById(id);
function note(m){$('st').textContent=m;}
async function refresh(){
  try{
    const s=await (await fetch('/api/state')).json();
    $('sleep_mode').value=s.sleep_mode||'calendar';
    $('clock_view').value=String(s.clock_view||0);
    $('day_clk').value=s.day_include_clock?'1':'0';
    $('locale').value=s.locale||'zh-TW';
    $('rot').value=s.rotate_sec||20;
    $('imu').value=s.imu_tap_wake?'1':'0';
    $('qc').textContent=s.pending_queue||0;
    note('裝置在線 | 休眠模式: '+(s.sleep_mode==='image'?'自訂圖':'日曆')+' | 自訂圖: '+(s.has_sleep_img?'已存':'無'));
    const ms=await (await fetch('/api/memos')).json();
    $('memos').innerHTML=(ms.memos||[]).map(m=>`<div class="memo"><b>${m.title||''}</b><div class="small">${m.ts||''}</div><div>${m.body||''}</div></div>`).join('')||'尚無 SD 備忘錄';
  }catch(e){note('載入失敗: '+e);}
}
async function saveCfg(){
  const body={sleep_mode:$('sleep_mode').value,clock_view:Number($('clock_view').value),day_include_clock:$('day_clk').value==='1',locale:$('locale').value,rotate_sec:Number($('rot').value),imu_tap_wake:$('imu').value==='1'};
  const r=await (await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)})).json();
  note(r.ok?'設定已儲存！':'儲存失敗');
}
$('f').onchange=e=>{
  const file=e.target.files[0]; if(!file) return;
  const img=new Image();
  img.onload=()=>{
    const cv=$('cv'),ctx=cv.getContext('2d');
    ctx.fillStyle='#fff'; ctx.fillRect(0,0,480,800);
    const sw=img.width,sh=img.height,s=($('fit').value==='crop')?Math.max(480/sw,800/sh):Math.min(480/sw,800/sh);
    const dw=sw*s,dh=sh*s;
    ctx.drawImage(img,(480-dw)/2,(800-dh)/2,dw,dh);
    const id=ctx.getImageData(0,0,480,800),d=id.data,g=new Float32Array(480*800),inv=$('inv').value==='1';
    for(let i=0;i<g.length;i++){let v=0.299*d[i*4]+0.587*d[i*4+1]+0.114*d[i*4+2]; g[i]=inv?(255-v):v;}
    for(let y=0;y<800;y++)for(let x=0;x<480;x++){
      const p=y*480+x,old=g[p],nv=old<128?0:255,err=old-nv; g[p]=nv;
      if(x+1<480)g[p+1]+=err*7/16;
      if(y+1<800){if(x>0)g[p+479]+=err*3/16; g[p+480]+=err*5/16; if(x+1<480)g[p+481]+=err/16;}
      d[p*4]=d[p*4+1]=d[p*4+2]=nv; d[p*4+3]=255;
    }
    ctx.putImageData(id,0,0);
    $('pv').src=cv.toDataURL('image/png');
  };
  img.src=URL.createObjectURL(file);
};
async function uploadArt(){
  if(!$('f').files[0]){note('請先選擇圖片');return;}
  $('f').dispatchEvent(new Event('change'));
  await new Promise(r=>setTimeout(r,150));
  const ctx=$('cv').getContext('2d'),d=ctx.getImageData(0,0,480,800).data;
  const bin=new Uint8Array(48000); // 800x480 panel MSB-first, white=1 black=0
  for(let py=0;py<480;py++){
    const sx=479-py;
    for(let px=0;px<800;px++){
      const sy=px,white=d[(sy*480+sx)*4]>=128;
      if(white) bin[py*100+(px>>3)]|=(0x80>>(px&7));
    }
  }
  const fd=new FormData(); fd.append('bin',new Blob([bin],{type:'application/octet-stream'}),'sleep_screen.bin');
  note('上傳 48KB 點陣圖中...');
  const r=await (await fetch('/api/sleep-image',{method:'POST',body:fd})).json();
  note(r.ok?'已寫入 SD 卡與休眠快取！':'上傳失敗: '+(r.error||''));
  refresh();
}
async function clearArt(){
  await fetch('/api/sleep-image/clear',{method:'POST'});
  note('已清除自訂圖片並切回日曆休眠'); refresh();
}
async function flushQ(){
  note('正在補傳離線音訊...');
  const r=await (await fetch('/api/queue/flush',{method:'POST'})).json();
  note(`補傳完成: 成功 ${r.flushed||0} 筆, 剩餘 ${r.remaining||0} 筆`); refresh();
}
refresh();
</script></body></html>)HTML";

struct Callbacks {
  bool (*connectSta)() = nullptr;
  void (*shutdownWifi)() = nullptr;
  int (*flushQueue)(int* outRemaining) = nullptr;
  void (*onPrefsUpdated)(const sticky_sd_bridge::Ota0Preferences& cfg) = nullptr;
  void (*beepFn)(uint16_t freq, uint16_t ms) = nullptr;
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
    canvas.drawRect(20, 120, 440, 260, 2, true);
    canvas.fillRect(20, 120, 440, 52, true);
    canvas.drawText(kFont26, 36, 134, tr.title_web_studio, false, true);
    canvas.drawCenteredText(kFont20, 240, 230, tr.msg_web_connecting, true);
    display.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);

    staConnected_ = (cb_.connectSta != nullptr) ? cb_.connectSta() : false;
    WiFi.mode(staConnected_ ? WIFI_AP_STA : WIFI_AP);
    WiFi.softAP(kApSsid);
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

  // Returns false when user closes Web Studio or idle timeout expires.
  bool tick(freeink::FreeInkDisplay& display, sticky_gfx::Canvas& canvas, InputManager& input,
            bool okShort, bool upPressed, bool downPressed, bool hasTap, int tapX, int tapY) {
    if (!active) return false;
    if (server_) server_->handleClient();

    const unsigned long now = millis();
    if (okShort || upPressed || downPressed ||
        (hasTap && tapX >= 40 && tapX <= 440 && tapY >= 640 && tapY <= 760)) {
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
  bool staConnected_ = false;
  bool dirtyScreen_ = false;
  unsigned long startMs_ = 0;
  unsigned long lastHttpMs_ = 0;
  char staIp_[24] = "";
  char apIp_[24] = "192.168.4.1";

  void touchActivity() { lastHttpMs_ = millis(); }

  void renderScreen(freeink::FreeInkDisplay& display, sticky_gfx::Canvas& canvas) {
    const auto& tr = sticky_i18n::trBundle();
    canvas.clear(true);
    canvas.drawRect(20, 28, 440, 580, 2, true);
    canvas.fillRect(20, 28, 440, 56, true);
    canvas.drawText(kFont26, 36, 42, tr.title_web_studio, false, true);

    int y = 112;
    char line[80];
    snprintf(line, sizeof(line), "AP Wi-Fi: %s", kApSsid);
    canvas.drawText(kFont26, 36, y, line, true, true);
    y += 40;
    snprintf(line, sizeof(line), "AP URL: http://%s/", apIp_);
    canvas.drawText(kFont20, 36, y, line, true);
    y += 44;

    if (staIp_[0] != '\0') {
      snprintf(line, sizeof(line), "LAN URL: http://%s/", staIp_);
      canvas.drawText(kFont26, 36, y, line, true, true);
      y += 44;
    } else {
      canvas.drawText(kFont20, 36, y, tr.lbl_wifi_disc, true);
      y += 44;
    }

    canvas.drawHLine(36, y, 408, 1, true);
    y += 22;
    snprintf(line, sizeof(line), "休眠畫面: %s",
             cfg_.sleepMode == 1 ? "自訂圖片 (1-bit)" : "款式 2 萬年日曆");
    canvas.drawText(kFont20, 36, y, line, true);
    y += 34;
    snprintf(line, sizeof(line), "時鐘首頁: %s  |  待傳佇列: %d",
             cfg_.clockView == 1 ? "備忘錄" : "純設計時鐘", sticky_sd_bridge::countQueuedWavs());
    canvas.drawText(kFont20, 36, y, line, true);

    canvas.fillRect(48, 668, 384, 68, true);
    canvas.drawCenteredText(kFont26, 240, 686, tr.btn_web_exit, false, true);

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
      doc["day_include_clock"] = cfg_.dayIncludeClock;
      doc["rotate_sec"] = cfg_.rotateSec;
      doc["imu_tap_wake"] = cfg_.imuTapWake;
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
      if (!doc["day_include_clock"].isNull()) {
        cfg_.dayIncludeClock = doc["day_include_clock"] | false;
      }
      if (!doc["rotate_sec"].isNull()) {
        cfg_.rotateSec = static_cast<uint16_t>(std::max<int>(10, std::min<int>(600, doc["rotate_sec"] | 20)));
      }
      if (!doc["imu_tap_wake"].isNull()) {
        cfg_.imuTapWake = doc["imu_tap_wake"] | false;
      }
      if (doc["locale"].is<const char*>()) {
        snprintf(cfg_.locale, sizeof(cfg_.locale), "%s", doc["locale"] | "zh-TW");
      }
      if (doc["timezone"].is<const char*>()) {
        snprintf(cfg_.timezone, sizeof(cfg_.timezone), "%s", doc["timezone"] | "Asia/Taipei");
      }

      sticky_sd_bridge::saveOta0Preferences(cfg_);
      sticky_prefs::setSleepMode(cfg_.sleepMode == 1 ? sticky_prefs::SleepMode::CustomImage
                                                     : sticky_prefs::SleepMode::Calendar);
      sticky_prefs::setClockViewMode(cfg_.clockView == 1 ? sticky_prefs::ClockViewMode::MemoView
                                                         : sticky_prefs::ClockViewMode::PureClock);
      sticky_prefs::setDayIncludeClock(cfg_.dayIncludeClock);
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
  }
};

}  // namespace sticky_web_studio
