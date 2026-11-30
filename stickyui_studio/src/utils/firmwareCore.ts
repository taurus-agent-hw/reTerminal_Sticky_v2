/**
 * 1:1 Pure TypeScript Port of reTerminal_Sticky_v2 Firmware Core:
 * - sticky_astro.h (NOAA Solar Sunrise/Sunset + Synodic Moon Phase)
 * - sticky_lunar.h (2023-2035 Exact Chinese Lunar Calendar Lookup)
 * - sticky_i18n.h (zh-TW & en-US Bilingual Bundles)
 * - pi_services/sticky_holidays_2026.json (Taiwan 2026 Holidays)
 * - config/stocks.example.json (3-Page 12-Stock Watchlist)
 * - ota_0 / ota_1 / ota_2 + sticky_menu.h Tri-Boot State Machine
 */

export type FirmwareSlot = 'ota_0' | 'ota_1' | 'ota_2';
export type FirmwareLocale = 'zh-TW' | 'en-US';
export type SleepScreenStyle = 'calendar' | 'custom_image';

export interface AstroSnapshot {
  valid: boolean;
  isDay: boolean;
  sunriseMin: number;
  sunsetMin: number;
  nowMin: number;
  arcPos: number;
  moonPhase: number;
  moonIllumPct: number;
  moonPhaseIdx: number;
}

export interface LunarDate {
  valid: boolean;
  year: number;
  month: number;
  day: number;
  isLeap: boolean;
}

const DEG_TO_RAD = Math.PI / 180;
const RAD_TO_DEG = 180 / Math.PI;
const SYNODIC_MONTH_SEC = 29.530588853 * 86400;
const REF_NEW_MOON_EPOCH = 947182440; // 2000-01-06 18:14:00 UTC

/**
 * Direct port of sticky_astro::computeAstro()
 * Default coordinates: Taipei (25.0330, 121.5654), UTC+8 (480 min)
 */
export function computeAstro(
  date: Date,
  latDeg = 25.033,
  lonDeg = 121.5654,
  tzOffsetMin = 480
): AstroSnapshot {
  const utcEpoch = Math.floor(date.getTime() / 1000);
  if (utcEpoch < 1704067200) {
    return {
      valid: false,
      isDay: true,
      sunriseMin: 360,
      sunsetMin: 1080,
      nowMin: 720,
      arcPos: 0.5,
      moonPhase: 0,
      moonIllumPct: 0,
      moonPhaseIdx: 0,
    };
  }

  let phase = ((utcEpoch - REF_NEW_MOON_EPOCH) / SYNODIC_MONTH_SEC) % 1;
  if (phase < 0) phase += 1;
  const moonIllumPct = Math.round((1 - Math.cos(2 * Math.PI * phase)) * 50);
  const moonPhaseIdx = Math.floor(phase * 8 + 0.5) & 7;

  // Compute local day-of-year and minutes from midnight using tzOffsetMin
  const localMs = date.getTime() + tzOffsetMin * 60000;
  const localD = new Date(localMs);
  const startOfYear = Date.UTC(localD.getUTCFullYear(), 0, 1);
  const doy = Math.max(
    1,
    Math.min(366, Math.floor((Date.UTC(localD.getUTCFullYear(), localD.getUTCMonth(), localD.getUTCDate()) - startOfYear) / 86400000) + 1)
  );

  const gamma = ((2 * Math.PI) / 365) * (doy - 1);
  const eqTime =
    229.18 *
    (0.000075 +
      0.001868 * Math.cos(gamma) -
      0.032077 * Math.sin(gamma) -
      0.014615 * Math.cos(2 * gamma) -
      0.040849 * Math.sin(2 * gamma));
  const decl =
    0.006918 -
    0.399912 * Math.cos(gamma) +
    0.070257 * Math.sin(gamma) -
    0.006758 * Math.cos(2 * gamma) +
    0.000907 * Math.sin(2 * gamma) -
    0.002697 * Math.cos(3 * gamma) +
    0.00148 * Math.sin(3 * gamma);

  const latRad = Math.max(-66, Math.min(66, latDeg)) * DEG_TO_RAD;
  const cosHa =
    Math.cos(90.833 * DEG_TO_RAD) / (Math.cos(latRad) * Math.cos(decl)) -
    Math.tan(latRad) * Math.tan(decl);
  const clampedCosHa = Math.max(-1, Math.min(1, cosHa));
  const haDeg = Math.acos(clampedCosHa) * RAD_TO_DEG;

  const solarNoonUtcMin = 720 - 4 * lonDeg - eqTime;
  const sunriseLoc = solarNoonUtcMin - 4 * haDeg + tzOffsetMin;
  const sunsetLoc = solarNoonUtcMin + 4 * haDeg + tzOffsetMin;

  const sunriseMin = Math.max(0, Math.min(1439, Math.round(sunriseLoc)));
  const sunsetMin = Math.max(sunriseMin + 60, Math.min(1439, Math.round(sunsetLoc)));
  const nowMin = localD.getUTCHours() * 60 + localD.getUTCMinutes();
  const isDay = nowMin >= sunriseMin && nowMin < sunsetMin;

  let arcPos: number;
  if (isDay) {
    const span = Math.max(1, sunsetMin - sunriseMin);
    arcPos = Math.max(0, Math.min(1, (nowMin - sunriseMin) / span));
  } else {
    const nightSpan = Math.max(1, 1440 - (sunsetMin - sunriseMin));
    const elapsed = nowMin >= sunsetMin ? nowMin - sunsetMin : 1440 - sunsetMin + nowMin;
    arcPos = Math.max(0, Math.min(1, elapsed / nightSpan));
  }

  return {
    valid: true,
    isDay,
    sunriseMin,
    sunsetMin,
    nowMin,
    arcPos,
    moonPhase: phase,
    moonIllumPct,
    moonPhaseIdx,
  };
}

export function moonPhaseLabel(idx: number, locale: FirmwareLocale): string {
  const zh = ['新月', '眉月', '上弦月', '漸盈月', '滿月', '漸虧月', '下弦月', '殘月'];
  const en = ['New Moon', 'Waxing', 'First Qtr', 'Gibbous', 'Full Moon', 'Waning', 'Last Qtr', 'Crescent'];
  return locale === 'en-US' ? en[idx & 7] : zh[idx & 7];
}

// Direct port of sticky_lunar.h (2023-2035 exact lunar year bitmasks)
interface LunarYearEntry {
  year: number;
  cnyMonth: number;
  cnyDay: number;
  leapMonth: number;
  monthMask: number;
}

const LUNAR_YEARS: LunarYearEntry[] = [
  { year: 2023, cnyMonth: 1, cnyDay: 22, leapMonth: 2, monthMask: 0x15b2 },
  { year: 2024, cnyMonth: 2, cnyDay: 10, leapMonth: 0, monthMask: 0x06d2 },
  { year: 2025, cnyMonth: 1, cnyDay: 29, leapMonth: 6, monthMask: 0x0ea5 },
  { year: 2026, cnyMonth: 2, cnyDay: 17, leapMonth: 0, monthMask: 0x0725 },
  { year: 2027, cnyMonth: 2, cnyDay: 6, leapMonth: 0, monthMask: 0x064b },
  { year: 2028, cnyMonth: 1, cnyDay: 26, leapMonth: 5, monthMask: 0x0c97 },
  { year: 2029, cnyMonth: 2, cnyDay: 13, leapMonth: 0, monthMask: 0x0cab },
  { year: 2030, cnyMonth: 2, cnyDay: 3, leapMonth: 0, monthMask: 0x055a },
  { year: 2031, cnyMonth: 1, cnyDay: 23, leapMonth: 3, monthMask: 0x0ad6 },
  { year: 2032, cnyMonth: 2, cnyDay: 11, leapMonth: 0, monthMask: 0x0b69 },
  { year: 2033, cnyMonth: 1, cnyDay: 31, leapMonth: 11, monthMask: 0x1752 },
  { year: 2034, cnyMonth: 2, cnyDay: 19, leapMonth: 0, monthMask: 0x0b52 },
  { year: 2035, cnyMonth: 2, cnyDay: 8, leapMonth: 0, monthMask: 0x0b25 },
];

function gregToJdn(y: number, m: number, d: number): number {
  const a = Math.floor((14 - m) / 12);
  const y2 = y + 4800 - a;
  const m2 = m + 12 * a - 3;
  return (
    d +
    Math.floor((153 * m2 + 2) / 5) +
    365 * y2 +
    Math.floor(y2 / 4) -
    Math.floor(y2 / 100) +
    Math.floor(y2 / 400) -
    32045
  );
}

