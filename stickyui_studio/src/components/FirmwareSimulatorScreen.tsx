import React from 'react';
import {
  Battery,
  BatteryCharging,
  BookOpen,
  Cloud,
  CloudRain,
  Fan,
  Lightbulb,
  Mic,
  Monitor,
  MoreHorizontal,
  Pause,
  Play,
  RefreshCw,
  Settings,
  Sliders,
  Speaker,
  Sun,
  Umbrella,
  Usb,
  Volume2,
  VolumeX,
  Wifi,
  WifiOff,
  X,
} from 'lucide-react';
import { DisplayMode, EPD_PALETTE, Orientation } from '../types/studio';
import {
  computeAstro,
  FIRMWARE_I18N,
  FirmwareAction,
  FirmwareSimState,
  FirmwareSlot,
  formatLunarDayShortZh,
  formatLunarEn,
  formatLunarZh,
  getLocalSettingRows,
  gregorianToLunar,
  moonPhaseLabel,
  READER_BOOKS_DEFAULT,
  STOCK_PAGES_DEFAULT,
  TAIWAN_HOLIDAYS_2026,
} from '../utils/firmwareCore';

interface FirmwareSimulatorScreenProps {
  sim: FirmwareSimState;
  dispatch: (action: FirmwareAction) => void;
  displayMode: DisplayMode;
  orientation: Orientation;
}

const G0 = EPD_PALETTE.G0;
const G1 = EPD_PALETTE.G1;
const G2 = EPD_PALETTE.G2;
const G3 = EPD_PALETTE.G3;

function cardBgStyle(displayMode: DisplayMode, tone: 'G0' | 'G1' | 'G2' | 'G3' = 'G1'): React.CSSProperties {
  if (tone === 'G0') return { backgroundColor: G0 };
  if (tone === 'G3') return { backgroundColor: G3 };
  if (displayMode === '1bit_dither') {
    const pct = tone === 'G2' ? 25 : 12;
    return {
      backgroundColor: G0,
      backgroundImage:
        pct === 25
          ? `radial-gradient(${G3} 0.9px, transparent 0.9px)`
          : `radial-gradient(${G3} 0.65px, transparent 0.65px)`,
      backgroundSize: pct === 25 ? '3px 3px' : '4px 4px',
    };
  }
  return { backgroundColor: tone === 'G2' ? G2 : G1 };
}

function formatHHMM(totalMin: number): string {
  const h = Math.floor(totalMin / 60) % 24;
  const m = totalMin % 60;
  return `${String(h).padStart(2, '0')}:${String(m).padStart(2, '0')}`;
}

function parseSimDate(iso: string): {
  date: Date;
  year: number;
  month: number;
  day: number;
  weekday: number;
  hhmm: string;
} {
  const d = new Date(iso);
  // Extract Asia/Taipei (+08:00) calendar fields deterministically
  const localMs = d.getTime() + 8 * 3600 * 1000;
  const ld = new Date(localMs);
  const year = ld.getUTCFullYear();
  const month = ld.getUTCMonth() + 1;
  const day = ld.getUTCDate();
  const weekday = ld.getUTCDay();
  const hhmm = `${String(ld.getUTCHours()).padStart(2, '0')}:${String(ld.getUTCMinutes()).padStart(2, '0')}`;
  return { date: d, year, month, day, weekday, hhmm };
}

const SkyArchSvg: React.FC<{
  isDay: boolean;
  arcPos: number;
  moonPhaseIdx: number;
  sunriseMin: number;
  sunsetMin: number;
  displayMode: DisplayMode;
  compact?: boolean;
}> = ({ isDay, arcPos, sunriseMin, sunsetMin, displayMode, compact }) => {
  const w = compact ? 240 : 300;
  const h = compact ? 106 : 136;
  const cx = w / 2;
  const hy = h - 10;
  const outerR = compact ? 92 : 118;
  const arcDeg = 28 + Math.max(0, Math.min(1, arcPos)) * 124;
  const rad = (arcDeg * Math.PI) / 180;
  const orbitR = outerR * 0.66;
  const bx = cx - Math.cos(rad) * orbitR;
  const by = hy - Math.sin(rad) * orbitR;

  return (
    <svg width={w} height={h} viewBox={`0 0 ${w} ${h}`} className="block mx-auto">
      <defs>
        <pattern id="nightStipple" width="4" height="4" patternUnits="userSpaceOnUse">
          <rect width="4" height="4" fill={G0} />
          <rect x="0" y="0" width="1.5" height="1.5" fill={G3} />
        </pattern>
      </defs>
      {/* Night dome fill */}
      {!isDay && (
        <path
          d={`M ${cx - outerR + 4} ${hy} A ${outerR - 4} ${outerR - 4} 0 0 1 ${cx + outerR - 4} ${hy} Z`}
          fill={displayMode === '1bit_dither' ? 'url(#nightStipple)' : G2}
        />
      )}
      {/* Double Horology Arch Bezel */}
      <path
        d={`M ${cx - outerR} ${hy} A ${outerR} ${outerR} 0 0 1 ${cx + outerR} ${hy}`}
        fill="none"
        stroke={G3}
        strokeWidth="2.5"
      />
      <path
        d={`M ${cx - outerR + 5} ${hy} A ${outerR - 5} ${outerR - 5} 0 0 1 ${cx + outerR - 5} ${hy}`}
        fill="none"
        stroke={G3}
        strokeWidth="1"
      />
      {/* Cardinal Ticks */}
      {[0, 45, 90, 135, 180].map((deg) => {
        const r = (deg * Math.PI) / 180;
        const x0 = cx - Math.cos(r) * (outerR - 12);
        const y0 = hy - Math.sin(r) * (outerR - 12);
        const x1 = cx - Math.cos(r) * (outerR - 5);
        const y1 = hy - Math.sin(r) * (outerR - 5);
        return (
          <line
            key={deg}
            x1={x0}
            y1={y0}
            x2={x1}
            y2={y1}
            stroke={isDay ? G3 : G0}
            strokeWidth="2"
          />
        );
      })}
      {/* Horizon line + Zenith mark */}
      <line x1={cx - outerR - 10} y1={hy} x2={cx + outerR + 10} y2={hy} stroke={G3} strokeWidth="2" />
      <line x1={cx} y1={hy - outerR - 6} x2={cx} y2={hy - outerR} stroke={G3} strokeWidth="2" />

      {/* Sun or Moon Orb */}
      {isDay ? (
        <g>
          <circle cx={bx} cy={by} r={12} fill={G3} />
          <circle cx={bx} cy={by} r={8.5} fill={G0} />
          <circle cx={bx} cy={by} r={5} fill={G3} />
          {[0, 45, 90, 135, 180, 225, 270, 315].map((deg) => {
            const a = (deg * Math.PI) / 180;
            return (
              <line
                key={deg}
                x1={bx + Math.cos(a) * 15}
                y1={by + Math.sin(a) * 15}
                x2={bx + Math.cos(a) * 20}
                y2={by + Math.sin(a) * 20}
                stroke={G3}
                strokeWidth="2"
              />
            );
          })}
        </g>
      ) : (
        <g>
          <circle cx={bx} cy={by} r={12} fill={G0} stroke={G3} strokeWidth="2" />
          <circle cx={bx + 4} cy={by - 2} r={9} fill={G3} />
        </g>
      )}
      <text x={cx - outerR + 8} y={hy - 4} fontSize="11" fontWeight="700" fill={isDay ? G3 : G0} fontFamily="monospace">
        {formatHHMM(sunriseMin)}
      </text>
      <text x={cx + outerR - 8} y={hy - 4} textAnchor="end" fontSize="11" fontWeight="700" fill={isDay ? G3 : G0} fontFamily="monospace">
        {formatHHMM(sunsetMin)}
      </text>
    </svg>
  );
};

const NordicHouseWeatherSvg: React.FC<{
  indoorTemp: number;
  indoorHum: number;
  outdoorMin: number;
  outdoorMax: number;
  outdoorPop: number;
  isEn: boolean;
}> = ({ indoorTemp, indoorHum, outdoorMin, outdoorMax, outdoorPop, isEn }) => {
  return (
    <div className="relative w-full h-[142px] px-4">
      <svg viewBox="0 0 432 142" className="w-full h-full">
        {/* Ground baseline */}
        <line x1="8" y1="134" x2="424" y2="134" stroke={G3} strokeWidth="2.5" />
        {/* Nordic House Silhouette (left half) */}
        <path
          d="M 28 134 L 28 62 L 122 14 L 216 62 L 216 134"
          fill="none"
          stroke={G3}
          strokeWidth="3"
          strokeLinejoin="round"
        />
        {/* Chimney */}
        <path d="M 176 41 L 176 22 L 194 22 L 194 50" fill="none" stroke={G3} strokeWidth="2.5" />
        {/* Indoor Temperature & Humidity inside house */}
        <text x="122" y="50" textAnchor="middle" fontSize="12" fontWeight="700" fill={G3}>
          {isEn ? 'INDOOR' : '室內 SHT4x'}
        </text>
        <text x="122" y="92" textAnchor="middle" fontSize="34" fontWeight="900" fill={G3} fontFamily="monospace">
          {indoorTemp.toFixed(1)}°
        </text>
        <text x="122" y="120" textAnchor="middle" fontSize="18" fontWeight="700" fill={G3} fontFamily="monospace">
          {Math.round(indoorHum)}% RH
        </text>

        {/* Outdoor Pine Tree Silhouette (right edge) */}
        <path
          d="M 392 134 L 392 110 M 372 110 L 392 78 L 412 110 Z M 377 86 L 392 58 L 407 86 Z"
          fill="none"
          stroke={G3}
          strokeWidth="2.5"
          strokeLinejoin="round"
        />
        {/* Outdoor Temp Range & Rain POP */}
        <text x="300" y="50" textAnchor="middle" fontSize="12" fontWeight="700" fill={G3}>
          {isEn ? 'OUTDOOR' : '室外氣象'}
        </text>
        <text x="300" y="92" textAnchor="middle" fontSize="30" fontWeight="900" fill={G3} fontFamily="monospace">
          {outdoorMin}°–{outdoorMax}°
        </text>
        <text x="300" y="120" textAnchor="middle" fontSize="18" fontWeight="700" fill={G3} fontFamily="monospace">
          {isEn ? `POP ${outdoorPop}%` : `降雨 ${outdoorPop}%`}
        </text>
      </svg>
    </div>
  );
};