export function gregorianToLunar(gYear: number, gMonth: number, gDay: number): LunarDate {
  if (gYear < 2023 || gYear > 2036 || gMonth < 1 || gMonth > 12 || gDay < 1 || gDay > 31) {
    return { valid: false, year: 0, month: 0, day: 0, isLeap: false };
  }
  const targetJdn = gregToJdn(gYear, gMonth, gDay);
  let idx = -1;
  for (let i = LUNAR_YEARS.length - 1; i >= 0; i--) {
    const e = LUNAR_YEARS[i];
    if (targetJdn >= gregToJdn(e.year, e.cnyMonth, e.cnyDay)) {
      idx = i;
      break;
    }
  }
  if (idx < 0) return { valid: false, year: 0, month: 0, day: 0, isLeap: false };

  const e = LUNAR_YEARS[idx];
  let offset = targetJdn - gregToJdn(e.year, e.cnyMonth, e.cnyDay);
  const totalMonths = e.leapMonth > 0 ? 13 : 12;
  let curMonth = 1;
  let leapPending = false;

  for (let slot = 0; slot < totalMonths; slot++) {
    const mLen = (e.monthMask >> slot) & 1 ? 30 : 29;
    const thisIsLeap = leapPending;
    if (offset < mLen) {
      return {
        valid: true,
        year: e.year,
        month: curMonth,
        day: offset + 1,
        isLeap: thisIsLeap,
      };
    }
    offset -= mLen;
    if (!thisIsLeap && e.leapMonth > 0 && curMonth === e.leapMonth) {
      leapPending = true;
    } else {
      leapPending = false;
      curMonth++;
    }
  }
  return { valid: false, year: 0, month: 0, day: 0, isLeap: false };
}

const LUNAR_MONTHS_ZH = ['正', '二', '三', '四', '五', '六', '七', '八', '九', '十', '冬', '臘'];
const LUNAR_DIGITS_ZH = ['', '一', '二', '三', '四', '五', '六', '七', '八', '九', '十'];

export function formatLunarDayShortZh(ld: LunarDate): string {
  if (!ld.valid || ld.month < 1 || ld.month > 12 || ld.day < 1 || ld.day > 30) return '';
  if (ld.day === 1) return `${ld.isLeap ? '閏' : ''}${LUNAR_MONTHS_ZH[ld.month - 1]}月`;
  if (ld.day <= 10) return `初${LUNAR_DIGITS_ZH[ld.day]}`;
  if (ld.day < 20) return `十${LUNAR_DIGITS_ZH[ld.day - 10]}`;
  if (ld.day === 20) return '二十';
  if (ld.day < 30) return `廿${LUNAR_DIGITS_ZH[ld.day - 20]}`;
  return '三十';
}

export function formatLunarZh(ld: LunarDate): string {
  if (!ld.valid || ld.month < 1 || ld.month > 12 || ld.day < 1 || ld.day > 30) return '';
  const dayStr =
    ld.day <= 10
      ? `初${LUNAR_DIGITS_ZH[ld.day]}`
      : ld.day < 20
        ? `十${LUNAR_DIGITS_ZH[ld.day - 10]}`
        : ld.day === 20
          ? '二十'
          : ld.day < 30
            ? `廿${LUNAR_DIGITS_ZH[ld.day - 20]}`
            : '三十';
  return `農曆${ld.isLeap ? '閏' : ''}${LUNAR_MONTHS_ZH[ld.month - 1]}月${dayStr}`;
}

export function formatLunarEn(ld: LunarDate): string {
  if (!ld.valid) return '';
  return `Lunar ${ld.isLeap ? 'L' : ''}${ld.month}/${ld.day}`;
}

export const TAIWAN_HOLIDAYS_2026: Record<string, string> = {
  '20260101': '開國紀念日',
  '20260215': '小年夜',
  '20260216': '農曆除夕',
  '20260217': '春節',
  '20260218': '春節',
  '20260219': '春節',
  '20260220': '補假',
  '20260227': '補假',
  '20260228': '和平紀念日',
  '20260403': '補假',
  '20260404': '兒童節',
  '20260405': '清明節',
  '20260406': '補假',
  '20260501': '勞動節',
  '20260619': '端午節',
  '20260925': '中秋節',
  '20260928': '教師節',
  '20261009': '補假',
  '20261010': '國慶日',
  '20261025': '光復節',
  '20261026': '補假',
  '20261225': '行憲紀念日',
};

// Direct port of sticky_i18n.h string bundles
export interface FirmwareStrings {
  titleOta0: string;
  titleOta1: string;
  titleOta2: string;
  titleOta3: string;
  btnDeepSleep: string;
  currentBadge: string;
  menuHint: string;
  btnSettings: string;
  btnWeb: string;
  switchingPrefix: string;
  waitSwitch: string;
  enteringSleep: string;
  wakeHint: string;
  weekdays: string[];
  batLabel: string;
  tagCharging: string;
  tagUsbPwr: string;
  tagLowBat: string;
  bleSynced: string;
  titleLocalSettings: string;
  btnNextPage: string;
  btnPrevPage: string;
  btnDone: string;
  titleWebStudio: string;
  webSubtitle: string;
  webBack: string;
  titleMemo: string;
  titleAgenda: string;
  btnRecordMemo: string;
  btnVoiceAi: string;
  btnBackClock: string;
  recActiveTitle: string;
  recStopSave: string;
  recCancel: string;
  nightSaverHint: string;
  titleVoiceChat: string;
  titleSmartHome: string;
  titleDeviceStatus: string;
  voiceIdleHint: string;
  voiceListening: string;
  voiceThinking: string;
  voiceReplyDone: string;
  voiceStartBtn: string;
  voiceStopBtn: string;
  haTapHint: string;
  haOn: string;
  haOff: string;
  haBack: string;
  haBrightness: string;
  haColorTemp: string;
  haFanSpeed: string;
  haVolume: string;
  haFilter: string;
  haAuto: string;
  haNight: string;
  haOscillate: string;
  haTimerOff: string;
  haPrev: string;
  haNext: string;
  haMute: string;
  haMuted: string;
  haPlayMusic: string;
  haStopAlarm: string;
  haWakeXiaoAi: string;
  haQuickCmds: string;
  readerBookshelf: string;
  readerWifiOff: string;
  readerQueueFlush: string;
  readerVoiceRecBanner: string;
  readerVoiceRecStop: string;
  usbTitle: string;
  usbSpec: string;
  usbWaiting: string;
  usbSupport: string;
  usbHint: string;
  usbStreaming: string;
  stockFreezeNote: string;
}

export const FIRMWARE_I18N: Record<FirmwareLocale, FirmwareStrings> = {
  'zh-TW': {
    titleOta0: '時鐘看板',
    titleOta1: '家電面板',
    titleOta2: '電子書櫃',
    titleOta3: 'USB 副屏',
    btnDeepSleep: '待機休眠',
    currentBadge: '目前',
    menuHint: '▲▼ 選取 · OK 確認 · 點外部關閉',
    btnSettings: '設定',
    btnWeb: '網頁',
    switchingPrefix: '正在切換至',
    waitSwitch: '請稍候 2～4 秒...',
    enteringSleep: '正在進入深度休眠...',
    wakeHint: '按任意實體鍵或 OK 鍵喚醒',
    weekdays: ['週日', '週一', '週二', '週三', '週四', '週五', '週六'],
    batLabel: '電量',
    tagCharging: ' (充電中)',
    tagUsbPwr: ' (USB供電)',
    tagLowBat: ' (低電量)',
    bleSynced: 'BLE: 樹莓派已連線同步',
    titleLocalSettings: '本機快速設定',
    btnNextPage: '下一頁',
    btnPrevPage: '上一頁',
    btnDone: '完成返回',
    titleWebStudio: 'Sticky 網頁管理與設定模式',
    webSubtitle: '手機掃描 QR 連入熱點後開啟網址',
    webBack: '點擊返回看板',
    titleMemo: '備忘錄',
    titleAgenda: '今日行程',
    btnRecordMemo: '● 錄製備忘',
    btnVoiceAi: '語音助理',
    btnBackClock: '返回時鐘',
    recActiveTitle: '● 語音備忘錄錄製中',
    recStopSave: '■ 錄製中 · 完成',
    recCancel: '× 取消',
    nightSaverHint: '夜間節電 · 按任意鍵看時間',
    titleVoiceChat: '語音對話',
    titleSmartHome: '家電控制',
    titleDeviceStatus: '設備狀態',
    voiceIdleHint: '待機中 — 短按 OK 或點擊下方按鈕開始對話',
    voiceListening: '● 錄製 / 聆聽中...',
    voiceThinking: '思考回覆中...',
    voiceReplyDone: '已完成回覆（60 秒無操作將自動切換省電看板）',
    voiceStartBtn: '點擊開始語音對話',
    voiceStopBtn: '■ 停止送出',
    haTapHint: '點擊切換開關  |  點右上角進入細調',
    haOn: '● 開啟',
    haOff: '○ 關閉',
    haBack: '← 返回',
    haBrightness: '亮度',
    haColorTemp: '色溫',
    haFanSpeed: '風速',
    haVolume: '音量',
    haFilter: '濾網',
    haAuto: '自動模式',
    haNight: '夜間模式',
    haOscillate: '擺頭旋轉',
    haTimerOff: '睡眠定時: 關',
    haPrev: '<< 上首',
    haNext: '下首 >>',
    haMute: '靜音',
    haMuted: '已靜音',
    haPlayMusic: '播放音樂',
    haStopAlarm: '停止鬧鐘',
    haWakeXiaoAi: '喚醒小愛',
    haQuickCmds: '小愛快捷指令',
    readerBookshelf: 'CrossPoint 電子書櫃',
    readerWifiOff: 'Wi-Fi: 已關閉 (省電閱讀)',
    readerQueueFlush: '一鍵補傳離線筆記',
    readerVoiceRecBanner: '● 錄音中 (限60秒) [點右上 ■ 或按 OK 結束]',
    readerVoiceRecStop: '■ 結束',
    usbTitle: 'USB Serial 外接副屏',
    usbSpec: '埠速 921600 baud · 800×480',
    usbWaiting: '等待樹莓派／PC 推送畫面封包...',
    usbSupport: '支援 1-bit 黑白與 4 階灰階（zlib 壓縮）',
    usbHint: '長按 OK 鍵或點擊右上角 ••• 切換系統',
    usbStreaming: 'USB: 921600 副屏串流中 (STKY/EVNT)',
    stockFreezeNote: '13:38 收盤凍結',
  },
  'en-US': {
    titleOta0: 'Clock Board',
    titleOta1: 'Smart Home',
    titleOta2: 'Bookshelf',
    titleOta3: 'USB Display',
    btnDeepSleep: 'Deep Sleep',
    currentBadge: 'Active',
    menuHint: 'UP/DOWN Sel · OK · Tap Outside',
    btnSettings: 'Settings',
    btnWeb: 'Web',
    switchingPrefix: 'Switching to',
    waitSwitch: 'Please wait 2-4 sec...',
    enteringSleep: 'Entering Deep Sleep...',
    wakeHint: 'Press OK or any side button to wake',
    weekdays: ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'],
    batLabel: 'Battery',
    tagCharging: ' (Charging)',
    tagUsbPwr: ' (USB Power)',
    tagLowBat: ' (Low Bat)',
    bleSynced: 'BLE: Connected & synced',
    titleLocalSettings: 'Local Settings',
    btnNextPage: 'Next Page',
    btnPrevPage: 'Prev Page',
    btnDone: 'Done',
    titleWebStudio: 'Sticky Web Studio & Setup AP',
    webSubtitle: 'Scan QR to join AP and open portal URL',
    webBack: 'Tap to Return',
    titleMemo: 'Voice Memos',
    titleAgenda: 'Today Agenda',
    btnRecordMemo: '● Rec Memo',
    btnVoiceAi: 'Voice AI',
    btnBackClock: 'Clock',
    recActiveTitle: '● Recording Voice Memo',
    recStopSave: '■ REC · Save',
    recCancel: '× Cancel',
    nightSaverHint: 'Night Saver · Press any key for clock',
    titleVoiceChat: 'Voice Assistant',
    titleSmartHome: 'Smart Home',
    titleDeviceStatus: 'Device Status',
    voiceIdleHint: 'Standby — Press OK or tap button below to speak',
    voiceListening: '● Listening / Recording...',
    voiceThinking: 'Thinking...',
    voiceReplyDone: 'Done (Auto-returns to Clock after 60s idle)',
    voiceStartBtn: 'Tap to Start Voice Chat',
    voiceStopBtn: '■ Stop & Send',
    haTapHint: 'Tap to toggle  |  Tap detail icon for controls',
    haOn: '● ON',
    haOff: '○ OFF',
    haBack: '← Back',
    haBrightness: 'Brightness',
    haColorTemp: 'Color Temp',
    haFanSpeed: 'Fan Speed',
    haVolume: 'Volume',
    haFilter: 'Filter',
    haAuto: 'Auto Mode',
    haNight: 'Night Mode',
    haOscillate: 'Oscillate',
    haTimerOff: 'Timer: Off',
    haPrev: '<< Prev',
    haNext: 'Next >>',
    haMute: 'Mute',
    haMuted: 'Muted',
    haPlayMusic: 'Play Music',
    haStopAlarm: 'Stop Alarm',
    haWakeXiaoAi: 'Wake XiaoAi',
    haQuickCmds: 'Quick Commands',
    readerBookshelf: 'CrossPoint Bookshelf',
    readerWifiOff: 'Wi-Fi: Off (Power Saving)',
    readerQueueFlush: 'Flush Offline Notes',
    readerVoiceRecBanner: '● REC (max 60s) [Tap ■ or press OK to save]',
    readerVoiceRecStop: '■ Stop',
    usbTitle: 'USB Serial Sub-Display',
    usbSpec: '921600 baud · 800×480',
    usbWaiting: 'Waiting for Raspberry Pi / PC frame packets...',
    usbSupport: 'Supports 1-bit & 4-level Grayscale (zlib)',
    usbHint: 'Long-press OK or tap ••• to switch OS',
    usbStreaming: 'USB: 921600 Streaming Active (STKY/EVNT)',
    stockFreezeNote: '13:38 Close Frozen',
  },
};

// Exact 3-page 12-stock watchlist from config/stocks.example.json
export interface StockQuoteItem {
  code: string;
  name: string;
  nameEn: string;
  price: string;
  change: string;
  spark: number[];
}

export interface StockPageGroup {
  page: number;
  titleZh: string;
  titleEn: string;
  subtitleZh: string;
  subtitleEn: string;
  updatedAt: string;
  items: StockQuoteItem[];
}

export const STOCK_PAGES_DEFAULT: StockPageGroup[] = [
  {
    page: 1,
    titleZh: '大盤與核心指數',
    titleEn: 'Indices & Core ETFs',
    subtitleZh: '台灣與美股主要指數基準',
    subtitleEn: 'TW & US Benchmark Indices',
    updatedAt: '13:38',
    items: [
      { code: 'TWII', name: '加權指數', nameEn: 'TAIEX', price: '23,412', change: '+1.24%', spark: [23100, 23180, 23150, 23260, 23310, 23380, 23412] },
      { code: '0050', name: '元大台灣50', nameEn: 'Yuanta 0050', price: '196.80', change: '+1.45%', spark: [193.5, 194.2, 194.8, 195.1, 195.9, 196.3, 196.8] },
      { code: 'SPY', name: '標普500指數', nameEn: 'S&P 500 ETF', price: '598.40', change: '+0.62%', spark: [594, 595, 594.5, 596, 597.2, 598, 598.4] },
      { code: 'QQQ', name: '那斯達克100', nameEn: 'Nasdaq 100', price: '514.20', change: '+0.94%', spark: [508, 509.5, 510.2, 511.8, 512.5, 513.4, 514.2] },
    ],
  },
  {
    page: 2,
    titleZh: '大型權值與金融股',
    titleEn: 'Taiwan Large Caps',
    subtitleZh: '代表性成分股與金融基準',
    subtitleEn: 'TSMC, Foxconn, MediaTek, Fubon',
    updatedAt: '13:38',
    items: [
      { code: '2330', name: '台積電', nameEn: 'TSMC', price: '1,065', change: '+2.40%', spark: [1035, 1042, 1048, 1050, 1055, 1060, 1065] },
      { code: '2317', name: '鴻海', nameEn: 'Hon Hai', price: '214.50', change: '+1.18%', spark: [211, 212, 211.5, 213, 213.5, 214, 214.5] },
      { code: '2454', name: '聯發科', nameEn: 'MediaTek', price: '1,345', change: '-0.74%', spark: [1360, 1358, 1352, 1355, 1348, 1346, 1345] },
      { code: '2881', name: '富邦金', nameEn: 'Fubon Fin.', price: '92.40', change: '+0.54%', spark: [91.5, 91.8, 91.9, 92.0, 92.2, 92.3, 92.4] },
    ],
  },
  {
    page: 3,
    titleZh: '全球焦點代表',
    titleEn: 'Global Tech Leaders',
    subtitleZh: '追蹤全球大型科技指標',
    subtitleEn: 'NVDA, AAPL, MSFT, TSLA',
    updatedAt: '05:00',
    items: [
      { code: 'NVDA', name: '輝達 AI', nameEn: 'NVIDIA', price: '146.80', change: '+3.15%', spark: [141, 142.5, 143, 144.2, 145.1, 146, 146.8] },
      { code: 'AAPL', name: '蘋果', nameEn: 'Apple', price: '234.10', change: '+0.42%', spark: [232.8, 233.1, 233.5, 233.2, 233.8, 234, 234.1] },
      { code: 'MSFT', name: '微軟', nameEn: 'Microsoft', price: '428.50', change: '-0.35%', spark: [431, 430.2, 429.8, 429.5, 429, 428.8, 428.5] },
      { code: 'TSLA', name: '特斯拉', nameEn: 'Tesla', price: '342.60', change: '+1.85%', spark: [334, 336, 335, 338, 340, 341.5, 342.6] },
    ],
  },
];