const SparklineMiniSvg: React.FC<{ points: number[]; width?: number; height?: number }> = ({
  points,
  width = 160,
  height = 34,
}) => {
  const min = Math.min(...points);
  const max = Math.max(...points);
  const span = Math.max(0.001, max - min);
  const coords = points
    .map((p, i) => {
      const x = (i / Math.max(1, points.length - 1)) * (width - 8) + 4;
      const y = height - 4 - ((p - min) / span) * (height - 8);
      return `${x.toFixed(1)},${y.toFixed(1)}`;
    })
    .join(' ');
  return (
    <svg width={width} height={height} viewBox={`0 0 ${width} ${height}`} className="block">
      <polyline fill="none" stroke={G3} strokeWidth="2.4" strokeLinecap="round" strokeLinejoin="round" points={coords} />
    </svg>
  );
};

// Deterministic minimalist QR pattern for Web Studio AP screen (192.168.4.1)
const QrCodeSvg: React.FC<{ size?: number }> = ({ size = 148 }) => {
  const cells = 21;
  const rects: React.ReactNode[] = [];
  const isFinder = (r: number, c: number) => {
    const inCorner = (r0: number, c0: number) => r >= r0 && r < r0 + 7 && c >= c0 && c < c0 + 7;
    if (inCorner(0, 0) || inCorner(0, cells - 7) || inCorner(cells - 7, 0)) {
      const lr = r >= cells - 7 ? r - (cells - 7) : r;
      const lc = c >= cells - 7 ? c - (cells - 7) : c;
      return lr === 0 || lr === 6 || lc === 0 || lc === 6 || (lr >= 2 && lr <= 4 && lc >= 2 && lc <= 4);
    }
    return ((r * 17 + c * 31 + r * c * 7) % 11) < 5;
  };
  for (let r = 0; r < cells; r++) {
    for (let c = 0; c < cells; c++) {
      if (isFinder(r, c)) {
        rects.push(<rect key={`${r}_${c}`} x={c} y={r} width={1} height={1} fill={G3} />);
      }
    }
  }
  return (
    <svg width={size} height={size} viewBox={`0 0 ${cells} ${cells}`} className="block bg-white p-2 border-2 border-[#161817]">
      {rects}
    </svg>
  );
};