// Exact 6 HA Smart Home devices from firmware/ota_1_voice/ota_1_voice.yaml
export type HaDeviceKind = 'light' | 'fan' | 'speaker';

export interface HaDeviceState {
  idx: number;
  entityId: string;
  nameZh: string;
  nameEn: string;
  kind: HaDeviceKind;
  on: boolean;
  // Light fine controls
  brightnessPct?: number;
  colorTempK?: number;
  // Fan fine controls (Dyson 9HR)
  fanSpeed?: number; // 1..10
  pm25?: number;
  aqi?: number;
  filterPct?: number;
  autoMode?: boolean;
  nightMode?: boolean;
  oscillate?: boolean;
  timerMin?: number;
  // Speaker fine controls (Xiaomi L09A)
  trackTitle?: string;
  volumePct?: number;
  muted?: boolean;
  playing?: boolean;
}

export const HA_DEVICES_DEFAULT: HaDeviceState[] = [
  {
    idx: 0,
    entityId: 'light.living_desk_lamp',
    nameZh: '客廳檯燈',
    nameEn: 'Living Light',
    kind: 'light',
    on: true,
    brightnessPct: 80,
    colorTempK: 4000,
  },
  {
    idx: 1,
    entityId: 'light.dining_room_light',
    nameZh: '餐廳燈',
    nameEn: 'Dining Light',
    kind: 'light',
    on: false,
    brightnessPct: 65,
    colorTempK: 3200,
  },
  {
    idx: 2,
    entityId: 'light.bedroom_desk_lamp',
    nameZh: '臥室檯燈',
    nameEn: 'Bedroom Lamp',
    kind: 'light',
    on: true,
    brightnessPct: 40,
    colorTempK: 2700,
  },
  {
    idx: 3,
    entityId: 'light.room_ceiling_light',
    nameZh: '房間燈',
    nameEn: 'Study Desk',
    kind: 'light',
    on: false,
    brightnessPct: 90,
    colorTempK: 5000,
  },
  {
    idx: 4,
    entityId: 'fan.smart_air_circulator',
    nameZh: '循環扇',
    nameEn: 'Circ. Fan',
    kind: 'fan',
    on: true,
    fanSpeed: 4,
    pm25: 12,
    aqi: 24,
    filterPct: 86,
    autoMode: true,
    nightMode: false,
    oscillate: true,
    timerMin: 0,
  },
  {
    idx: 5,
    entityId: 'media_player.smart_voice_speaker',
    nameZh: '音響',
    nameEn: 'Speaker',
    kind: 'speaker',
    on: true,
    playing: true,
    trackTitle: 'Lo-Fi Study Beats',
    volumePct: 42,
    muted: false,
  },
];

export interface ReaderBook {
  id: string;
  title: string;
  author: string;
  format: string;
  pages: string[];
}

export const READER_BOOKS_DEFAULT: ReaderBook[] = [
  {
    id: 'book_atomic',
    title: '原子習慣',
    author: 'James Clear',
    format: 'EPUB',
    pages: [
      '第一章：原子習慣的驚人力量\n\n每天都進步百分之一，一年後你會進步三十七倍；相反地，如果每天退步百分之一，一年後你會弱化到趨近於零。\n\n習慣是自我改善的複利。金錢透過複利倍增，習慣的效果也會隨著重複而倍增。在任何一天裡，它們似乎沒造成多大差異，但數個月、數年後所產生的影響卻極為可觀。',
      '第二章：改變習慣最有效的方法，是改變身份認同\n\n行為改變有三個層次：改變結果、改變過程、改變身份認同。多數人從結果出發，卻忘了真正持久的習慣來自於「你想成為什麼樣的人」。\n\n每一次行動，都是為你想成為的那個人投下一票。不需要完美，只需要多數票。',
      '第三章：建立好習慣的四個步驟\n\n1. 讓提示顯而易見\n2. 讓習慣有吸引力\n3. 讓行動輕而易舉\n4. 讓獎賞令人滿足\n\n在 3.97 吋電子紙上專注閱讀，沒有藍光干擾，隨時雙擊側鍵 OK 即可在頁面頂部錄製語音讀書筆記並自動同步至 SD 卡佇列。',
    ],
  },
  {
    id: 'book_sapiens',
    title: '人類大歷史',
    author: 'Yuval Noah Harari',
    format: 'EPUB',
    pages: [
      '認知革命：大約七萬年前，智人開始發展出全新的思維與溝通方式。虛構故事的能力讓數以萬計的陌生人能夠大規模協作，這正是人類站上食物鏈頂端的真正起點。',
      '農業革命：小麥馴化了人類，還是人類馴化了小麥？定居生活帶來人口激增，也誕生了文字、曆法與城市，徹底改寫了地球的生態格局。',
    ],
  },
  {
    id: 'book_design',
    title: '設計心理學',
    author: 'Don Norman',
    format: 'TXT',
    pages: [
      '日常物品的設計原則：可視性、回饋、概念模型與預設用途。好的介面不需要說明書，使用者一看便知如何操作，按下去就能立即獲得清楚回應。',
      '電子紙介面人體工學：在 235 PPI 的物理密度下，最小點擊熱區應不小於 9mm（約 83px），並避免局部刷新破壞 4 階灰階畫面，讓每一次刷新都俐落無殘影。',
    ],
  },
];

export interface VoiceMemoItem {
  id: string;
  time: string;
  text: string;
  synced: boolean;
}

export interface ForecastSlot {
  labelZh: string;
  labelEn: string;
  temp: number;
  pop: number;
  kind: 'sun' | 'cloud' | 'rain';
}

export interface FirmwareNvsSettings {
  locale: FirmwareLocale;
  clockView: 0 | 1; // 0 = Pure Design Clock, 1 = Memo & Agenda
  sleepStyle: SleepScreenStyle;
  nightSaver: boolean;
  clockCarousel: boolean;
  rotateSec: number;
  buzzerEnabled: boolean;
  quietAudioMute: boolean;
  nightClockSleep: boolean;
  quietWindow: string;
  vadAutoStop: boolean;
  imuTapWake: boolean;
  textOnlyReply: boolean;
  haLockMode: boolean;
}

export interface FirmwareSimState {
  // Active Quad-Boot partition & rebooting state
  slot: FirmwareSlot;
  rebootTarget: FirmwareSlot | null;

  // Unified Floating System Menu (sticky_menu.h)
  menuOpen: boolean;
  menuSelectedIdx: number; // 0: ota_0, 1: ota_1, 2: ota_2, 3: Sleep

  // Sleep state (Style-2 Perpetual Calendar / Custom Image)
  sleeping: boolean;

  // Virtual Hardware Sensors & Clock
  simDateIso: string; // e.g. '2026-10-10T10:25:00+08:00'
  batteryPct: number;
  charging: boolean;
  usbPower: boolean;
  indoorTemp: number;
  indoorHum: number;
  outdoorMin: number;
  outdoorMax: number;
  outdoorPop: number;
  outdoorWeatherZh: string;
  outdoorWeatherEn: string;
  wifiRssi: number;
  forecast: ForecastSlot[];

  // Shared NVS Settings ("sticky_boot")
  nvs: FirmwareNvsSettings;

  // ota_0 Dashboard sub-views
  ota0SubView: 'dashboard' | 'settings' | 'web_studio' | 'usb_display';
  ota0Page: number; // 0 = Clock/Memo, 1..3 = Stock Pages 1..3
  localSettingsPage: 0 | 1;
  localSettingsSel: number;
  memoRecording: boolean;
  memos: VoiceMemoItem[];
  agendas: { time: string; title: string }[];
  stockPages: StockPageGroup[];
  piSyncMeta?: { syncedAt: string; timezone?: string; sourceUrl: string };

  // ota_1 Voice & Smart Home
  ota1Page: 0 | 1 | 2; // 0 = Voice AI, 1 = HA Smart Home, 2 = Device Status
  haDetailDevIdx: number | null; // null = Layer 1 (6-card grid), 0..5 = Layer 2 Fine Control
  voiceStatus: 'idle' | 'listening' | 'thinking' | 'done';
  voiceLastQuestion: string;
  voiceLastReply: string;
  haDevices: HaDeviceState[];

  // ota_2 CrossPoint Reader
  ota2View: 'bookshelf' | 'reader';
  activeBookId: string;
  bookPageIndices: Record<string, number>;
  readerVertical: boolean;
  readerVoiceNoteRecording: boolean;
  readerOfflineQueueCount: number;

  // ota_3 USB Sub-Display
  usbStreamingActive: boolean;
  usbFrameCount: number;

  // Event feedback for visual flash & buzzer
  lastRefreshType: 'none' | 'partial_1bit' | 'full_4g';
  lastRefreshSeq: number;
  lastToast: string | null;
}

export const NVS_STORAGE_KEY = 'sticky_boot_nvs_v3';

export const DEFAULT_NVS: FirmwareNvsSettings = {
  locale: 'zh-TW',
  clockView: 0,
  sleepStyle: 'calendar',
  nightSaver: false,
  clockCarousel: false,
  rotateSec: 30,
  buzzerEnabled: true,
  quietAudioMute: true,
  nightClockSleep: true,
  quietWindow: '00:00-06:00',
  vadAutoStop: true,
  imuTapWake: true,
  textOnlyReply: false,
  haLockMode: false,
};

export function loadNvsFromStorage(): FirmwareNvsSettings {
  try {
    if (typeof window === 'undefined') return { ...DEFAULT_NVS };
    const raw = window.localStorage.getItem(NVS_STORAGE_KEY);
    if (!raw) return { ...DEFAULT_NVS };
    return { ...DEFAULT_NVS, ...(JSON.parse(raw) as Partial<FirmwareNvsSettings>) };
  } catch {
    return { ...DEFAULT_NVS };
  }
}

export function saveNvsToStorage(nvs: FirmwareNvsSettings): void {
  try {
    if (typeof window !== 'undefined') {
      window.localStorage.setItem(NVS_STORAGE_KEY, JSON.stringify(nvs));
    }
  } catch {
    // ignore storage quota
  }
}

export function createInitialFirmwareState(
  initialSlot: FirmwareSlot = 'ota_0',
  nvsOverrides?: Partial<FirmwareNvsSettings>
): FirmwareSimState {
  return {
    slot: initialSlot,
    rebootTarget: null,
    menuOpen: false,
    menuSelectedIdx: 0,
    sleeping: false,
    simDateIso: '2026-10-10T10:25:00+08:00',
    batteryPct: 84,
    charging: false,
    usbPower: false,
    indoorTemp: 24.6,
    indoorHum: 54,
    outdoorMin: 21,
    outdoorMax: 27,
    outdoorPop: 20,
    outdoorWeatherZh: '多雲時晴',
    outdoorWeatherEn: 'Partly Cloudy',
    wifiRssi: -58,
    forecast: [
      { labelZh: '12:00', labelEn: '12:00', temp: 27, pop: 10, kind: 'sun' },
      { labelZh: '15:00', labelEn: '15:00', temp: 25, pop: 20, kind: 'cloud' },
      { labelZh: '18:00', labelEn: '18:00', temp: 22, pop: 40, kind: 'rain' },
    ],
    nvs: { ...DEFAULT_NVS, ...nvsOverrides },
    ota0SubView: 'dashboard',
    stockPages: STOCK_PAGES_DEFAULT,
    ota0Page: 0,
    localSettingsPage: 0,
    localSettingsSel: 0,
    memoRecording: false,
    memos: [
      { id: 'm1', time: '09:15', text: '下週二前確認 PCB 面板公差與外殼卡榫', synced: true },
      { id: 'm2', time: '08:40', text: '採購 SHT41 溫濕度模組與矽膠側鍵樣品', synced: true },
    ],
    agendas: [
      { time: '14:00', title: 'reTerminal Sticky v2 韌體發佈檢視' },
      { time: '17:30', title: '長輩家電面板實機字體測試' },
    ],
    ota1Page: 1, // Default to HA Smart Home Layer 1 when entering ota_1 directly, or voice
    haDetailDevIdx: null,
    voiceStatus: 'idle',
    voiceLastQuestion: '幫我打開客廳檯燈，亮度調到 80%',
    voiceLastReply: '✓ 已開啟客廳檯燈（亮度 80%、色溫 4000K）',
    haDevices: HA_DEVICES_DEFAULT.map((d) => ({ ...d })),
    ota2View: 'bookshelf',
    activeBookId: 'book_atomic',
    bookPageIndices: { book_atomic: 0, book_sapiens: 0, book_design: 0 },
    readerVertical: false,
    readerVoiceNoteRecording: false,
    readerOfflineQueueCount: 2,
    usbStreamingActive: false,
    usbFrameCount: 0,
    lastRefreshType: 'none',
    lastRefreshSeq: 0,
    lastToast: null,
  };
}

export type FirmwareAction =
  | { type: 'PRESS_KEY'; key: 'KEY_OK' | 'KEY_UP' | 'KEY_DOWN'; hold?: 'short' | 'medium' | 'long' }
  | { type: 'TOGGLE_MENU'; open?: boolean }
  | { type: 'MENU_SELECT_ROW'; idx: number }
  | { type: 'MENU_OPEN_SETTINGS' }
  | { type: 'MENU_OPEN_WEB_STUDIO' }
  | { type: 'OTA0_OPEN_USB_DISPLAY' }
  | { type: 'BOOT_SLOT'; slot: FirmwareSlot; instant?: boolean }
  | { type: 'COMPLETE_REBOOT' }
  | { type: 'ENTER_SLEEP'; style?: SleepScreenStyle }
  | { type: 'WAKE_FROM_SLEEP' }
  | { type: 'SET_OTA0_PAGE'; page: number }
  | { type: 'TOGGLE_CLOCK_VIEW' }
  | { type: 'TOGGLE_MEMO_RECORDING'; cancel?: boolean }
  | { type: 'LOCAL_SETTING_TOGGLE'; globalIdx: number }
  | { type: 'LOCAL_SETTINGS_PAGE'; page: 0 | 1 }
  | { type: 'EXIT_OTA0_SUBVIEW' }
  | { type: 'SET_OTA1_PAGE'; page: 0 | 1 | 2 }
  | { type: 'HA_TOGGLE_DEVICE'; idx: number }
  | { type: 'HA_OPEN_DETAIL'; idx: number | null }
  | { type: 'HA_UPDATE_DEVICE'; idx: number; patch: Partial<HaDeviceState> }
  | { type: 'VOICE_START_OR_STOP' }
  | { type: 'VOICE_SEND_COMMAND'; text: string }
  | { type: 'READER_OPEN_BOOK'; bookId: string }
  | { type: 'READER_BACK_SHELF' }
  | { type: 'READER_TURN_PAGE'; delta: -1 | 1 }
  | { type: 'READER_TOGGLE_VERTICAL' }
  | { type: 'READER_TOGGLE_VOICE_NOTE' }
  | { type: 'READER_FLUSH_QUEUE' }
  | { type: 'USB_TOGGLE_STREAM' }
  | { type: 'UPDATE_SENSORS'; patch: Partial<Pick<FirmwareSimState, 'batteryPct' | 'charging' | 'usbPower' | 'indoorTemp' | 'indoorHum' | 'outdoorMin' | 'outdoorMax' | 'outdoorPop' | 'simDateIso'>> }
  | { type: 'UPDATE_NVS'; patch: Partial<FirmwareNvsSettings> }
  | {
      type: 'SYNC_FROM_PI';
      payload: {
        stockPages?: StockPageGroup[];
        memos?: VoiceMemoItem[];
        agendas?: { time: string; title: string }[];
        outdoorMin?: number;
        outdoorMax?: number;
        outdoorPop?: number;
        outdoorWeatherZh?: string;
        outdoorWeatherEn?: string;
        forecast?: ForecastSlot[];
        locale?: FirmwareLocale;
        simDateIso?: string;
        timezone?: string;
        sourceUrl?: string;
      };
    };

function bump(
  state: FirmwareSimState,
  refresh: 'partial_1bit' | 'full_4g',
  toast: string | null = null
): Pick<FirmwareSimState, 'lastRefreshType' | 'lastRefreshSeq' | 'lastToast'> {
  return {
    lastRefreshType: refresh,
    lastRefreshSeq: state.lastRefreshSeq + 1,
    lastToast: toast,
  };
}