export const FirmwareSimulatorScreen: React.FC<FirmwareSimulatorScreenProps> = ({
  sim,
  dispatch,
  displayMode,
  orientation,
}) => {
  const tr = FIRMWARE_I18N[sim.nvs.locale];
  const isEn = sim.nvs.locale === 'en-US';
  const isLand = orientation === 'landscape';
  const parsed = parseSimDate(sim.simDateIso);
  const lunar = gregorianToLunar(parsed.year, parsed.month, parsed.day);
  const astro = computeAstro(parsed.date);

  const batTag = sim.charging
    ? tr.tagCharging
    : sim.usbPower
      ? tr.tagUsbPwr
      : sim.batteryPct <= 15
        ? tr.tagLowBat
        : '';

  const connStatusText =
    sim.slot === 'ota_0'
      ? tr.bleSynced
      : sim.slot === 'ota_1'
        ? `Wi-Fi RSSI ${sim.wifiRssi} dBm · HA OK`
        : sim.slot === 'ota_2'
          ? tr.readerWifiOff
          : sim.usbStreamingActive
            ? tr.usbStreaming
            : 'USB: 921600 baud';

  const slotTitle = (s: FirmwareSlot): string =>
    s === 'ota_0' ? tr.titleOta0 : s === 'ota_1' ? tr.titleOta1 : s === 'ota_2' ? tr.titleOta2 : tr.titleOta3;

  // 1. Rebooting Splash Overlay
  if (sim.rebootTarget) {
    return (
      <div
        data-testid="sim-reboot-splash"
        className="w-full h-full flex flex-col items-center justify-center p-8 text-center"
        style={{ backgroundColor: G0, color: G3 }}
      >
        <div className="w-16 h-16 rounded-2xl border-3 border-[#161817] flex items-center justify-center mb-5">
          <RefreshCw size={32} className="animate-spin" />
        </div>
        <div className="text-[28px] font-black tracking-tight">
          {tr.switchingPrefix} {slotTitle(sim.rebootTarget)}
        </div>
        <div className="text-[18px] font-mono mt-3 opacity-80">{tr.waitSwitch}</div>
        <div className="mt-6 text-[13px] font-mono uppercase tracking-widest border-t border-[#161817] pt-3 px-6">
          ESP32-S3 OTA SLOT · {sim.rebootTarget}
        </div>
      </div>
    );
  }

  // 2. Deep Sleep Screen (Style-2 Perpetual Lunar Calendar OR Custom Image)
  if (sim.sleeping) {
    const firstWeekday = new Date(Date.UTC(parsed.year, parsed.month - 1, 1)).getUTCDay();
    const daysInMonth = new Date(Date.UTC(parsed.year, parsed.month, 0)).getUTCDate();
    const cells: (number | null)[] = [];
    for (let i = 0; i < firstWeekday; i++) cells.push(null);
    for (let d = 1; d <= daysInMonth; d++) cells.push(d);
    while (cells.length % 7 !== 0) cells.push(null);

    return (
      <button
        type="button"
        data-testid="sim-sleep-screen"
        onClick={() => dispatch({ type: 'WAKE_FROM_SLEEP' })}
        className="w-full h-full text-left flex flex-col justify-between p-5 cursor-pointer"
        style={{ backgroundColor: G0, color: G3 }}
      >
        {sim.nvs.sleepStyle === 'calendar' ? (
          <>
            <div className="flex items-end justify-between border-b-2 border-[#161817] pb-3">
              <div>
                <div className="text-[13px] font-mono font-bold tracking-widest uppercase">
                  {parsed.year} · {isEn ? 'PERPETUAL CALENDAR' : '萬年曆休眠待機'}
                </div>
                <div className="text-[48px] font-black leading-none font-mono mt-1">
                  {String(parsed.month).padStart(2, '0')}
                  <span className="text-[22px] font-bold ml-2">
                    {isEn ? `/ ${parsed.day}` : `月 ${parsed.day} 日`}
                  </span>
                </div>
              </div>
              <div className="text-right">
                <div className="text-[18px] font-extrabold">
                  {isEn ? formatLunarEn(lunar) : formatLunarZh(lunar)}
                </div>
                <div className="text-[14px] font-bold mt-0.5">
                  {tr.weekdays[parsed.weekday]} · {moonPhaseLabel(astro.moonPhaseIdx, sim.nvs.locale)}
                </div>
              </div>
            </div>

            {/* 7-column calendar grid with weekend band & 2026 Taiwan Holidays */}
            <div className="flex-1 flex flex-col justify-center py-2">
              <div className="grid grid-cols-7 text-center text-[14px] font-black border-b border-[#161817] pb-1.5 mb-1.5">
                {tr.weekdays.map((wd, idx) => (
                  <div
                    key={wd}
                    className="py-1 rounded"
                    style={idx === 0 || idx === 6 ? cardBgStyle(displayMode, 'G1') : undefined}
                  >
                    {wd.replace('週', '')}
                  </div>
                ))}
              </div>
              <div className="grid grid-cols-7 gap-1 flex-1">
                {cells.map((dayNum, idx) => {
                  if (!dayNum) return <div key={`empty_${idx}`} />;
                  const key = `${parsed.year}${String(parsed.month).padStart(2, '0')}${String(dayNum).padStart(2, '0')}`;
                  const holiday = TAIWAN_HOLIDAYS_2026[key];
                  const cellLunar = gregorianToLunar(parsed.year, parsed.month, dayNum);
                  const isToday = dayNum === parsed.day;
                  const isWeekend = idx % 7 === 0 || idx % 7 === 6;
                  return (
                    <div
                      key={dayNum}
                      className="rounded-lg flex flex-col items-center justify-center py-1 px-0.5 border"
                      style={{
                        borderColor: isToday ? G3 : 'transparent',
                        ...(isToday
                          ? { backgroundColor: G3, color: G0 }
                          : isWeekend
                            ? cardBgStyle(displayMode, 'G1')
                            : {}),
                      }}
                    >
                      <span className="text-[20px] font-black font-mono leading-none">{dayNum}</span>
                      <span className="text-[10px] font-bold leading-tight mt-0.5 truncate max-w-full">
                        {holiday ? holiday.slice(0, 3) : formatLunarDayShortZh(cellLunar)}
                      </span>
                    </div>
                  );
                })}
              </div>
            </div>

            <div className="border-t border-[#161817] pt-2.5 flex items-center justify-between text-[13px] font-bold">
              <span>{tr.wakeHint}</span>
              <span className="font-mono">
                {sim.batteryPct}% · Taurus x LHW
              </span>
            </div>
          </>
        ) : (
          <div className="w-full h-full flex flex-col items-center justify-center border-4 border-[#161817] rounded-2xl p-8 text-center">
            <div className="text-[14px] font-mono font-bold tracking-[0.3em] uppercase mb-3">
              DEEP SLEEP · CUSTOM WALLPAPER
            </div>
            <div className="text-[54px] font-black tracking-tight leading-none font-mono">
              {parsed.hhmm}
            </div>
            <div className="text-[22px] font-bold mt-4">
              {parsed.year}/{String(parsed.month).padStart(2, '0')}/{String(parsed.day).padStart(2, '0')} · {tr.weekdays[parsed.weekday]}
            </div>
            <div className="text-[18px] font-semibold mt-2">
              {isEn ? formatLunarEn(lunar) : formatLunarZh(lunar)}
            </div>
            <div className="mt-10 px-4 py-2 border-2 border-[#161817] rounded-full text-[15px] font-bold">
              {tr.wakeHint}
            </div>
          </div>
        )}
      </button>
    );
  }

  // Shared Top-Right `•••` Menu Trigger
  const renderMenuButton = () => (
    <button
      type="button"
      data-testid="sim-open-menu-btn"
      aria-label="開啟系統選單"
      onClick={() => dispatch({ type: 'TOGGLE_MENU', open: true })}
      className="w-11 h-9 rounded-lg border-2 border-[#161817] flex items-center justify-center hover:opacity-80 cursor-pointer shrink-0"
      style={{ backgroundColor: G0, color: G3 }}
    >
      <MoreHorizontal size={20} strokeWidth={2.5} />
    </button>
  );

  // Unified Floating System Menu Overlay (sticky_menu.h exact layout)
  const renderMenuOverlay = () => {
    if (!sim.menuOpen) return null;
    const rows: { idx: number; label: string; active: boolean }[] = [
      { idx: 0, label: tr.titleOta0, active: sim.slot === 'ota_0' },
      { idx: 1, label: tr.titleOta1, active: sim.slot === 'ota_1' },
      { idx: 2, label: tr.titleOta2, active: sim.slot === 'ota_2' },
      { idx: 3, label: tr.btnDeepSleep, active: false },
    ];
    return (
      <div
        data-testid="sim-system-menu"
        onClick={() => dispatch({ type: 'TOGGLE_MENU', open: false })}
        className="absolute inset-0 z-40 flex items-center justify-center p-5"
        style={{ backgroundColor: 'rgba(22, 24, 23, 0.28)' }}
      >
        <div
          onClick={(e) => e.stopPropagation()}
          className="w-full max-w-[432px] rounded-2xl border-[3px] border-[#161817] p-4 flex flex-col gap-3"
          style={{
            backgroundColor: G0,
            color: G3,
            boxShadow: `6px 6px 0px ${G3}`,
          }}
        >
          {/* Header Row: Battery + Status + Settings/Web Pills + Close X */}
          <div className="flex items-start justify-between gap-2 border-b-2 border-[#161817] pb-2.5">
            <div className="min-w-0">
              <div className="text-[18px] font-black font-mono flex items-center gap-1.5">
                {sim.charging ? <BatteryCharging size={18} /> : <Battery size={18} />}
                <span>
                  {tr.batLabel}: {sim.batteryPct}%{batTag}
                </span>
              </div>
              <div className="text-[12px] font-bold opacity-80 truncate mt-0.5">{connStatusText}</div>
            </div>
            <div className="flex items-center gap-1.5 shrink-0">
              <button
                type="button"
                data-testid="sim-menu-settings-btn"
                onClick={() => dispatch({ type: 'MENU_OPEN_SETTINGS' })}
                className="h-9 px-2.5 rounded-lg border-2 border-[#161817] text-[13px] font-extrabold flex items-center gap-1 cursor-pointer"
                style={cardBgStyle(displayMode, 'G1')}
              >
                <Settings size={14} />
                <span>{tr.btnSettings}</span>
              </button>
              <button
                type="button"
                data-testid="sim-menu-web-btn"
                onClick={() => dispatch({ type: 'MENU_OPEN_WEB_STUDIO' })}
                className="h-9 px-2.5 rounded-lg border-2 border-[#161817] text-[13px] font-extrabold cursor-pointer"
                style={cardBgStyle(displayMode, 'G1')}
              >
                {tr.btnWeb}
              </button>
              <button
                type="button"
                data-testid="sim-menu-close-btn"
                aria-label="關閉選單"
                onClick={() => dispatch({ type: 'TOGGLE_MENU', open: false })}
                className="w-9 h-9 rounded-lg border-2 border-[#161817] flex items-center justify-center cursor-pointer"
                style={cardBgStyle(displayMode, 'G1')}
              >
                <X size={18} strokeWidth={2.5} />
              </button>
            </div>
          </div>

          {/* 4 Tri-Boot + Sleep Rows */}
          <div className="space-y-2">
            {rows.map((row) => {
              const selected = sim.menuSelectedIdx === row.idx;
              return (
                <button
                  key={row.idx}
                  type="button"
                  data-testid={`sim-menu-row-${row.idx}`}
                  onClick={() => dispatch({ type: 'MENU_SELECT_ROW', idx: row.idx })}
                  className="w-full h-[54px] px-4 rounded-xl border-2 border-[#161817] flex items-center justify-between text-[20px] font-black cursor-pointer transition-colors"
                  style={
                    selected
                      ? { backgroundColor: G3, color: G0 }
                      : { ...cardBgStyle(displayMode, 'G1'), color: G3 }
                  }
                >
                  <span>
                    {row.label}
                    {row.active ? ` · ${tr.currentBadge}` : ''}
                  </span>
                  <span className="text-[13px] font-mono opacity-80">
                    {row.idx < 4 ? `ota_${row.idx}` : 'SLEEP'}
                  </span>
                </button>
              );
            })}
          </div>

          <div className="text-center text-[12px] font-bold pt-1 border-t border-[#161817]/30">
            {tr.menuHint}
          </div>
        </div>
      </div>
    );
  };

  // ==================== SLOT: ota_0 (BLE Board) ====================
  const renderOta0 = () => {
    // Sub-view 1: Local Settings (2 pages, 6 rows/page)
    if (sim.ota0SubView === 'settings') {
      const allRows = getLocalSettingRows(sim);
      const start = sim.localSettingsPage * 6;
      const pageRows = allRows.slice(start, start + 6);
      return (
        <div data-testid="sim-ota0-settings" className="w-full h-full flex flex-col p-5" style={{ color: G3 }}>
          <div className="flex items-center justify-between border-b-2 border-[#161817] pb-2.5">
            <span className="text-[24px] font-black">{tr.titleLocalSettings}</span>
            <span className="text-[15px] font-mono font-bold">
              {sim.localSettingsPage + 1} / 2
            </span>
          </div>
          <div className={`flex-1 py-3 ${isLand ? 'grid grid-cols-2 gap-2.5' : 'flex flex-col gap-2.5'}`}>
            {pageRows.map((row, localIdx) => {
              const sel = sim.localSettingsSel === localIdx;
              return (
                <button
                  key={row.idx}
                  type="button"
                  data-testid={`sim-setting-row-${row.idx}`}
                  onClick={() => dispatch({ type: 'LOCAL_SETTING_TOGGLE', globalIdx: row.idx })}
                  className="w-full flex-1 min-h-[58px] px-4 rounded-xl border-2 border-[#161817] flex items-center justify-between cursor-pointer"
                  style={
                    sel
                      ? { backgroundColor: G3, color: G0 }
                      : { ...cardBgStyle(displayMode, 'G1'), color: G3 }
                  }
                >
                  <span className="text-[18px] font-bold">{row.label}</span>
                  <span className="text-[18px] font-black font-mono">{row.value}</span>
                </button>
              );
            })}
          </div>
          <div className="grid grid-cols-2 gap-3 pt-2">
            <button
              type="button"
              data-testid="sim-settings-page-toggle"
              onClick={() =>
                dispatch({ type: 'LOCAL_SETTINGS_PAGE', page: sim.localSettingsPage === 0 ? 1 : 0 })
              }
              className="h-[62px] rounded-xl border-2 border-[#161817] text-[19px] font-black cursor-pointer"
              style={cardBgStyle(displayMode, 'G1')}
            >
              {sim.localSettingsPage === 0 ? tr.btnNextPage : tr.btnPrevPage}
            </button>
            <button
              type="button"
              data-testid="sim-settings-done-btn"
              onClick={() => dispatch({ type: 'EXIT_OTA0_SUBVIEW' })}
              className="h-[62px] rounded-xl border-2 border-[#161817] text-[19px] font-black cursor-pointer"
              style={{ backgroundColor: G3, color: G0 }}
            >
              {tr.btnDone}
            </button>
          </div>
        </div>
      );
    }

    // Sub-view 2: Local Web Studio AP Portal
    if (sim.ota0SubView === 'web_studio') {
      return (
        <div
          data-testid="sim-ota0-web"
          className="w-full h-full flex flex-col items-center justify-between p-6 text-center"
          style={{ color: G3 }}
        >
          <div className="w-full flex items-center justify-between border-b-2 border-[#161817] pb-3">
            <span className="text-[22px] font-black">{tr.titleWebStudio}</span>
            {renderMenuButton()}
          </div>
          <div className="flex flex-col items-center gap-3 my-auto">
            <QrCodeSvg size={isLand ? 132 : 168} />
            <div className="text-[20px] font-black font-mono mt-1">
              SSID: reTerminal-Sticky-Setup
            </div>
            <div className="text-[22px] font-black font-mono px-4 py-1.5 rounded-lg border-2 border-[#161817]">
              http://192.168.4.1
            </div>
            <div className="text-[16px] font-bold opacity-85">{tr.webSubtitle}</div>
          </div>
          <button
            type="button"
            data-testid="sim-web-back-btn"
            onClick={() => dispatch({ type: 'EXIT_OTA0_SUBVIEW' })}
            className="w-full h-[64px] rounded-xl border-2 border-[#161817] text-[20px] font-black cursor-pointer"
            style={{ backgroundColor: G3, color: G0 }}
          >
            {tr.webBack}
          </button>
        </div>
      );
    }

    // Page 0: Clock / Memo Dashboard
    if (sim.ota0Page === 0) {
      // Night Saver Mode
      if (sim.nvs.nightSaver) {
        return (
          <div
            data-testid="sim-ota0-night"
            className="w-full h-full flex flex-col justify-between p-6"
            style={{ color: G3 }}
          >
            <div className="flex items-center justify-between">
              <span className="text-[15px] font-mono font-bold">
                {sim.batteryPct}%{batTag}
              </span>
              {renderMenuButton()}
            </div>
            <div className="text-center my-auto space-y-4">
              <SkyArchSvg
                isDay={false}
                arcPos={0.5}
                moonPhaseIdx={astro.moonPhaseIdx}
                sunriseMin={astro.sunriseMin}
                sunsetMin={astro.sunsetMin}
                displayMode={displayMode}
              />
              <div className="text-[24px] font-black">{tr.nightSaverHint}</div>
              <div className="text-[18px] font-mono font-bold">
                {isEn ? formatLunarEn(lunar) : formatLunarZh(lunar)} · {sim.indoorTemp.toFixed(1)}°C / {sim.indoorHum}%
              </div>
            </div>
            <button
              type="button"
              onClick={() => dispatch({ type: 'UPDATE_NVS', patch: { nightSaver: false } })}
              className="h-12 rounded-xl border-2 border-[#161817] font-bold text-[16px] cursor-pointer"
            >
              {tr.btnBackClock}
            </button>
          </div>
        );
      }

      // clockView === 1: Memo & Agenda View
      if (sim.nvs.clockView === 1) {
        return (
          <div data-testid="sim-ota0-memo" className="w-full h-full flex flex-col p-5 gap-3" style={{ color: G3 }}>
            <div className="flex items-center justify-between border-b-2 border-[#161817] pb-2">
              <div className="flex items-baseline gap-2.5">
                <span className="text-[34px] font-black font-mono leading-none">{parsed.hhmm}</span>
                <span className="text-[16px] font-bold">
                  {parsed.month}/{parsed.day} {tr.weekdays[parsed.weekday]}
                </span>
              </div>
              <div className="flex items-center gap-2">
                <button
                  type="button"
                  data-testid="sim-back-to-clock-btn"
                  onClick={() => dispatch({ type: 'TOGGLE_CLOCK_VIEW' })}
                  className="h-9 px-3 rounded-lg border-2 border-[#161817] text-[14px] font-black cursor-pointer"
                  style={cardBgStyle(displayMode, 'G1')}
                >
                  {tr.btnBackClock}
                </button>
                {renderMenuButton()}
              </div>
            </div>

            {/* Voice Memos List */}
            <div className="flex-1 space-y-2 overflow-hidden">
              <div className="text-[16px] font-black flex items-center justify-between">
                <span>{tr.titleMemo}</span>
                <span className="text-[13px] font-mono">{sim.memos.length}</span>
              </div>
              {sim.memos.slice(0, isLand ? 2 : 3).map((m) => (
                <div
                  key={m.id}
                  className="p-3 rounded-xl border-2 border-[#161817]"
                  style={cardBgStyle(displayMode, 'G1')}
                >
                  <div className="text-[12px] font-mono font-bold opacity-80">{m.time} · AI Memo</div>
                  <div className="text-[17px] font-bold leading-snug mt-0.5">{m.text}</div>
                </div>
              ))}

              <div className="text-[16px] font-black pt-1">{tr.titleAgenda}</div>
              {sim.agendas.slice(0, isLand ? 1 : 2).map((ag, idx) => (
                <div
                  key={idx}
                  className="px-3 py-2 rounded-xl border border-[#161817] flex items-center gap-3"
                >
                  <span className="text-[15px] font-black font-mono">{ag.time}</span>
                  <span className="text-[16px] font-bold truncate">{ag.title}</span>
                </div>
              ))}
            </div>

            {/* Bottom Action Buttons (Record / Stop-Cancel / Voice AI) */}
            <div className="grid grid-cols-2 gap-3 pt-1">
              {sim.memoRecording ? (
                <>
                  <button
                    type="button"
                    data-testid="sim-memo-stop-btn"
                    onClick={() => dispatch({ type: 'TOGGLE_MEMO_RECORDING', cancel: false })}
                    className="h-[62px] rounded-xl border-2 border-[#161817] text-[18px] font-black cursor-pointer"
                    style={{ backgroundColor: G3, color: G0 }}
                  >
                    {tr.recStopSave}
                  </button>
                  <button
                    type="button"
                    onClick={() => dispatch({ type: 'TOGGLE_MEMO_RECORDING', cancel: true })}
                    className="h-[62px] rounded-xl border-2 border-[#161817] text-[18px] font-black cursor-pointer"
                    style={cardBgStyle(displayMode, 'G1')}
                  >
                    {tr.recCancel}
                  </button>
                </>
              ) : (
                <>
                  <button
                    type="button"
                    data-testid="sim-memo-rec-btn"
                    onClick={() => dispatch({ type: 'TOGGLE_MEMO_RECORDING' })}
                    className="h-[62px] rounded-xl border-2 border-[#161817] text-[18px] font-black cursor-pointer"
                    style={{ backgroundColor: G3, color: G0 }}
                  >
                    {tr.btnRecordMemo}
                  </button>
                  <button
                    type="button"
                    onClick={() => dispatch({ type: 'SET_OTA1_PAGE', page: 0 })}
                    className="h-[62px] rounded-xl border-2 border-[#161817] text-[18px] font-black cursor-pointer"
                    style={cardBgStyle(displayMode, 'G1')}
                  >
                    {tr.btnVoiceAi}
                  </button>
                </>
              )}
            </div>
          </div>
        );
      }

      // clockView === 0: Authentic Pure Design Clock (drawClockPage)
      return (
        <div
          data-testid="sim-ota0-clock"
          className="w-full h-full flex flex-col justify-between px-5 py-4"
          style={{ color: G3 }}
        >
          {/* Minimalist Header: Battery + Memo switch + ••• Menu */}
          <div className="flex items-center justify-between">
            <div className="flex items-center gap-1.5 text-[16px] font-mono font-extrabold">
              {sim.charging ? <BatteryCharging size={18} /> : <Battery size={18} />}
              <span>{sim.batteryPct}%</span>
              {sim.usbPower && <Usb size={15} />}
            </div>
            <div className="flex items-center gap-2">
              <button
                type="button"
                data-testid="sim-open-memo-btn"
                onClick={() => dispatch({ type: 'TOGGLE_CLOCK_VIEW' })}
                className="h-9 px-3 rounded-lg border-2 border-[#161817] text-[13px] font-extrabold cursor-pointer"
                style={cardBgStyle(displayMode, 'G1')}
              >
                {tr.titleMemo}
              </button>
              {renderMenuButton()}
            </div>
          </div>

          {isLand ? (
            <div className="flex-1 grid grid-cols-2 gap-4 items-center">
              <div className="flex flex-col items-center">
                <SkyArchSvg
                  isDay={astro.isDay}
                  arcPos={astro.arcPos}
                  moonPhaseIdx={astro.moonPhaseIdx}
                  sunriseMin={astro.sunriseMin}
                  sunsetMin={astro.sunsetMin}
                  displayMode={displayMode}
                  compact
                />
                <div className="text-[106px] font-black font-mono leading-none tracking-tight -mt-2">
                  {parsed.hhmm}
                </div>
                <div className="text-[18px] font-extrabold mt-2">
                  {parsed.month}/{parsed.day} {tr.weekdays[parsed.weekday]} ·{' '}
                  {isEn ? formatLunarEn(lunar) : formatLunarZh(lunar)}
                </div>
              </div>
              <div className="flex flex-col gap-3">
                <NordicHouseWeatherSvg
                  indoorTemp={sim.indoorTemp}
                  indoorHum={sim.indoorHum}
                  outdoorMin={sim.outdoorMin}
                  outdoorMax={sim.outdoorMax}
                  outdoorPop={sim.outdoorPop}
                  isEn={isEn}
                />
                <div
                  className="grid grid-cols-3 rounded-2xl py-3 px-2 divide-x divide-[#161817]/30"
                  style={cardBgStyle(displayMode, 'G1')}
                >
                  {sim.forecast.map((slot) => (
                    <div key={slot.labelZh} className="flex flex-col items-center gap-1">
                      <span className="text-[13px] font-mono font-bold">{slot.labelZh}</span>
                      {slot.kind === 'sun' ? <Sun size={24} /> : slot.kind === 'rain' ? <CloudRain size={24} /> : <Cloud size={24} />}
                      <span className="text-[18px] font-black font-mono">{slot.temp}°</span>
                      <span className="text-[12px] font-bold flex items-center gap-0.5">
                        <Umbrella size={11} />
                        {slot.pop}%
                      </span>
                    </div>
                  ))}
                </div>
              </div>
            </div>
          ) : (
            <div className="flex-1 flex flex-col justify-evenly">
              {/* Upper Sky Arch + Giant Clock + Minimalist Date Row */}
              <div className="flex flex-col items-center">
                <SkyArchSvg
                  isDay={astro.isDay}
                  arcPos={astro.arcPos}
                  moonPhaseIdx={astro.moonPhaseIdx}
                  sunriseMin={astro.sunriseMin}
                  sunsetMin={astro.sunsetMin}
                  displayMode={displayMode}
                />
                <div
                  data-testid="sim-clock-digits"
                  className="text-[126px] font-black font-mono leading-[0.95] tracking-tighter mt-1"
                >
                  {parsed.hhmm}
                </div>
                <div className="text-[22px] font-extrabold tracking-wide mt-2">
                  {parsed.month}月{parsed.day}日 {tr.weekdays[parsed.weekday]} ·{' '}
                  {isEn ? formatLunarEn(lunar) : formatLunarZh(lunar)}
                </div>
              </div>

              {/* Nordic House Indoor vs Outdoor */}
              <NordicHouseWeatherSvg
                indoorTemp={sim.indoorTemp}
                indoorHum={sim.indoorHum}
                outdoorMin={sim.outdoorMin}
                outdoorMax={sim.outdoorMax}
                outdoorPop={sim.outdoorPop}
                isEn={isEn}
              />

              {/* 3-Slot Unboxed Forecast Strip */}
              <div
                className="grid grid-cols-3 rounded-2xl py-4 px-2 divide-x divide-[#161817]/35"
                style={cardBgStyle(displayMode, 'G1')}
              >
                {sim.forecast.map((slot) => (
                  <div key={slot.labelZh} className="flex flex-col items-center gap-1.5">
                    <span className="text-[15px] font-mono font-bold">{slot.labelZh}</span>
                    {slot.kind === 'sun' ? (
                      <Sun size={30} strokeWidth={2.2} />
                    ) : slot.kind === 'rain' ? (
                      <CloudRain size={30} strokeWidth={2.2} />
                    ) : (
                      <Cloud size={30} strokeWidth={2.2} />
                    )}
                    <span className="text-[24px] font-black font-mono leading-none">{slot.temp}°</span>
                    <span className="text-[14px] font-bold font-mono flex items-center gap-1">
                      <Umbrella size={13} />
                      {slot.pop}%
                    </span>
                  </div>
                ))}
              </div>
            </div>
          )}

          {/* Bottom Page Capsule (0 / 4: Clock + 3 Stock Pages) */}
          <div className="flex items-center justify-center gap-2.5 pt-1">
            {[0, 1, 2, 3].map((pIdx) => (
              <button
                key={pIdx}
                type="button"
                aria-label={`切換至第 ${pIdx + 1} 頁`}
                onClick={() => dispatch({ type: 'SET_OTA0_PAGE', page: pIdx })}
                className="h-2.5 rounded-full transition-all cursor-pointer border border-[#161817]"
                style={{
                  width: sim.ota0Page === pIdx ? '26px' : '10px',
                  backgroundColor: sim.ota0Page === pIdx ? G3 : G0,
                }}
              />
            ))}
          </div>
        </div>
      );
    }

    // Pages 1..3: Authentic 3-Page 12-Stock Dashboard (drawStockPage)
    const stockGroup = sim.stockPages[sim.ota0Page - 1] ?? sim.stockPages[0] ?? STOCK_PAGES_DEFAULT[0];
    return (
      <div
        data-testid={`sim-ota0-stock-${sim.ota0Page}`}
        className="w-full h-full flex flex-col justify-between p-5"
        style={{ color: G3 }}
      >
        <div>
          <div className="flex items-center justify-between gap-2">
            <div className="text-[24px] font-black truncate">
              {isEn ? stockGroup.titleEn : stockGroup.titleZh}
            </div>
            <div className="flex items-center gap-2 shrink-0">
              <button
                type="button"
                aria-label="更新報價"
                onClick={() => dispatch({ type: 'SET_OTA0_PAGE', page: sim.ota0Page })}
                className="w-10 h-9 rounded-lg border-2 border-[#161817] flex items-center justify-center cursor-pointer"
              >
                <RefreshCw size={16} />
              </button>
              {renderMenuButton()}
            </div>
          </div>
          <div className="text-[14px] font-bold font-mono mt-1 pb-2 border-b border-[#161817] flex items-center justify-between">
            <span>
              {stockGroup.updatedAt} · {isEn ? stockGroup.subtitleEn : stockGroup.subtitleZh}
            </span>
            <span className="px-1.5 py-0.5 border border-[#161817] rounded text-[11px]">
              {tr.stockFreezeNote}
            </span>
          </div>
        </div>

        <div className={`flex-1 py-3 ${isLand ? 'grid grid-cols-2 gap-3' : 'flex flex-col gap-3'}`}>
          {stockGroup.items.map((st) => {
            const isUp = st.change.startsWith('+');
            return (
              <div
                key={st.code}
                className="flex-1 rounded-xl px-4 py-3 flex flex-col justify-between"
                style={cardBgStyle(displayMode, 'G1')}
              >
                <div className="flex items-baseline justify-between gap-2">
                  <div className="flex items-baseline gap-2 min-w-0">
                    <span className="text-[20px] font-black font-mono">{st.code}</span>
                    <span className="text-[18px] font-bold truncate">
                      {isEn ? st.nameEn : st.name}
                    </span>
                  </div>
                  <span className="text-[24px] font-black font-mono shrink-0">{st.price}</span>
                </div>
                <div className="flex items-center justify-between gap-3 mt-1.5">
                  <div className="rounded-lg px-2 py-1" style={{ backgroundColor: G0 }}>
                    <SparklineMiniSvg points={st.spark} width={isLand ? 140 : 195} height={32} />
                  </div>
                  <span
                    className="min-w-[122px] h-[36px] px-3 rounded-lg flex items-center justify-center text-[17px] font-black font-mono border-2 border-[#161817]"
                    style={isUp ? { backgroundColor: G3, color: G0 } : { backgroundColor: G0, color: G3 }}
                  >
                    {isUp ? `▲ ${st.change}` : `▼ ${st.change}`}
                  </span>
                </div>
              </div>
            );
          })}
        </div>

        {/* Bottom Page Capsule */}
        <div className="flex items-center justify-center gap-2.5 pt-1">
          {[0, 1, 2, 3].map((pIdx) => (
            <button
              key={pIdx}
              type="button"
              onClick={() => dispatch({ type: 'SET_OTA0_PAGE', page: pIdx })}
              className="h-2.5 rounded-full cursor-pointer border border-[#161817]"
              style={{
                width: sim.ota0Page === pIdx ? '26px' : '10px',
                backgroundColor: sim.ota0Page === pIdx ? G3 : G0,
              }}
            />
          ))}
        </div>
      </div>
    );
  };

  // ==================== SLOT: ota_1 (Voice AI & Smart Home) ====================
  const renderOta1 = () => {
    // Page 1 Layer 2: Fine Control Sub-Page (Lights / Dyson Fan / Xiaomi Speaker)
    if (sim.ota1Page === 1 && sim.haDetailDevIdx !== null) {
      const dev = sim.haDevices[sim.haDetailDevIdx] ?? sim.haDevices[0];
      const devName = isEn ? dev.nameEn : dev.nameZh;
      return (
        <div
          data-testid={`sim-ota1-ha-detail-${dev.idx}`}
          className="w-full h-full flex flex-col justify-between p-5"
          style={{ color: G3 }}
        >
          <div className="flex items-center justify-between border-b-2 border-[#161817] pb-2.5">
            <button
              type="button"
              data-testid="sim-ha-detail-back"
              onClick={() => dispatch({ type: 'HA_OPEN_DETAIL', idx: null })}
              className="h-10 px-3 rounded-lg border-2 border-[#161817] text-[17px] font-black cursor-pointer"
              style={cardBgStyle(displayMode, 'G1')}
            >
              {tr.haBack}
            </button>
            <span className="text-[22px] font-black">{devName}</span>
            <button
              type="button"
              onClick={() => dispatch({ type: 'HA_TOGGLE_DEVICE', idx: dev.idx })}
              className="h-10 px-3.5 rounded-lg border-2 border-[#161817] text-[16px] font-black cursor-pointer"
              style={dev.on ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
            >
              {dev.on ? tr.haOn : tr.haOff}
            </button>
          </div>

          {dev.kind === 'light' && (
            <div className="flex-1 flex flex-col justify-center gap-6 py-4">
              {/* Brightness control */}
              <div className="space-y-2.5">
                <div className="flex justify-between text-[20px] font-black">
                  <span>{tr.haBrightness}</span>
                  <span className="font-mono">{dev.brightnessPct ?? 80}%</span>
                </div>
                <div className="grid grid-cols-5 gap-2">
                  {[20, 40, 60, 80, 100].map((val) => {
                    const active = (dev.brightnessPct ?? 80) === val;
                    return (
                      <button
                        key={val}
                        type="button"
                        onClick={() =>
                          dispatch({ type: 'HA_UPDATE_DEVICE', idx: dev.idx, patch: { brightnessPct: val, on: true } })
                        }
                        className="h-14 rounded-xl border-2 border-[#161817] font-mono text-[18px] font-black cursor-pointer"
                        style={active ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
                      >
                        {val}%
                      </button>
                    );
                  })}
                </div>
              </div>

              {/* Color Temp presets */}
              <div className="space-y-2.5">
                <div className="flex justify-between text-[20px] font-black">
                  <span>{tr.haColorTemp}</span>
                  <span className="font-mono">{dev.colorTempK ?? 4000}K</span>
                </div>
                <div className="grid grid-cols-2 gap-3">
                  {[
                    { k: 2700, zh: '暖黃 2700K', en: 'Warm 2700K' },
                    { k: 4000, zh: '自然 4000K', en: 'Neutral 4000K' },
                    { k: 5000, zh: '日光 5000K', en: 'Day 5000K' },
                    { k: 6500, zh: '冷白 6500K', en: 'Cool 6500K' },
                  ].map((ct) => {
                    const active = (dev.colorTempK ?? 4000) === ct.k;
                    return (
                      <button
                        key={ct.k}
                        type="button"
                        onClick={() =>
                          dispatch({ type: 'HA_UPDATE_DEVICE', idx: dev.idx, patch: { colorTempK: ct.k, on: true } })
                        }
                        className="h-[68px] rounded-xl border-2 border-[#161817] text-[18px] font-black cursor-pointer"
                        style={active ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
                      >
                        {isEn ? ct.en : ct.zh}
                      </button>
                    );
                  })}
                </div>
              </div>
            </div>
          )}

          {dev.kind === 'fan' && (
            <div className="flex-1 flex flex-col justify-between py-3 gap-3">
              {/* Air quality bar */}
              <div
                className="rounded-xl border border-[#161817] px-4 py-3 text-center text-[17px] font-mono font-black"
                style={cardBgStyle(displayMode, 'G1')}
              >
                PM2.5: {dev.pm25 ?? 12} | AQI: {dev.aqi ?? 24} | {tr.haFilter}: {dev.filterPct ?? 86}%
              </div>
              {/* Fan Speed 1..10 */}
              <div className="space-y-2">
                <div className="flex justify-between text-[19px] font-black">
                  <span>{tr.haFanSpeed}</span>
                  <span className="font-mono">{dev.fanSpeed ?? 4} / 10</span>
                </div>
                <div className="grid grid-cols-5 gap-2">
                  {[1, 3, 5, 8, 10].map((spd) => {
                    const active = (dev.fanSpeed ?? 4) === spd;
                    return (
                      <button
                        key={spd}
                        type="button"
                        onClick={() =>
                          dispatch({ type: 'HA_UPDATE_DEVICE', idx: dev.idx, patch: { fanSpeed: spd, on: true } })
                        }
                        className="h-12 rounded-xl border-2 border-[#161817] font-mono text-[18px] font-black cursor-pointer"
                        style={active ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
                      >
                        {spd}
                      </button>
                    );
                  })}
                </div>
              </div>
              {/* 4 Dyson Mode Buttons */}
              <div className="grid grid-cols-2 gap-3 flex-1">
                {[
                  { key: 'autoMode', label: tr.haAuto, active: Boolean(dev.autoMode) },
                  { key: 'nightMode', label: tr.haNight, active: Boolean(dev.nightMode) },
                  { key: 'oscillate', label: tr.haOscillate, active: Boolean(dev.oscillate) },
                  {
                    key: 'timerMin',
                    label: (dev.timerMin ?? 0) > 0 ? `${dev.timerMin}m` : tr.haTimerOff,
                    active: (dev.timerMin ?? 0) > 0,
                  },
                ].map((m) => (
                  <button
                    key={m.key}
                    type="button"
                    onClick={() => {
                      if (m.key === 'timerMin') {
                        const next = (dev.timerMin ?? 0) === 0 ? 60 : (dev.timerMin ?? 0) === 60 ? 120 : 0;
                        dispatch({ type: 'HA_UPDATE_DEVICE', idx: dev.idx, patch: { timerMin: next } });
                      } else {
                        dispatch({
                          type: 'HA_UPDATE_DEVICE',
                          idx: dev.idx,
                          patch: { [m.key]: !m.active },
                        });
                      }
                    }}
                    className="min-h-[78px] rounded-xl border-2 border-[#161817] text-[19px] font-black cursor-pointer"
                    style={m.active ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
                  >
                    {m.label}
                  </button>
                ))}
              </div>
            </div>
          )}

          {dev.kind === 'speaker' && (
            <div className="flex-1 flex flex-col justify-between py-3 gap-3">
              <div
                className="rounded-xl border border-[#161817] px-4 py-3 text-center text-[17px] font-bold truncate"
                style={cardBgStyle(displayMode, 'G1')}
              >
                {dev.playing ? (isEn ? 'Playing' : '播放中') : isEn ? 'Paused' : '暫停'} · {dev.trackTitle}
              </div>
              {/* Prev / Play-Pause / Next */}
              <div className="grid grid-cols-3 gap-2.5">
                <button
                  type="button"
                  onClick={() =>
                    dispatch({ type: 'HA_UPDATE_DEVICE', idx: dev.idx, patch: { trackTitle: 'Jazz Coffee Radio', playing: true } })
                  }
                  className="h-[62px] rounded-xl border-2 border-[#161817] text-[16px] font-black cursor-pointer"
                  style={cardBgStyle(displayMode, 'G1')}
                >
                  {tr.haPrev}
                </button>
                <button
                  type="button"
                  onClick={() => dispatch({ type: 'HA_TOGGLE_DEVICE', idx: dev.idx })}
                  className="h-[62px] rounded-xl border-2 border-[#161817] flex items-center justify-center cursor-pointer"
                  style={dev.playing ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
                >
                  {dev.playing ? <Pause size={24} /> : <Play size={24} />}
                </button>
                <button
                  type="button"
                  onClick={() =>
                    dispatch({ type: 'HA_UPDATE_DEVICE', idx: dev.idx, patch: { trackTitle: 'Rain & Piano Mix', playing: true } })
                  }
                  className="h-[62px] rounded-xl border-2 border-[#161817] text-[16px] font-black cursor-pointer"
                  style={cardBgStyle(displayMode, 'G1')}
                >
                  {tr.haNext}
                </button>
              </div>
              {/* Volume & Mute */}
              <div className="space-y-2">
                <div className="flex items-center justify-between">
                  <span className="text-[18px] font-black font-mono">
                    {tr.haVolume} {dev.volumePct ?? 42}%
                  </span>
                  <button
                    type="button"
                    onClick={() =>
                      dispatch({ type: 'HA_UPDATE_DEVICE', idx: dev.idx, patch: { muted: !dev.muted } })
                    }
                    className="h-9 px-3 rounded-lg border-2 border-[#161817] text-[14px] font-black flex items-center gap-1 cursor-pointer"
                    style={dev.muted ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
                  >
                    {dev.muted ? <VolumeX size={15} /> : <Volume2 size={15} />}
                    <span>{dev.muted ? tr.haMuted : tr.haMute}</span>
                  </button>
                </div>
                <div className="grid grid-cols-5 gap-2">
                  {[20, 40, 60, 80, 100].map((v) => (
                    <button
                      key={v}
                      type="button"
                      onClick={() =>
                        dispatch({ type: 'HA_UPDATE_DEVICE', idx: dev.idx, patch: { volumePct: v, muted: false } })
                      }
                      className="h-11 rounded-lg border-2 border-[#161817] font-mono text-[16px] font-black cursor-pointer"
                      style={(dev.volumePct ?? 42) === v ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
                    >
                      {v}
                    </button>
                  ))}
                </div>
              </div>
              {/* XiaoAi Quick Buttons */}
              <div className="grid grid-cols-3 gap-2">
                {[tr.haPlayMusic, tr.haStopAlarm, tr.haWakeXiaoAi].map((lbl) => (
                  <button
                    key={lbl}
                    type="button"
                    onClick={() =>
                      dispatch({ type: 'HA_UPDATE_DEVICE', idx: dev.idx, patch: { playing: lbl === tr.haPlayMusic, trackTitle: lbl } })
                    }
                    className="h-[58px] rounded-xl border-2 border-[#161817] text-[15px] font-black cursor-pointer"
                    style={cardBgStyle(displayMode, 'G1')}
                  >
                    {lbl}
                  </button>
                ))}
              </div>
            </div>
          )}

          <div className="text-center text-[13px] font-mono opacity-75">{dev.entityId}</div>
        </div>
      );
    }

    // Top Navigation Tabs inside ota_1 (Voice / Smart Home / Status)
    const renderOta1Header = (title: string) => (
      <div className="flex items-center justify-between border-b-2 border-[#161817] pb-2.5">
        <div className="flex items-center gap-2">
          <span className="text-[24px] font-black">{title}</span>
        </div>
        <div className="flex items-center gap-1.5">
          {(
            [
              { p: 0, lbl: isEn ? 'Voice' : '語音' },
              { p: 1, lbl: isEn ? 'Home' : '家電' },
              { p: 2, lbl: isEn ? 'Info' : '狀態' },
            ] as const
          ).map((tab) => (
            <button
              key={tab.p}
              type="button"
              data-testid={`sim-ota1-tab-${tab.p}`}
              onClick={() => dispatch({ type: 'SET_OTA1_PAGE', page: tab.p })}
              className="h-9 px-2.5 rounded-lg border-2 border-[#161817] text-[13px] font-black cursor-pointer"
              style={
                sim.ota1Page === tab.p
                  ? { backgroundColor: G3, color: G0 }
                  : cardBgStyle(displayMode, 'G1')
              }
            >
              {tab.lbl}
            </button>
          ))}
          {renderMenuButton()}
        </div>
      </div>
    );

    // Page 0: AI Voice Assistant
    if (sim.ota1Page === 0) {
      return (
        <div data-testid="sim-ota1-voice" className="w-full h-full flex flex-col justify-between p-5 gap-3" style={{ color: G3 }}>
          {renderOta1Header(tr.titleVoiceChat)}

          <div className="flex-1 flex flex-col justify-between py-2 gap-3">
            <div
              className="rounded-xl border-2 border-[#161817] px-4 py-3 text-[18px] font-black flex items-center gap-2.5"
              style={sim.voiceStatus === 'listening' ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
            >
              <Mic size={22} />
              <span>
                {sim.voiceStatus === 'listening'
                  ? tr.voiceListening
                  : sim.voiceStatus === 'done'
                    ? tr.voiceReplyDone
                    : tr.voiceIdleHint}
              </span>
            </div>

            <div className="flex-1 rounded-2xl border-2 border-[#161817] p-4 flex flex-col gap-3" style={{ backgroundColor: G0 }}>
              <div>
                <div className="text-[13px] font-mono font-bold uppercase opacity-70">
                  {isEn ? 'USER VOICE' : '語音提問'}
                </div>
                <div className="text-[20px] font-extrabold mt-1">{sim.voiceLastQuestion}</div>
              </div>
              <div className="border-t border-[#161817]/30 pt-3">
                <div className="text-[13px] font-mono font-bold uppercase opacity-70">
                  {isEn ? 'ASSIST REPLY' : 'AI 執行回覆'}
                </div>
                <div data-testid="sim-voice-reply" className="text-[22px] font-black mt-1 leading-snug">
                  {sim.voiceLastReply}
                </div>
              </div>
            </div>

            <button
              type="button"
              data-testid="sim-voice-ptt-btn"
              onClick={() => dispatch({ type: 'VOICE_START_OR_STOP' })}
              className="w-full h-[78px] rounded-2xl border-[3px] border-[#161817] text-[22px] font-black flex items-center justify-center gap-2.5 cursor-pointer"
              style={{ backgroundColor: G3, color: G0 }}
            >
              <Mic size={24} />
              <span>{sim.voiceStatus === 'listening' ? tr.voiceStopBtn : tr.voiceStartBtn}</span>
            </button>
          </div>
        </div>
      );
    }

    // Page 1 Layer 1: Exact 6 HA Smart Home Cards
    if (sim.ota1Page === 1) {
      return (
        <div data-testid="sim-ota1-ha-l1" className="w-full h-full flex flex-col justify-between p-5 gap-3" style={{ color: G3 }}>
          {renderOta1Header(tr.titleSmartHome)}

          <div className="text-[14px] font-bold opacity-80">{tr.haTapHint}</div>

          <div className={`flex-1 grid gap-3 ${isLand ? 'grid-cols-3 grid-rows-2' : 'grid-cols-2 grid-rows-3'}`}>
            {sim.haDevices.map((dev) => {
              const active = dev.kind === 'speaker' ? Boolean(dev.playing) : dev.on;
              const subMetric =
                dev.kind === 'light'
                  ? `${dev.brightnessPct ?? 80}% · ${dev.colorTempK ?? 4000}K`
                  : dev.kind === 'fan'
                    ? `${tr.haFanSpeed} ${dev.fanSpeed ?? 4} · PM2.5 ${dev.pm25 ?? 12}`
                    : `${tr.haVolume} ${dev.volumePct ?? 42}%`;
              return (
                <div
                  key={dev.idx}
                  data-testid={`sim-ha-card-${dev.idx}`}
                  className="rounded-2xl border-[2.5px] border-[#161817] p-3.5 flex flex-col justify-between relative"
                  style={
                    active
                      ? { backgroundColor: G3, color: G0 }
                      : { ...cardBgStyle(displayMode, 'G1'), color: G3 }
                  }
                >
                  <div className="flex items-start justify-between gap-1">
                    <button
                      type="button"
                      onClick={() => dispatch({ type: 'HA_TOGGLE_DEVICE', idx: dev.idx })}
                      className="flex items-center gap-2 text-left cursor-pointer"
                    >
                      {dev.kind === 'light' ? (
                        <Lightbulb size={28} strokeWidth={2.2} />
                      ) : dev.kind === 'fan' ? (
                        <Fan size={28} strokeWidth={2.2} />
                      ) : (
                        <Speaker size={28} strokeWidth={2.2} />
                      )}
                    </button>
                    <button
                      type="button"
                      data-testid={`sim-ha-detail-btn-${dev.idx}`}
                      aria-label={`細調 ${dev.nameZh}`}
                      onClick={() => dispatch({ type: 'HA_OPEN_DETAIL', idx: dev.idx })}
                      className="w-9 h-9 rounded-lg border flex items-center justify-center cursor-pointer"
                      style={{
                        borderColor: active ? G0 : G3,
                        color: active ? G0 : G3,
                      }}
                    >
                      <Sliders size={16} />
                    </button>
                  </div>

                  <button
                    type="button"
                    data-testid={`sim-ha-toggle-${dev.idx}`}
                    onClick={() => dispatch({ type: 'HA_TOGGLE_DEVICE', idx: dev.idx })}
                    className="text-left mt-2 cursor-pointer"
                  >
                    <div className="text-[22px] font-black leading-tight">
                      {isEn ? dev.nameEn : dev.nameZh}
                    </div>
                    <div className="text-[13px] font-mono font-bold opacity-85 mt-1">{subMetric}</div>
                    <div className="text-[16px] font-black mt-2">{active ? tr.haOn : tr.haOff}</div>
                  </button>
                </div>
              );
            })}
          </div>
        </div>
      );
    }

    // Page 2: Device Status
    return (
      <div data-testid="sim-ota1-status" className="w-full h-full flex flex-col justify-between p-5 gap-3" style={{ color: G3 }}>
        {renderOta1Header(tr.titleDeviceStatus)}
        <div className="flex-1 flex flex-col gap-3 py-1">
          <div className="rounded-xl border-2 border-[#161817] p-4 space-y-2" style={cardBgStyle(displayMode, 'G1')}>
            <div className="text-[20px] font-black font-mono flex items-center gap-2">
              <Battery size={22} />
              <span>
                {tr.batLabel}: {sim.batteryPct}%{batTag}
              </span>
            </div>
            <div className="text-[16px] font-mono font-bold">
              {isEn ? 'Voltage: 4085 mV · Current: -38 mA' : '電壓: 4085 mV · 電流: -38 mA'}
            </div>
          </div>

          <div className="rounded-xl border-2 border-[#161817] p-4 space-y-2" style={cardBgStyle(displayMode, 'G1')}>
            <div className="text-[18px] font-black font-mono">
              {isEn ? `Indoor Temp: ${sim.indoorTemp.toFixed(1)} °C` : `室內溫度: ${sim.indoorTemp.toFixed(1)} °C (SHT4x)`}
            </div>
            <div className="text-[18px] font-black font-mono">
              {isEn ? `Indoor Hum: ${sim.indoorHum} %` : `室內濕度: ${sim.indoorHum} %`}
            </div>
            <div className="text-[18px] font-black font-mono flex items-center gap-2">
              <Wifi size={18} />
              <span>Wi-Fi RSSI: {sim.wifiRssi} dBm · Home Assistant OK</span>
            </div>
          </div>

          <div className="grid grid-cols-1 gap-2.5 mt-auto">
            <button
              type="button"
              onClick={() => dispatch({ type: 'UPDATE_NVS', patch: { textOnlyReply: !sim.nvs.textOnlyReply } })}
              className="h-[58px] rounded-xl border-2 border-[#161817] px-4 flex items-center justify-between text-[17px] font-black cursor-pointer"
              style={sim.nvs.textOnlyReply ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
            >
              <span>{isEn ? 'Text-Only Reply' : '僅文字回覆（不播小愛）'}</span>
              <span className="font-mono">{sim.nvs.textOnlyReply ? 'ON' : 'OFF'}</span>
            </button>
            <button
              type="button"
              onClick={() => dispatch({ type: 'UPDATE_NVS', patch: { haLockMode: !sim.nvs.haLockMode } })}
              className="h-[58px] rounded-xl border-2 border-[#161817] px-4 flex items-center justify-between text-[17px] font-black cursor-pointer"
              style={sim.nvs.haLockMode ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
            >
              <span>{isEn ? 'Lock Smart Home Mode' : '純家電鎖定（不回時鐘）'}</span>
              <span className="font-mono">{sim.nvs.haLockMode ? 'ON' : 'OFF'}</span>
            </button>
          </div>
        </div>
      </div>
    );
  };

  // ==================== SLOT: ota_2 (CrossPoint Reader) ====================
  const renderOta2 = () => {
    const activeBook = READER_BOOKS_DEFAULT.find((b) => b.id === sim.activeBookId) ?? READER_BOOKS_DEFAULT[0];
    const pageIdx = sim.bookPageIndices[activeBook.id] ?? 0;

    if (sim.ota2View === 'reader') {
      return (
        <div data-testid="sim-ota2-reader" className="w-full h-full flex flex-col justify-between p-5" style={{ color: G3 }}>
          {/* StickyVoiceNote.cpp Recording Banner Overlay */}
          {sim.readerVoiceNoteRecording ? (
            <div
              data-testid="sim-reader-voicenote-banner"
              className="rounded-xl border-2 border-[#161817] px-3 py-2 flex items-center justify-between gap-2 mb-2"
              style={{ backgroundColor: G3, color: G0 }}
            >
              <span className="text-[14px] font-black truncate">{tr.readerVoiceRecBanner}</span>
              <button
                type="button"
                onClick={() => dispatch({ type: 'READER_TOGGLE_VOICE_NOTE' })}
                className="px-2.5 py-1 rounded border border-[#eceeed] text-[13px] font-black shrink-0 cursor-pointer"
              >
                {tr.readerVoiceRecStop}
              </button>
            </div>
          ) : (
            <div className="flex items-center justify-between border-b border-[#161817]/40 pb-2 text-[14px] font-bold">
              <button
                type="button"
                data-testid="sim-reader-back-shelf"
                onClick={() => dispatch({ type: 'READER_BACK_SHELF' })}
                className="px-2.5 py-1 rounded border border-[#161817] cursor-pointer"
              >
                {tr.haBack}
              </button>
              <span className="font-black truncate px-2">{activeBook.title}</span>
              <div className="flex items-center gap-1.5">
                <button
                  type="button"
                  data-testid="sim-reader-rec-btn"
                  onClick={() => dispatch({ type: 'READER_TOGGLE_VOICE_NOTE' })}
                  className="px-2 py-1 rounded border border-[#161817] flex items-center gap-1 cursor-pointer"
                >
                  <Mic size={13} />
                  <span>{isEn ? 'Note' : '語音筆記'}</span>
                </button>
                <button
                  type="button"
                  onClick={() => dispatch({ type: 'READER_TOGGLE_VERTICAL' })}
                  className="px-2 py-1 rounded border border-[#161817] cursor-pointer"
                >
                  {sim.readerVertical ? '橫排' : '直排'}
                </button>
                {renderMenuButton()}
              </div>
            </div>
          )}

          {/* Reading Body */}
          <div
            data-testid="sim-reader-text"
            className="flex-1 py-4 overflow-hidden text-[22px] leading-[1.75] font-medium whitespace-pre-wrap"
            style={sim.readerVertical ? { writingMode: 'vertical-rl' } : undefined}
          >
            {activeBook.pages[pageIdx]}
          </div>

          {/* Bottom Page Controls */}
          <div className="flex items-center justify-between border-t border-[#161817]/40 pt-2.5">
            <button
              type="button"
              data-testid="sim-reader-prev-page"
              onClick={() => dispatch({ type: 'READER_TURN_PAGE', delta: -1 })}
              className="h-10 px-4 rounded-lg border-2 border-[#161817] text-[15px] font-black cursor-pointer"
              style={cardBgStyle(displayMode, 'G1')}
            >
              {tr.btnPrevPage}
            </button>
            <span data-testid="sim-reader-progress" className="text-[15px] font-mono font-black">
              {pageIdx + 1} / {activeBook.pages.length} ({Math.round(((pageIdx + 1) / activeBook.pages.length) * 100)}%)
            </span>
            <button
              type="button"
              data-testid="sim-reader-next-page"
              onClick={() => dispatch({ type: 'READER_TURN_PAGE', delta: 1 })}
              className="h-10 px-4 rounded-lg border-2 border-[#161817] text-[15px] font-black cursor-pointer"
              style={cardBgStyle(displayMode, 'G1')}
            >
              {tr.btnNextPage}
            </button>
          </div>
        </div>
      );
    }

    // Bookshelf View
    return (
      <div data-testid="sim-ota2-bookshelf" className="w-full h-full flex flex-col justify-between p-5 gap-3" style={{ color: G3 }}>
        <div className="flex items-center justify-between border-b-2 border-[#161817] pb-2.5">
          <div>
            <div className="text-[24px] font-black flex items-center gap-2">
              <BookOpen size={22} />
              <span>{tr.readerBookshelf}</span>
            </div>
            <div className="text-[13px] font-bold opacity-80 flex items-center gap-1.5 mt-0.5">
              <WifiOff size={13} />
              <span>{tr.readerWifiOff}</span>
            </div>
          </div>
          {renderMenuButton()}
        </div>

        <div className="flex-1 flex flex-col gap-3 py-1">
          {READER_BOOKS_DEFAULT.map((book) => {
            const pIdx = sim.bookPageIndices[book.id] ?? 0;
            const pct = Math.round(((pIdx + 1) / book.pages.length) * 100);
            const selected = sim.activeBookId === book.id;
            return (
              <button
                key={book.id}
                type="button"
                data-testid={`sim-book-${book.id}`}
                onClick={() => dispatch({ type: 'READER_OPEN_BOOK', bookId: book.id })}
                className="w-full p-4 rounded-2xl border-2 border-[#161817] text-left flex items-center justify-between gap-3 cursor-pointer"
                style={selected ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
              >
                <div className="min-w-0">
                  <div className="text-[22px] font-black truncate">{book.title}</div>
                  <div className="text-[14px] font-bold opacity-80 mt-0.5">
                    {book.author} · {book.format}
                  </div>
                </div>
                <div className="text-right font-mono shrink-0">
                  <div className="text-[20px] font-black">{pct}%</div>
                  <div className="text-[12px] font-bold">
                    P.{pIdx + 1}/{book.pages.length}
                  </div>
                </div>
              </button>
            );
          })}
        </div>

        {/* Offline Voice Notes Queue Flush */}
        <button
          type="button"
          data-testid="sim-reader-flush-queue"
          onClick={() => dispatch({ type: 'READER_FLUSH_QUEUE' })}
          className="w-full h-[58px] rounded-xl border-2 border-[#161817] text-[17px] font-black cursor-pointer"
          style={sim.readerOfflineQueueCount > 0 ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
        >
          {tr.readerQueueFlush} ({sim.readerOfflineQueueCount})
        </button>
      </div>
    );
  };

  // ==================== SLOT: ota_3 (USB Serial Sub-Display) ====================
  const renderOta3 = () => (
    <div data-testid="sim-ota3-usb" className="w-full h-full flex flex-col justify-between p-5" style={{ color: G3 }}>
      <div className="flex items-center justify-between">
        <div className="text-[15px] font-mono font-black flex items-center gap-1.5">
          <Usb size={18} />
          <span>STKY / EVNT · 921600 baud</span>
        </div>
        {renderMenuButton()}
      </div>

      {sim.usbStreamingActive ? (
        <div className="flex-1 flex flex-col justify-center gap-4 py-4">
          <div className="rounded-2xl border-[3px] border-[#161817] p-5 space-y-3" style={cardBgStyle(displayMode, 'G1')}>
            <div className="flex items-center justify-between">
              <span className="text-[18px] font-black flex items-center gap-2">
                <Monitor size={20} />
                <span>Raspberry Pi / PC Host Telemetry</span>
              </span>
              <span className="font-mono text-[13px] font-bold">FRM #{sim.usbFrameCount}</span>
            </div>
            <div className="grid grid-cols-2 gap-3 font-mono">
              <div className="p-3 rounded-xl border border-[#161817]" style={{ backgroundColor: G0 }}>
                <div className="text-[12px] font-bold">CPU LOAD</div>
                <div className="text-[28px] font-black">24%</div>
              </div>
              <div className="p-3 rounded-xl border border-[#161817]" style={{ backgroundColor: G0 }}>
                <div className="text-[12px] font-bold">RAM USED</div>
                <div className="text-[28px] font-black">3.8 GB</div>
              </div>
              <div className="p-3 rounded-xl border border-[#161817]" style={{ backgroundColor: G0 }}>
                <div className="text-[12px] font-bold">DOCKER</div>
                <div className="text-[24px] font-black">6 UP</div>
              </div>
              <div className="p-3 rounded-xl border border-[#161817]" style={{ backgroundColor: G0 }}>
                <div className="text-[12px] font-bold">LATENCY</div>
                <div className="text-[24px] font-black">18 ms</div>
              </div>
            </div>
          </div>
          <button
            type="button"
            data-testid="sim-usb-toggle-stream"
            onClick={() => dispatch({ type: 'USB_TOGGLE_STREAM' })}
            className="h-[58px] rounded-xl border-2 border-[#161817] text-[18px] font-black cursor-pointer"
          >
            {isEn ? 'Stop Host Stream (Standby)' : '停止主機串流（返回待機）'}
          </button>
        </div>
      ) : (
        <div className="flex-1 flex flex-col items-center justify-center text-center gap-4 px-3">
          <div className="text-[28px] font-black">{tr.usbTitle}</div>
          <div className="text-[18px] font-mono font-bold">{tr.usbSpec}</div>
          <div className="w-full rounded-2xl border-2 border-[#161817] p-6 space-y-3 mt-2" style={cardBgStyle(displayMode, 'G1')}>
            <div className="text-[18px] font-extrabold">{tr.usbWaiting}</div>
            <div className="text-[16px] font-bold opacity-85">{tr.usbSupport}</div>
            <div className="text-[15px] font-bold opacity-80">{tr.usbHint}</div>
          </div>
          <button
            type="button"
            data-testid="sim-usb-toggle-stream"
            onClick={() => dispatch({ type: 'USB_TOGGLE_STREAM' })}
            className="w-full h-[60px] rounded-xl border-2 border-[#161817] text-[18px] font-black cursor-pointer mt-2"
            style={{ backgroundColor: G3, color: G0 }}
          >
            {isEn ? 'Simulate STKY Host Frame Push' : '模擬電腦推送 STKY 副屏畫面'}
          </button>
        </div>
      )}

      <div className="text-center text-[13px] font-mono opacity-75">
        {tr.usbHint}
      </div>
    </div>
  );

  return (
    <div
      data-testid="firmware-simulator-screen"
      data-slot={sim.slot}
      data-locale={sim.nvs.locale}
      className="relative w-full h-full select-none overflow-hidden"
      style={{ backgroundColor: G0, color: G3 }}
    >
      {sim.slot === 'ota_0' && renderOta0()}
      {sim.slot === 'ota_1' && renderOta1()}
      {sim.slot === 'ota_2' && renderOta2()}
      {renderMenuOverlay()}
    </div>
  );
};