function applyVoiceCommandToState(
  state: FirmwareSimState,
  rawText: string
): FirmwareSimState {
  const text = rawText.trim();
  if (!text) return state;
  const en = state.nvs.locale === 'en-US';
  const devices = state.haDevices.map((d) => ({ ...d }));
  let replyZh = `已收到：「${text}」— 目前室內 ${state.indoorTemp.toFixed(1)}°C、濕度 ${state.indoorHum}%`;
  let replyEn = `Received: "${text}" — Indoor ${state.indoorTemp.toFixed(1)}°C, Hum ${state.indoorHum}%`;

  const turnOff = /關|停|off|close|stop/i.test(text);
  const turnOn = /開|亮|啟|播|on|open|play/i.test(text);

  if (/客廳|living/i.test(text)) {
    devices[0].on = turnOff ? false : true;
    replyZh = devices[0].on ? '✓ 已開啟客廳檯燈（亮度 80%）' : '✓ 已關閉客廳檯燈';
    replyEn = devices[0].on ? '✓ Living Light turned ON (80%)' : '✓ Living Light turned OFF';
  } else if (/餐廳|dining/i.test(text)) {
    devices[1].on = turnOff ? false : true;
    replyZh = devices[1].on ? '✓ 已開啟餐廳燈' : '✓ 已關閉餐廳燈';
    replyEn = devices[1].on ? '✓ Dining Light turned ON' : '✓ Dining Light turned OFF';
  } else if (/臥室|bedroom/i.test(text)) {
    devices[2].on = turnOff ? false : true;
    replyZh = devices[2].on ? '✓ 已開啟臥室檯燈' : '✓ 已關閉臥室檯燈';
    replyEn = devices[2].on ? '✓ Bedroom Lamp turned ON' : '✓ Bedroom Lamp turned OFF';
  } else if (/房間|書房|study/i.test(text)) {
    devices[3].on = turnOff ? false : true;
    replyZh = devices[3].on ? '✓ 已開啟房間燈' : '✓ 已關閉房間燈';
    replyEn = devices[3].on ? '✓ Study Desk turned ON' : '✓ Study Desk turned OFF';
  } else if (/扇|風|fan/i.test(text)) {
    devices[4].on = turnOff ? false : true;
    replyZh = devices[4].on ? `✓ 已開啟循環扇（風速 ${devices[4].fanSpeed ?? 4} 檔）` : '✓ 已關閉循環扇';
    replyEn = devices[4].on ? `✓ Circ. Fan ON (Speed ${devices[4].fanSpeed ?? 4})` : '✓ Circ. Fan OFF';
  } else if (/音|音樂|小愛|speaker|music/i.test(text)) {
    devices[5].playing = turnOff ? false : true;
    devices[5].on = true;
    replyZh = devices[5].playing ? '✓ 小愛音響已開始播放音樂' : '✓ 已暫停音響播放';
    replyEn = devices[5].playing ? '✓ Speaker playing music' : '✓ Speaker paused';
  } else if (/全部|全關|all off/i.test(text) && turnOff) {
    devices.forEach((d) => {
      d.on = false;
      if (d.kind === 'speaker') d.playing = false;
    });
    replyZh = '✓ 已關閉所有家電設備';
    replyEn = '✓ All Smart Home devices turned OFF';
  } else if (/備忘|記一下|memo|note/i.test(text)) {
    const newMemo: VoiceMemoItem = {
      id: `m_${Date.now()}`,
      time: state.simDateIso.slice(11, 16),
      text: text.replace(/^(記一下|備忘錄?[:：]?\s*)/i, ''),
      synced: true,
    };
    return {
      ...state,
      slot: 'ota_1',
      ota1Page: 0,
      voiceStatus: 'done',
      voiceLastQuestion: text,
      voiceLastReply: en ? '✓ Saved to AI Voice Memos' : '✓ 已自動轉錄並儲存至備忘錄',
      memos: [newMemo, ...state.memos.slice(0, 5)],
      ...bump(state, 'partial_1bit', en ? 'Voice Memo Saved' : '✓ AI 語音備忘已存檔'),
    };
  } else if (turnOn && /燈|light/i.test(text)) {
    devices[0].on = true;
    replyZh = '✓ 已開啟客廳檯燈';
    replyEn = '✓ Living Light turned ON';
  }

  return {
    ...state,
    haDevices: devices,
    voiceStatus: 'done',
    voiceLastQuestion: text,
    voiceLastReply: en ? replyEn : replyZh,
    ...bump(state, 'partial_1bit', en ? replyEn : replyZh),
  };
}

export function getLocalSettingRows(state: FirmwareSimState): { idx: number; label: string; value: string }[] {
  const en = state.nvs.locale === 'en-US';
  const n = state.nvs;
  return [
    { idx: 0, label: en ? 'Language' : '介面語言', value: n.locale },
    { idx: 1, label: en ? 'Sleep Screen' : '待機休眠畫面', value: n.sleepStyle === 'calendar' ? (en ? 'Lunar Cal' : '萬年曆') : (en ? 'Custom Img' : '自訂圖片') },
    { idx: 2, label: en ? 'Clock View' : '時鐘檢視模式', value: n.clockView === 0 ? (en ? 'Pure Dial' : '極簡時鐘') : (en ? 'Memo View' : '備忘行程') },
    { idx: 3, label: en ? 'Clock Carousel' : '日間自動輪播', value: n.clockCarousel ? (en ? 'ON' : '開') : (en ? 'OFF' : '關') },
    { idx: 4, label: en ? 'Rotate Interval' : '輪播間隔', value: `${n.rotateSec}s` },
    { idx: 5, label: en ? 'Buzzer Beep' : '按鍵提示音', value: n.buzzerEnabled ? (en ? 'ON' : '開') : (en ? 'Mute' : '靜音') },
    { idx: 6, label: en ? 'Night Saver' : '夜間節電模式', value: n.nightSaver ? (en ? 'ON' : '開') : (en ? 'OFF' : '關') },
    { idx: 7, label: en ? 'Night Clock Sleep' : '夜間停鐘節電', value: n.nightClockSleep ? (en ? 'Pause' : '休眠停鐘') : (en ? '24h Tick' : '全時跳分') },
    { idx: 8, label: en ? 'Quiet Window' : '夜間停鐘時段', value: n.quietWindow },
    { idx: 9, label: en ? 'VAD Auto-Stop' : '靜音自動停錄', value: n.vadAutoStop ? (en ? 'ON' : '開') : (en ? 'OFF' : '關') },
    { idx: 10, label: en ? 'IMU Tap Wake' : '雙擊喚醒翻頁', value: n.imuTapWake ? (en ? 'ON' : '開') : (en ? 'OFF' : '關') },
    { idx: 11, label: en ? 'Text-Only Reply' : '僅文字回覆', value: n.textOnlyReply ? (en ? 'ON' : '開') : (en ? 'OFF' : '關') },
  ];
}

function toggleLocalSetting(nvs: FirmwareNvsSettings, globalIdx: number): FirmwareNvsSettings {
  switch (globalIdx) {
    case 0:
      return { ...nvs, locale: nvs.locale === 'zh-TW' ? 'en-US' : 'zh-TW' };
    case 1:
      return { ...nvs, sleepStyle: nvs.sleepStyle === 'calendar' ? 'custom_image' : 'calendar' };
    case 2:
      return { ...nvs, clockView: nvs.clockView === 0 ? 1 : 0 };
    case 3:
      return { ...nvs, clockCarousel: !nvs.clockCarousel };
    case 4: {
      const next = nvs.rotateSec === 15 ? 30 : nvs.rotateSec === 30 ? 60 : 15;
      return { ...nvs, rotateSec: next };
    }
    case 5:
      return { ...nvs, buzzerEnabled: !nvs.buzzerEnabled };
    case 6:
      return { ...nvs, nightSaver: !nvs.nightSaver };
    case 7:
      return { ...nvs, nightClockSleep: !nvs.nightClockSleep };
    case 8:
      return { ...nvs, quietWindow: nvs.quietWindow === '00:00-06:00' ? '23:00-07:00' : '00:00-06:00' };
    case 9:
      return { ...nvs, vadAutoStop: !nvs.vadAutoStop };
    case 10:
      return { ...nvs, imuTapWake: !nvs.imuTapWake };
    case 11:
      return { ...nvs, textOnlyReply: !nvs.textOnlyReply };
    default:
      return nvs;
  }
}

export function firmwareReducer(state: FirmwareSimState, action: FirmwareAction): FirmwareSimState {
  const tr = FIRMWARE_I18N[state.nvs.locale];

  switch (action.type) {
    case 'WAKE_FROM_SLEEP':
      if (!state.sleeping) return state;
      return {
        ...state,
        sleeping: false,
        menuOpen: false,
        ...bump(state, 'full_4g', state.nvs.locale === 'en-US' ? 'Woke from Deep Sleep' : '已從深度休眠喚醒'),
      };

    case 'ENTER_SLEEP':
      return {
        ...state,
        sleeping: true,
        menuOpen: false,
        rebootTarget: null,
        nvs: action.style ? { ...state.nvs, sleepStyle: action.style } : state.nvs,
        ...bump(state, 'full_4g', tr.enteringSleep),
      };

    case 'TOGGLE_MENU': {
      const nextOpen = action.open !== undefined ? action.open : !state.menuOpen;
      const defaultIdx =
        state.slot === 'ota_0' ? 0 : state.slot === 'ota_1' ? 1 : state.slot === 'ota_2' ? 2 : 3;
      return {
        ...state,
        sleeping: false,
        menuOpen: nextOpen,
        menuSelectedIdx: nextOpen ? defaultIdx : state.menuSelectedIdx,
        ...bump(state, 'partial_1bit', nextOpen ? '開啟統一浮動系統選單 (•••)' : '關閉系統選單'),
      };
    }

    case 'MENU_SELECT_ROW': {
      const row = action.idx;
      if (row === 4) {
        return firmwareReducer(state, { type: 'ENTER_SLEEP' });
      }
      const slots: FirmwareSlot[] = ['ota_0', 'ota_1', 'ota_2'];
      const target = slots[row] ?? 'ota_0';
      if (target === state.slot) {
        return {
          ...state,
          menuOpen: false,
          ota0SubView: 'dashboard',
          ...bump(state, 'partial_1bit', `${tr.currentBadge}`),
        };
      }
      return {
        ...state,
        menuOpen: false,
        rebootTarget: target,
        ...bump(state, 'full_4g', `${tr.switchingPrefix} ${target}`),
      };
    }

    case 'MENU_OPEN_SETTINGS':
      return {
        ...state,
        slot: 'ota_0',
        menuOpen: false,
        sleeping: false,
        ota0SubView: 'settings',
        localSettingsPage: 0,
        localSettingsSel: 0,
        ...bump(state, 'full_4g', tr.titleLocalSettings),
      };

    case 'OTA0_OPEN_USB_DISPLAY':
      return {
        ...state,
        slot: 'ota_0',
        menuOpen: false,
        sleeping: false,
        ota0SubView: 'usb_display',
        ...bump(state, 'partial_1bit', '切換至 ota_0 USB 副屏模式'),
      };

    case 'MENU_OPEN_WEB_STUDIO':
      return {
        ...state,
        slot: 'ota_0',
        menuOpen: false,
        sleeping: false,
        ota0SubView: 'web_studio',
        ...bump(state, 'full_4g', tr.titleWebStudio),
      };

    case 'BOOT_SLOT': {
      if (action.instant) {
        return {
          ...state,
          slot: action.slot,
          rebootTarget: null,
          menuOpen: false,
          sleeping: false,
          ota0SubView: 'dashboard',
          haDetailDevIdx: null,
          ...bump(state, 'full_4g', `已啟動分區：${action.slot}`),
        };
      }
      return {
        ...state,
        menuOpen: false,
        sleeping: false,
        rebootTarget: action.slot,
        ...bump(state, 'full_4g', `${tr.switchingPrefix} ${action.slot}`),
      };
    }

    case 'COMPLETE_REBOOT': {
      if (!state.rebootTarget) return state;
      return {
        ...state,
        slot: state.rebootTarget,
        rebootTarget: null,
        ota0SubView: 'dashboard',
        haDetailDevIdx: null,
        ...bump(state, 'full_4g', `已進入 ${state.rebootTarget}`),
      };
    }

    case 'SET_OTA0_PAGE':
      return {
        ...state,
        slot: 'ota_0',
        ota0SubView: 'dashboard',
        ota0Page: ((action.page % 4) + 4) % 4,
        ...bump(state, 'full_4g', null),
      };

    case 'TOGGLE_CLOCK_VIEW': {
      const nextView: 0 | 1 = state.nvs.clockView === 0 ? 1 : 0;
      return {
        ...state,
        nvs: { ...state.nvs, clockView: nextView },
        memoRecording: false,
        ...bump(state, 'full_4g', nextView === 0 ? tr.btnBackClock : tr.titleMemo),
      };
    }

    case 'TOGGLE_MEMO_RECORDING': {
      if (!state.memoRecording) {
        return {
          ...state,
          nvs: { ...state.nvs, clockView: 1 },
          memoRecording: true,
          ...bump(state, 'partial_1bit', tr.recActiveTitle),
        };
      }
      if (action.cancel) {
        return {
          ...state,
          memoRecording: false,
          ...bump(state, 'partial_1bit', tr.recCancel),
        };
      }
      const newMemo: VoiceMemoItem = {
        id: `memo_${Date.now()}`,
        time: state.simDateIso.slice(11, 16),
        text:
          state.nvs.locale === 'en-US'
            ? 'New voice note transcribed via Sticky AI'
            : '語音備忘：記得確認週五電子紙外殼打樣進度',
        synced: true,
      };
      return {
        ...state,
        memoRecording: false,
        memos: [newMemo, ...state.memos.slice(0, 5)],
        ...bump(state, 'partial_1bit', state.nvs.locale === 'en-US' ? '✓ Voice memo saved' : '✓ AI 備忘錄已存 SD 卡'),
      };
    }

    case 'LOCAL_SETTING_TOGGLE': {
      const nextNvs = toggleLocalSetting(state.nvs, action.globalIdx);
      return {
        ...state,
        nvs: nextNvs,
        ...bump(state, 'partial_1bit', null),
      };
    }

    case 'LOCAL_SETTINGS_PAGE':
      return {
        ...state,
        localSettingsPage: action.page,
        localSettingsSel: 0,
        ...bump(state, 'partial_1bit', null),
      };

    case 'EXIT_OTA0_SUBVIEW':
      return {
        ...state,
        ota0SubView: 'dashboard',
        ...bump(state, 'full_4g', null),
      };

    case 'SET_OTA1_PAGE':
      return {
        ...state,
        slot: 'ota_1',
        ota1Page: action.page,
        haDetailDevIdx: null,
        ...bump(state, 'full_4g', null),
      };

    case 'HA_TOGGLE_DEVICE': {
      const nextDevices = state.haDevices.map((d) => {
        if (d.idx !== action.idx) return d;
        if (d.kind === 'speaker') {
          const nextPlay = !d.playing;
          return { ...d, on: true, playing: nextPlay };
        }
        return { ...d, on: !d.on };
      });
      const target = nextDevices[action.idx];
      const name = state.nvs.locale === 'en-US' ? target.nameEn : target.nameZh;
      const onState = target.kind === 'speaker' ? target.playing : target.on;
      return {
        ...state,
        haDevices: nextDevices,
        ...bump(state, 'partial_1bit', `${name}：${onState ? tr.haOn : tr.haOff}`),
      };
    }

    case 'HA_OPEN_DETAIL':
      return {
        ...state,
        haDetailDevIdx: action.idx,
        ...bump(state, 'full_4g', null),
      };

    case 'HA_UPDATE_DEVICE': {
      const nextDevices = state.haDevices.map((d) =>
        d.idx === action.idx ? { ...d, ...action.patch } : d
      );
      return {
        ...state,
        haDevices: nextDevices,
        ...bump(state, 'partial_1bit', null),
      };
    }

    case 'VOICE_START_OR_STOP': {
      if (state.voiceStatus === 'listening') {
        return applyVoiceCommandToState(
          state,
          state.nvs.locale === 'en-US' ? 'Turn on living light' : '打開客廳檯燈'
        );
      }
      return {
        ...state,
        slot: 'ota_1',
        ota1Page: 0,
        voiceStatus: 'listening',
        ...bump(state, 'partial_1bit', tr.voiceListening),
      };
    }

    case 'VOICE_SEND_COMMAND':
      return applyVoiceCommandToState({ ...state, slot: 'ota_1', ota1Page: 0 }, action.text);

    case 'READER_OPEN_BOOK':
      return {
        ...state,
        slot: 'ota_2',
        ota2View: 'reader',
        activeBookId: action.bookId,
        ...bump(state, 'full_4g', null),
      };

    case 'READER_BACK_SHELF':
      return {
        ...state,
        ota2View: 'bookshelf',
        readerVoiceNoteRecording: false,
        ...bump(state, 'full_4g', null),
      };

    case 'READER_TURN_PAGE': {
      const book = READER_BOOKS_DEFAULT.find((b) => b.id === state.activeBookId) ?? READER_BOOKS_DEFAULT[0];
      const cur = state.bookPageIndices[book.id] ?? 0;
      const next = Math.max(0, Math.min(book.pages.length - 1, cur + action.delta));
      return {
        ...state,
        bookPageIndices: { ...state.bookPageIndices, [book.id]: next },
        ...bump(state, 'partial_1bit', `${book.title} (${next + 1}/${book.pages.length})`),
      };
    }

    case 'READER_TOGGLE_VERTICAL':
      return {
        ...state,
        readerVertical: !state.readerVertical,
        ...bump(state, 'full_4g', null),
      };

    case 'READER_TOGGLE_VOICE_NOTE': {
      const nextRec = !state.readerVoiceNoteRecording;
      return {
        ...state,
        readerVoiceNoteRecording: nextRec,
        readerOfflineQueueCount: nextRec ? state.readerOfflineQueueCount : state.readerOfflineQueueCount + 1,
        ...bump(
          state,
          'partial_1bit',
          nextRec ? '● 閱讀語音筆記錄音中...' : '○ 語音筆記已加入離線佇列 (/notes/queue)'
        ),
      };
    }

    case 'READER_FLUSH_QUEUE':
      return {
        ...state,
        readerOfflineQueueCount: 0,
        ...bump(state, 'partial_1bit', state.nvs.locale === 'en-US' ? '✓ Offline notes archived' : '✓ 離線筆記已全部補傳並歸檔'),
      };

    case 'USB_TOGGLE_STREAM':
      return {
        ...state,
        usbStreamingActive: !state.usbStreamingActive,
        usbFrameCount: !state.usbStreamingActive ? state.usbFrameCount + 1 : state.usbFrameCount,
        ...bump(state, 'partial_1bit', !state.usbStreamingActive ? tr.usbStreaming : tr.usbWaiting),
      };

    case 'UPDATE_SENSORS':
      return { ...state, ...action.patch };

    case 'UPDATE_NVS':
      return { ...state, nvs: { ...state.nvs, ...action.patch } };

    case 'PRESS_KEY': {
      const hold = action.hold ?? 'short';

      // Any key wakes from sleep
      if (state.sleeping) {
        return firmwareReducer(state, { type: 'WAKE_FROM_SLEEP' });
      }

      // Authentic hardware OK hold stages (ota_1 ok_hold_watch & ota_0/2/3):
      // Long hold OK -> Deep Sleep; Medium hold OK -> Toggle System Menu (•••)
      if (action.key === 'KEY_OK' && hold === 'long') {
        return firmwareReducer(state, { type: 'ENTER_SLEEP' });
      }
      if (action.key === 'KEY_OK' && hold === 'medium') {
        return firmwareReducer(state, { type: 'TOGGLE_MENU' });
      }

      // Unified System Menu navigation
      if (state.menuOpen) {
        if (action.key === 'KEY_UP') {
          return {
            ...state,
            menuSelectedIdx: (state.menuSelectedIdx + 3) % 4,
            ...bump(state, 'partial_1bit', null),
          };
        }
        if (action.key === 'KEY_DOWN') {
          return {
            ...state,
            menuSelectedIdx: (state.menuSelectedIdx + 1) % 4,
            ...bump(state, 'partial_1bit', null),
          };
        }
        if (action.key === 'KEY_OK') {
          return firmwareReducer(state, { type: 'MENU_SELECT_ROW', idx: state.menuSelectedIdx });
        }
      }

      // Per-slot authentic hardware key bindings
      if (state.slot === 'ota_0') {
        if (state.ota0SubView === 'web_studio') {
          return firmwareReducer(state, { type: 'EXIT_OTA0_SUBVIEW' });
        }
        if (state.ota0SubView === 'settings') {
          const perPage = 6;
          if (action.key === 'KEY_UP') {
            return { ...state, localSettingsSel: (state.localSettingsSel + perPage - 1) % perPage, ...bump(state, 'partial_1bit', null) };
          }
          if (action.key === 'KEY_DOWN') {
            return { ...state, localSettingsSel: (state.localSettingsSel + 1) % perPage, ...bump(state, 'partial_1bit', null) };
          }
          if (action.key === 'KEY_OK') {
            const globalIdx = state.localSettingsPage * perPage + state.localSettingsSel;
            return firmwareReducer(state, { type: 'LOCAL_SETTING_TOGGLE', globalIdx });
          }
        }
        if (state.memoRecording) {
          if (action.key === 'KEY_OK') return firmwareReducer(state, { type: 'TOGGLE_MEMO_RECORDING', cancel: false });
          if (action.key === 'KEY_UP') return firmwareReducer(state, { type: 'TOGGLE_MEMO_RECORDING', cancel: true });
        }
        if (action.key === 'KEY_UP') {
          return firmwareReducer(state, { type: 'SET_OTA0_PAGE', page: state.ota0Page - 1 });
        }
        if (action.key === 'KEY_DOWN') {
          return firmwareReducer(state, { type: 'SET_OTA0_PAGE', page: state.ota0Page + 1 });
        }
        if (action.key === 'KEY_OK') {
          // Short-press OK in ota_0 -> Fast-PTT shortcut to ota_1 Voice Chat!
          return {
            ...state,
            slot: 'ota_1',
            ota1Page: 0,
            voiceStatus: 'listening',
            ...bump(state, 'full_4g', state.nvs.locale === 'en-US' ? 'Fast-PTT → Voice AI' : 'Fast-PTT：直通語音對話終端'),
          };
        }
      }

      if (state.slot === 'ota_1') {
        if (state.haDetailDevIdx !== null) {
          if (action.key === 'KEY_OK') {
            return firmwareReducer(state, { type: 'HA_TOGGLE_DEVICE', idx: state.haDetailDevIdx });
          }
          const dev = state.haDevices[state.haDetailDevIdx];
          const delta = action.key === 'KEY_UP' ? 1 : -1;
          if (dev.kind === 'light') {
            const nextB = Math.max(10, Math.min(100, (dev.brightnessPct ?? 80) + delta * 10));
            return firmwareReducer(state, { type: 'HA_UPDATE_DEVICE', idx: dev.idx, patch: { brightnessPct: nextB, on: true } });
          }
          if (dev.kind === 'fan') {
            const nextS = Math.max(1, Math.min(10, (dev.fanSpeed ?? 4) + delta));
            return firmwareReducer(state, { type: 'HA_UPDATE_DEVICE', idx: dev.idx, patch: { fanSpeed: nextS, on: true } });
          }
          if (dev.kind === 'speaker') {
            const nextV = Math.max(0, Math.min(100, (dev.volumePct ?? 40) + delta * 10));
            return firmwareReducer(state, { type: 'HA_UPDATE_DEVICE', idx: dev.idx, patch: { volumePct: nextV, muted: false } });
          }
        }
        if (action.key === 'KEY_UP') {
          const next = ((state.ota1Page + 2) % 3) as 0 | 1 | 2;
          return firmwareReducer(state, { type: 'SET_OTA1_PAGE', page: next });
        }
        if (action.key === 'KEY_DOWN') {
          const next = ((state.ota1Page + 1) % 3) as 0 | 1 | 2;
          return firmwareReducer(state, { type: 'SET_OTA1_PAGE', page: next });
        }
        if (action.key === 'KEY_OK') {
          if (state.ota1Page === 0) {
            return firmwareReducer(state, { type: 'VOICE_START_OR_STOP' });
          }
          if (state.ota1Page === 1) {
            return firmwareReducer(state, { type: 'HA_TOGGLE_DEVICE', idx: 0 });
          }
          return { ...state, ...bump(state, 'full_4g', '已重新整理設備狀態') };
        }
      }

      if (state.slot === 'ota_2') {
        if (state.ota2View === 'reader') {
          if (action.key === 'KEY_UP') return firmwareReducer(state, { type: 'READER_TURN_PAGE', delta: -1 });
          if (action.key === 'KEY_DOWN') return firmwareReducer(state, { type: 'READER_TURN_PAGE', delta: 1 });
          if (action.key === 'KEY_OK') return firmwareReducer(state, { type: 'READER_TOGGLE_VOICE_NOTE' });
        } else {
          const curIdx = READER_BOOKS_DEFAULT.findIndex((b) => b.id === state.activeBookId);
          if (action.key === 'KEY_UP') {
            const next = READER_BOOKS_DEFAULT[(curIdx + READER_BOOKS_DEFAULT.length - 1) % READER_BOOKS_DEFAULT.length];
            return { ...state, activeBookId: next.id, ...bump(state, 'partial_1bit', null) };
          }
          if (action.key === 'KEY_DOWN') {
            const next = READER_BOOKS_DEFAULT[(curIdx + 1) % READER_BOOKS_DEFAULT.length];
            return { ...state, activeBookId: next.id, ...bump(state, 'partial_1bit', null) };
          }
          if (action.key === 'KEY_OK') {
            return firmwareReducer(state, { type: 'READER_OPEN_BOOK', bookId: state.activeBookId });
          }
        }
      }

      if (state.slot === 'ota_0' && state.ota0SubView === 'usb_display') {
        if (action.key === 'KEY_OK') {
          return firmwareReducer(state, { type: 'USB_TOGGLE_STREAM' });
        }
      }

      return state;
    }

    case 'SYNC_FROM_PI': {
      const p = action.payload;
      const nextNvs = p.locale ? { ...state.nvs, locale: p.locale } : state.nvs;
      if (p.locale) saveNvsToStorage(nextNvs);
      return {
        ...state,
        nvs: nextNvs,
        stockPages: p.stockPages && p.stockPages.length > 0 ? p.stockPages : state.stockPages,
        memos: p.memos !== undefined ? p.memos : state.memos,
        agendas: p.agendas && p.agendas.length > 0 ? p.agendas : state.agendas,
        outdoorMin: p.outdoorMin ?? state.outdoorMin,
        outdoorMax: p.outdoorMax ?? state.outdoorMax,
        outdoorPop: p.outdoorPop ?? state.outdoorPop,
        outdoorWeatherZh: p.outdoorWeatherZh ?? state.outdoorWeatherZh,
        outdoorWeatherEn: p.outdoorWeatherEn ?? state.outdoorWeatherEn,
        forecast: p.forecast && p.forecast.length > 0 ? p.forecast : state.forecast,
        simDateIso: p.simDateIso ?? state.simDateIso,
        piSyncMeta: {
          syncedAt: new Date().toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', second: '2-digit', hour12: false }),
          timezone: p.timezone,
          sourceUrl: p.sourceUrl ?? '',
        },
        ...bump(state, 'partial_1bit', '已同步樹莓派即時資料'),
      };
    }

    default:
      return state;
  }
}
