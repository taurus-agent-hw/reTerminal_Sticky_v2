import React, { useState } from 'react';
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
  formatLunarEn,
  formatLunarZh,
  getLocalSettingRows,
  gregorianToLunar,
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
  hour: number;
  minute: number;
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
  const hour = ld.getUTCHours();
  const minute = ld.getUTCMinutes();
  const hhmm = `${String(hour).padStart(2, '0')}:${String(minute).padStart(2, '0')}`;
  return { date: d, year, month, day, weekday, hour, minute, hhmm };
}

const MinimalBatterySvg: React.FC<{ pct: number; charging: boolean; usb: boolean }> = ({
  pct,
  charging,
  usb,
}) => {
  const fillW = Math.max(0, Math.min(24, Math.round((pct * 24) / 100)));
  return (
    <div className="flex items-center gap-1.5">
      <svg width="34" height="16" viewBox="0 0 34 16" className="block">
        <rect x="1" y="1" width="29" height="14" fill="none" stroke={G3} strokeWidth="2" />
        <rect x="30" y="5" width="3" height="6" fill={G3} />
        {fillW > 0 && <rect x="3.5" y="3.5" width={fillW} height="9" fill={G3} />}
        {(charging || usb) && (
          <path
            d="M 16 1 L 10 9 L 15 9 L 13 15 L 21 7 L 16 7 Z"
            fill={G3}
            stroke={G0}
            strokeWidth="1.4"
            strokeLinejoin="round"
          />
        )}
      </svg>
      {!charging && !usb && pct <= 20 && (
        <span className="text-[16px] font-black font-mono leading-none">! {pct}%</span>
      )}
    </div>
  );
};

const SkyArchSvg: React.FC<{
  isDay: boolean;
  arcPos: number;
  moonPhaseIdx: number;
  sunriseMin: number;
  sunsetMin: number;
  displayMode: DisplayMode;
  compact?: boolean;
}> = ({ isDay, arcPos, sunriseMin, sunsetMin, displayMode, compact }) => {
  const outerR = compact ? 106 : 126;
  const w = (outerR + 18) * 2;
  const hy = outerR + 12;
  const h = hy + 26;
  const cx = w / 2;
  const innerR = outerR - 4;
  const arcDeg = 28 + Math.max(0, Math.min(1, arcPos)) * 124;
  const rad = (arcDeg * Math.PI) / 180;
  const orbitR = outerR * 0.66;
  const bx = cx - Math.cos(rad) * orbitR;
  const by = hy - Math.sin(rad) * orbitR;

  return (
    <svg width={w} height={h} viewBox={`0 0 ${w} ${h}`} className="block mx-auto">
      <defs>
        <pattern id="nightStippleV26" width="4" height="4" patternUnits="userSpaceOnUse">
          <rect width="4" height="4" fill={G0} />
          <rect x="0" y="0" width="1.6" height="1.6" fill={G3} />
        </pattern>
      </defs>
      {/* Night dome fill */}
      {!isDay && (
        <path
          d={`M ${cx - innerR} ${hy} A ${innerR} ${innerR} 0 0 1 ${cx + innerR} ${hy} Z`}
          fill={displayMode === '1bit_dither' ? 'url(#nightStippleV26)' : G2}
        />
      )}
      {/* Double Horology Arch Bezel */}
      <path d={`M ${cx - outerR} ${hy} A ${outerR} ${outerR} 0 0 1 ${cx + outerR} ${hy}`} fill="none" stroke={G3} strokeWidth="2.4" />
      <path d={`M ${cx - innerR} ${hy} A ${innerR} ${innerR} 0 0 1 ${cx + innerR} ${hy}`} fill="none" stroke={G3} strokeWidth="1" />
      {/* Cardinal Ticks (0, 45, 90, 135, 180) */}
      {[0, 45, 90, 135, 180].map((deg) => {
        const r = (deg * Math.PI) / 180;
        const x0 = cx - Math.cos(r) * (innerR - 7);
        const y0 = hy - Math.sin(r) * (innerR - 7);
        const x1 = cx - Math.cos(r) * innerR;
        const y1 = hy - Math.sin(r) * innerR;
        return <line key={deg} x1={x0} y1={y0} x2={x1} y2={y1} stroke={isDay ? G3 : G0} strokeWidth="2" />;
      })}
      {/* Crisp 2px horizon baseline + zenith tick */}
      <line x1={cx - outerR - 10} y1={hy} x2={cx + outerR + 10} y2={hy} stroke={G3} strokeWidth="2" />
      <line x1={cx} y1={hy - outerR - 6} x2={cx} y2={hy - outerR} stroke={G3} strokeWidth="2" />

      {/* Sun or Moon Orb */}
      {isDay ? (
        <g>
          <circle cx={bx} cy={by} r={13} fill={G3} />
          <circle cx={bx} cy={by} r={9.5} fill={G0} />
          <circle cx={bx} cy={by} r={6.5} fill={G3} />
          {[0, 45, 90, 135, 180, 225, 270, 315].map((deg) => {
            const a = (deg * Math.PI) / 180;
            return (
              <line
                key={deg}
                x1={bx + Math.cos(a) * 17}
                y1={by + Math.sin(a) * 17}
                x2={bx + Math.cos(a) * 22}
                y2={by + Math.sin(a) * 22}
                stroke={G3}
                strokeWidth="2"
              />
            );
          })}
        </g>
      ) : (
        <g>
          {[[-76, -34], [-52, -72], [-14, -84], [26, -78], [60, -56], [82, -26]].map(([dx, dy], i) => (
            <circle key={i} cx={cx + (dx * outerR) / 116} cy={hy + (dy * outerR) / 116} r={1.8} fill={G0} />
          ))}
          <circle cx={bx} cy={by} r={16} fill={G0} stroke={G3} strokeWidth="2" />
          <circle cx={bx + 5} cy={by - 2} r={12} fill={G3} />
        </g>
      )}

      {/* Lower-right bold carved cloud (never overlaps orb) */}
      <g transform={`translate(${bx > cx + outerR / 6 ? cx - outerR * 0.3 : cx + outerR * 0.3}, ${hy - 24})`}>
        <circle cx="-13" cy="2" r="12" fill={G3} />
        <circle cx="-2" cy="-5" r="16" fill={G3} />
        <circle cx="13" cy="3" r="12" fill={G3} />
        <rect x="-13" y="-2" width="26" height="16" fill={G3} />
        <circle cx="-13" cy="2" r="9" fill={G0} />
        <circle cx="-2" cy="-5" r="13" fill={G0} />
        <circle cx="13" cy="3" r="9" fill={G0} />
        <rect x="-13" y="0" width="26" height="12" fill={G0} />
      </g>

      {/* Minimalist sunrise / sunset horizon labels BELOW horizon (zero Chinese captions) */}
      <text x={cx - outerR - 6} y={hy + 20} fontSize="16" fontWeight="700" fill={G3} fontFamily="monospace">
        ↑{formatHHMM(sunriseMin)}
      </text>
      <text x={cx + outerR + 6} y={hy + 20} textAnchor="end" fontSize="16" fontWeight="700" fill={G3} fontFamily="monospace">
        ↓{formatHHMM(sunsetMin)}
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
}> = ({ indoorTemp, indoorHum, outdoorMin, outdoorMax, outdoorPop }) => {
  return (
    <div className="relative w-full h-[154px] px-4">
      <svg viewBox="0 0 432 154" className="w-full h-full">
        <defs>
          <pattern id="gableDitherV26" width="4" height="4" patternUnits="userSpaceOnUse">
            <rect width="1" height="1" fill={G3} />
          </pattern>
        </defs>
        {/* Frameless architectural Nordic low-pitched roof house — NO outer box, NO 室內/室外 labels */}
        <polygon points="110,6 12,52 208,52" fill="url(#gableDitherV26)" />
        <line x1="2" y1="52" x2="110" y2="4" stroke={G3} strokeWidth="3.2" strokeLinecap="round" />
        <line x1="110" y1="4" x2="218" y2="52" stroke={G3} strokeWidth="3.2" strokeLinecap="round" />
        <line x1="12" y1="48" x2="12" y2="146" stroke={G3} strokeWidth="3" />
        <line x1="208" y1="48" x2="208" y2="146" stroke={G3} strokeWidth="3" />

        {/* Continuous 3px ground baseline separating indoor & outdoor floor */}
        <line x1="0" y1="146" x2="432" y2="146" stroke={G3} strokeWidth="3" />

        {/* Inside house: Big indoor temp + water droplet humidity */}
        <text x="110" y="96" textAnchor="middle" fontSize="42" fontWeight="800" fill={G3} fontFamily="monospace">
          {indoorTemp.toFixed(1)}°
        </text>
        <g transform="translate(74, 114)">
          <path d="M 7 1 C 7 1 13 8 13 12 A 6 6 0 0 1 1 12 C 1 8 7 1 7 1 Z" fill="none" stroke={G3} strokeWidth="2" />
          <text x="20" y="16" fontSize="24" fontWeight="700" fill={G3} fontFamily="monospace">
            {Math.round(indoorHum)}%
          </text>
        </g>

        {/* Minimal geometric Nordic pine tree on far right ground */}
        <g transform="translate(402, 114)">
          <line x1="12" y1="20" x2="12" y2="32" stroke={G3} strokeWidth="3" />
          <polygon points="12,1 1,20 23,20" fill="none" stroke={G3} strokeWidth="2.2" strokeLinejoin="round" />
        </g>

        {/* Outdoor open zone: Min–Max range + conditional umbrella POP (>=10%) */}
        <text x="312" y="96" textAnchor="middle" fontSize="34" fontWeight="800" fill={G3} fontFamily="monospace">
          {outdoorMin}°–{outdoorMax}°
        </text>
        {outdoorPop >= 10 && (
          <g transform="translate(274, 114)">
            <path d="M 1 10 A 8 8 0 0 1 17 10 Z" fill="none" stroke={G3} strokeWidth="1.8" />
            <path d="M 9 10 L 9 16 A 2 2 0 0 1 5 16" fill="none" stroke={G3} strokeWidth="1.8" />
            <text x="24" y="16" fontSize="24" fontWeight="700" fill={G3} fontFamily="monospace">
              {outdoorPop}%
            </text>
          </g>
        )}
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
  const [photoWatchMode, setPhotoWatchMode] = useState(false);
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

  // 2. Deep Sleep Screen (Exact sticky_sleep_calendar.h Style-2 Frameless Editorial OR Custom Image)
  if (sim.sleeping) {
    const firstWeekday = new Date(Date.UTC(parsed.year, parsed.month - 1, 1)).getUTCDay();
    const daysInMonth = new Date(Date.UTC(parsed.year, parsed.month, 0)).getUTCDate();
    const rowsUsed = Math.min(6, Math.max(5, Math.ceil((firstWeekday + daysInMonth) / 7)));
    const totalSlots = rowsUsed * 7;
    const cells: (number | null)[] = [];
    for (let i = 0; i < firstWeekday; i++) cells.push(null);
    for (let d = 1; d <= daysInMonth; d++) cells.push(d);
    while (cells.length < totalSlots) cells.push(null);

    const todayKey = `${parsed.year}${String(parsed.month).padStart(2, '0')}${String(parsed.day).padStart(2, '0')}`;
    const todayHoliday = TAIWAN_HOLIDAYS_2026[todayKey];
    const weekdaysFullZh = ['星期日', '星期一', '星期二', '星期三', '星期四', '星期五', '星期六'];
    const weekdaysFullEn = ['SUNDAY', 'MONDAY', 'TUESDAY', 'WEDNESDAY', 'THURSDAY', 'FRIDAY', 'SATURDAY'];
    const gridCols = isEn ? ['S', 'M', 'T', 'W', 'T', 'F', 'S'] : ['日', '一', '二', '三', '四', '五', '六'];
    const ymStr = isEn
      ? `${['JAN', 'FEB', 'MAR', 'APR', 'MAY', 'JUN', 'JUL', 'AUG', 'SEP', 'OCT', 'NOV', 'DEC'][parsed.month - 1]} ${parsed.year}`
      : `${parsed.year}年${parsed.month}月`;
    const wdLabel = isEn ? weekdaysFullEn[parsed.weekday] : weekdaysFullZh[parsed.weekday];
    const metaLine = `${isEn ? formatLunarEn(lunar) : formatLunarZh(lunar)}${todayHoliday ? ` · ${todayHoliday}` : ''}`;
    const weatherLine = `${isEn ? 'Partly Cloudy' : '多雲'} ${sim.outdoorMin}°–${sim.outdoorMax}° · ${sim.outdoorPop}%`;
    const envLeft = isEn
      ? `In ${sim.indoorTemp.toFixed(1)}°C · ${Math.round(sim.indoorHum)}%`
      : `室內 ${sim.indoorTemp.toFixed(1)}°C · ${Math.round(sim.indoorHum)}%`;
    const batRight = isEn
      ? `Bat ${sim.batteryPct}%${sim.charging ? '+' : ''}`
      : `電量 ${sim.batteryPct}%${sim.charging ? '充' : ''}`;

    const renderEditorialGrid = () => (
      <div className="relative flex-1 flex flex-col">
        {/* Full-height G1 weekend vertical columns (Sun=0, Sat=6) */}
        <div
          className="absolute top-0 bottom-0 left-[3px] rounded-[10px] pointer-events-none"
          style={{ width: 'calc((100% / 7) - 6px)', ...cardBgStyle(displayMode, 'G1') }}
        />
        <div
          className="absolute top-0 bottom-0 right-[3px] rounded-[10px] pointer-events-none"
          style={{ width: 'calc((100% / 7) - 6px)', ...cardBgStyle(displayMode, 'G1') }}
        />
        <div className="relative z-10 grid grid-cols-7 text-center pt-1.5 pb-2 border-b border-[#161817]">
          {gridCols.map((colLbl, idx) => (
            <div
              key={`${colLbl}_${idx}`}
              className={`text-[20px] ${idx === 0 || idx === 6 ? 'font-black' : 'font-semibold'}`}
            >
              {colLbl}
            </div>
          ))}
        </div>
        <div
          className="relative z-10 flex-1 grid grid-cols-7 pt-1 font-mono"
          style={{ gridTemplateRows: `repeat(${rowsUsed}, minmax(0, 1fr))` }}
        >
          {cells.slice(0, totalSlots).map((dayNum, idx) => {
            if (!dayNum) return <div key={`empty_${idx}`} />;
            const key = `${parsed.year}${String(parsed.month).padStart(2, '0')}${String(dayNum).padStart(2, '0')}`;
            const isHoliday = Boolean(TAIWAN_HOLIDAYS_2026[key]);
            const isToday = dayNum === parsed.day;
            const isWeekend = idx % 7 === 0 || idx % 7 === 6;
            return (
              <div key={dayNum} className="flex items-center justify-center p-1">
                <div
                  className="w-full h-full rounded-[10px] flex items-center justify-center text-[21px]"
                  style={{
                    fontWeight: isToday || isHoliday || isWeekend ? 800 : 500,
                    backgroundColor: isToday ? G3 : isHoliday ? G0 : 'transparent',
                    color: isToday ? G0 : G3,
                    border: !isToday && isHoliday ? `2px solid ${G3}` : 'none',
                  }}
                >
                  {dayNum}
                </div>
              </div>
            );
          })}
        </div>
      </div>
    );

    return (
      <button
        type="button"
        data-testid="sim-sleep-screen"
        onClick={() => dispatch({ type: 'WAKE_FROM_SLEEP' })}
        className="w-full h-full text-left flex flex-col justify-between cursor-pointer"
        style={{ backgroundColor: G0, color: G3 }}
      >
        {sim.nvs.sleepStyle === 'calendar' ? (
          isLand ? (
            /* Landscape 800x480 Two-Column Editorial Calendar (sticky_sleep_calendar.h) */
            <div data-testid="sim-sleep-calendar" className="w-full h-full flex px-7 py-6 gap-6">
              <div className="w-[314px] flex flex-col justify-between shrink-0">
                <div>
                  <div className="text-[28px] font-black pb-2.5 border-b border-[#161817]">{ymStr}</div>
                  <div className="flex justify-center mt-3">
                    <span
                      className="px-5 py-1.5 rounded-[10px] text-[24px] font-black"
                      style={{ backgroundColor: G3, color: G0 }}
                    >
                      {wdLabel}
                    </span>
                  </div>
                  <div className="text-[138px] font-black font-mono leading-[0.92] text-center mt-2">
                    {parsed.day}
                  </div>
                  <div className="text-[20px] font-bold text-center mt-2">{metaLine}</div>
                </div>
                <div className="border-t border-[#161817] pt-2.5 text-center space-y-1">
                  <div className="text-[17px] font-semibold flex items-center justify-center gap-1.5">
                    <Cloud size={17} />
                    <span>{weatherLine}</span>
                  </div>
                  <div className="text-[16px] font-mono font-semibold">
                    {envLeft} · {batRight}
                  </div>
                </div>
              </div>
              <div className="w-[1px] bg-[#161817] my-1 shrink-0" />
              <div className="flex-1 flex flex-col">{renderEditorialGrid()}</div>
            </div>
          ) : (
            /* Portrait 480x800 Frameless Editorial Calendar (sticky_sleep_calendar.h) */
            <div data-testid="sim-sleep-calendar" className="w-full h-full flex flex-col justify-between px-8 py-7">
              <div>
                <div className="flex items-center justify-between pb-3 border-b border-[#161817]">
                  <span className="text-[30px] font-black leading-none">{ymStr}</span>
                  <span
                    className="px-4 py-1.5 rounded-[10px] text-[24px] font-black leading-none"
                    style={{ backgroundColor: G3, color: G0 }}
                  >
                    {wdLabel}
                  </span>
                </div>
                <div className="text-[148px] font-black font-mono leading-[0.95] text-center mt-3">
                  {parsed.day}
                </div>
                <div className={`text-[21px] text-center mt-1 ${todayHoliday ? 'font-black' : 'font-semibold'}`}>
                  {metaLine}
                </div>
                <div className="text-[19px] font-semibold text-center mt-1.5 pb-4 border-b border-[#161817] flex items-center justify-center gap-2">
                  <Cloud size={19} />
                  <span>{weatherLine}</span>
                </div>
              </div>

              <div className="flex-1 flex flex-col py-3">{renderEditorialGrid()}</div>

              <div className="border-t border-[#161817] pt-3 flex items-center justify-between text-[20px] font-mono font-semibold">
                <span>{envLeft}</span>
                <span>{batRight}</span>
              </div>
            </div>
          )
        ) : (
          <div className="w-full h-full flex flex-col items-center justify-center p-8 text-center">
            <div className="w-full h-full flex flex-col items-center justify-center border-2 border-[#161817] rounded-2xl p-8">
              <div className="text-[13px] font-mono font-bold tracking-[0.28em] uppercase mb-3 opacity-75">
                DEEP SLEEP · CUSTOM ARTWORK
              </div>
              <img
                src="./logo.png"
                alt="Taurus Brand Sleep"
                className="w-40 h-40 mx-auto mb-4 object-contain"
                style={{ filter: 'grayscale(100%) contrast(1.4)' }}
              />
              <div className="text-[48px] font-black tracking-tight leading-none font-mono">
                {parsed.hhmm}
              </div>
              <div className="text-[22px] font-bold mt-4">
                {parsed.year}/{String(parsed.month).padStart(2, '0')}/{String(parsed.day).padStart(2, '0')} · {wdLabel}
              </div>
              <div className="text-[18px] font-semibold mt-2">{metaLine}</div>
              <div className="mt-10 text-[16px] font-mono font-semibold">
                {envLeft} · {batRight}
              </div>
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
      { idx: 4, label: tr.btnDeepSleep, active: false },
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

          {/* 4 Tri-Boot + Sleep Rows (v2.9) */}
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

      // clockView === 0: Exact v2.6 Pure Design Clock (drawClockPage)
      const wkSingleZh = ['日', '一', '二', '三', '四', '五', '六'][parsed.weekday] ?? '六';
      const wkSingleEn = ['S', 'M', 'T', 'W', 'T', 'F', 'S'][parsed.weekday] ?? 'S';
      const isWeekend = parsed.weekday === 0 || parsed.weekday === 6;
      const mmdd = `${String(parsed.month).padStart(2, '0')}/${String(parsed.day).padStart(2, '0')}`;
      const lunarShort = lunar.valid
        ? `${lunar.isLeap ? '農 閏' : '農 '}${lunar.month}/${lunar.day}`
        : '';

      const renderMinimalistDateRow = () => (
        <div className="flex items-center justify-center gap-3 mt-1">
          <span className="text-[25px] font-semibold font-mono leading-none">{mmdd}</span>
          <span
            className="w-9 h-9 rounded-[10px] flex items-center justify-center text-[22px] font-bold leading-none"
            style={
              isWeekend
                ? { backgroundColor: G3, color: G0 }
                : { backgroundColor: G0, color: G3, border: `2px solid ${G3}` }
            }
          >
            {isEn ? wkSingleEn : wkSingleZh}
          </span>
          {lunarShort && <span className="text-[24px] font-semibold leading-none">{lunarShort}</span>}
        </div>
      );

      const renderUnboxedForecast = (compactForecast?: boolean) => (
        <div
          className={`grid grid-cols-3 rounded-2xl px-2 ${compactForecast ? 'py-2 mt-1' : 'py-2.5'}`}
          style={cardBgStyle(displayMode, 'G1')}
        >
          {sim.forecast.map((slot) => (
            <div key={slot.labelZh} className="flex flex-col items-center gap-1.5">
              <span className="text-[18px] font-mono font-semibold">{slot.labelZh}</span>
              {slot.kind === 'sun' ? (
                <Sun size={compactForecast ? 34 : 40} strokeWidth={2} />
              ) : slot.kind === 'rain' ? (
                <CloudRain size={compactForecast ? 34 : 40} strokeWidth={2} />
              ) : (
                <Cloud size={compactForecast ? 34 : 40} strokeWidth={2} />
              )}
              <span className="text-[26px] font-bold font-mono leading-none">{slot.temp}°</span>
              {slot.pop >= 10 && (
                <span className="text-[16px] font-semibold font-mono flex items-center gap-1">
                  <Umbrella size={14} />
                  {slot.pop}%
                </span>
              )}
            </div>
          ))}
        </div>
      );

      if (photoWatchMode) {
        const hrAngle = ((parsed.hour % 12) + parsed.minute / 60) * 30;
        const minAngle = parsed.minute * 6;
        return (
          <div
            data-testid="sim-ota0-photo-watch"
            className="w-full h-full relative overflow-hidden flex flex-col justify-between p-4"
            style={{ backgroundColor: G0, color: G3 }}
          >
            {/* 4G E-Paper Taurus Artwork Background */}
            <img
              src="./logo.png"
              alt="Photo Watch Backdrop"
              className="absolute inset-0 w-full h-full object-contain p-8 opacity-20 pointer-events-none select-none"
              style={{ filter: 'grayscale(100%) contrast(1.25)' }}
            />
            <div className="relative z-10 flex items-center justify-between">
              <button
                type="button"
                onClick={() => setPhotoWatchMode(false)}
                className="px-3 py-1 rounded-full border-2 border-[#161817] text-[13px] font-extrabold cursor-pointer"
                style={{ backgroundColor: G0, color: G3 }}
              >
                {isEn ? '← Sky Clock' : '← 切回天象時鐘'}
              </button>
              <button
                type="button"
                onClick={() => dispatch({ type: 'TOGGLE_MENU', open: true })}
                className="w-10 h-10 rounded-xl border-2 border-[#161817] flex items-center justify-center font-black text-[20px] cursor-pointer"
                style={{ backgroundColor: G0, color: G3 }}
              >
                ≡
              </button>
            </div>

            <div className={`relative z-10 flex-1 flex ${isLand ? 'flex-row items-center justify-around gap-6' : 'flex-col items-center justify-center gap-5'}`}>
              {/* Circular 4G Analog Watch Dial + Sun/Moon Sub-Dial */}
              <svg width={isLand ? 240 : 260} height={isLand ? 240 : 260} viewBox="0 0 240 240">
                <circle cx="120" cy="120" r="110" fill={G0} fillOpacity="0.92" stroke={G3} strokeWidth="5" />
                <circle cx="120" cy="120" r="100" fill="none" stroke={G2} strokeWidth="1.5" />
                {Array.from({ length: 12 }).map((_, i) => {
                  const a = (i * 30 * Math.PI) / 180;
                  const r1 = i % 3 === 0 ? 82 : 88;
                  return (
                    <line
                      key={i}
                      x1={120 + Math.sin(a) * r1}
                      y1={120 - Math.cos(a) * r1}
                      x2={120 + Math.sin(a) * 96}
                      y2={120 - Math.cos(a) * 96}
                      stroke={G3}
                      strokeWidth={i % 3 === 0 ? 4 : 2}
                    />
                  );
                })}
                {/* Sub-dial Sun/Moon */}
                <circle cx="120" cy="162" r="22" fill={G1} stroke={G3} strokeWidth="2" />
                <circle cx="120" cy="162" r="8" fill={G3} />
                {/* Hour & Minute hands */}
                <line x1="120" y1="120" x2={120 + Math.sin((hrAngle * Math.PI) / 180) * 54} y2={120 - Math.cos((hrAngle * Math.PI) / 180) * 54} stroke={G3} strokeWidth="7" strokeLinecap="round" />
                <line x1="120" y1="120" x2={120 + Math.sin((minAngle * Math.PI) / 180) * 78} y2={120 - Math.cos((minAngle * Math.PI) / 180) * 78} stroke={G3} strokeWidth="4.5" strokeLinecap="round" />
                <circle cx="120" cy="120" r="6" fill={G3} />
              </svg>

              {/* White-Halo Digital Time & Date Card */}
              <div
                className="rounded-2xl px-6 py-4 text-center"
                style={{ backgroundColor: G0, border: `3px solid ${G3}`, boxShadow: `0 0 0 3px ${G0}` }}
              >
                <div className="text-[54px] font-black font-mono leading-none tracking-tight">
                  {String(parsed.hour).padStart(2, '0')}:{String(parsed.minute).padStart(2, '0')}
                </div>
                <div className="text-[17px] font-bold font-mono mt-2">
                  {mmdd} · {isEn ? wkSingleEn : `週${wkSingleZh}`} {lunarShort}
                </div>
                <div className="text-[14px] font-bold opacity-80 mt-1">
                  {sim.indoorTemp.toFixed(1)}°C · {sim.indoorHum}% · {isEn ? 'Photo Watch 4G' : '4 灰階相框腕錶'}
                </div>
              </div>
            </div>

            {/* Bottom Page Capsule */}
            <div className="relative z-10 flex items-center justify-center gap-2.5 pt-1">
              {[0, 1, 2, 3].map((pIdx) => (
                <button
                  key={pIdx}
                  type="button"
                  onClick={() => dispatch({ type: 'SET_OTA0_PAGE', page: pIdx })}
                  className="h-2.5 rounded-full cursor-pointer border border-[#161817]"
                  style={{ width: sim.ota0Page === pIdx ? '26px' : '10px', backgroundColor: sim.ota0Page === pIdx ? G3 : G0 }}
                />
              ))}
            </div>
          </div>
        );
      }

      return (
        <div
          data-testid="sim-ota0-clock"
          className="w-full h-full flex flex-col justify-between px-5 py-4"
          style={{ color: G3 }}
        >
          {/* Exact v2.6 Minimalist Header: Pure battery shell (no % text in 21..100%) + Memo + Menu */}
          <div className="flex items-center justify-between">
            <MinimalBatterySvg pct={sim.batteryPct} charging={sim.charging} usb={sim.usbPower} />
            <div className="flex items-center gap-2">
              <button
                type="button"
                data-testid="sim-open-memo-btn"
                onClick={() => dispatch({ type: 'TOGGLE_CLOCK_VIEW' })}
                className="h-9 px-2.5 rounded-lg text-[14px] font-bold hover:opacity-75 cursor-pointer"
                style={{ color: G3 }}
              >
                {tr.titleMemo}
              </button>
              {renderMenuButton()}
            </div>
          </div>

          {isLand ? (
            <div className="flex-1 flex flex-col justify-between py-1">
              {/* Landscape Time-First Hero Top (~55%) */}
              <div className="grid grid-cols-[260px_1fr] items-center gap-2">
                <SkyArchSvg
                  isDay={astro.isDay}
                  arcPos={astro.arcPos}
                  moonPhaseIdx={astro.moonPhaseIdx}
                  sunriseMin={astro.sunriseMin}
                  sunsetMin={astro.sunsetMin}
                  displayMode={displayMode}
                  compact
                />
                <div className="flex flex-col items-center">
                  <div className="text-[124px] font-black font-mono leading-[0.88] tracking-tighter">
                    {parsed.hhmm}
                  </div>
                  {renderMinimalistDateRow()}
                </div>
              </div>
              {/* Landscape Aligned Bottom Companion (~45%): Frameless Nordic House + Unboxed Forecast */}
              <div className="grid grid-cols-2 items-end gap-4">
                <NordicHouseWeatherSvg
                  indoorTemp={sim.indoorTemp}
                  indoorHum={sim.indoorHum}
                  outdoorMin={sim.outdoorMin}
                  outdoorMax={sim.outdoorMax}
                  outdoorPop={sim.outdoorPop}
                />
                {renderUnboxedForecast(true)}
              </div>
            </div>
          ) : (
            <div className="flex-1 flex flex-col justify-evenly">
              {/* Portrait Band 1: Sky Arch + Giant 144px Clock + Minimalist Date Row */}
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
                  className="text-[138px] font-black font-mono leading-[0.9] tracking-tighter mt-1"
                >
                  {parsed.hhmm}
                </div>
                {renderMinimalistDateRow()}
              </div>

              {/* Portrait Band 2: Frameless Nordic House Indoor vs Outdoor */}
              <NordicHouseWeatherSvg
                indoorTemp={sim.indoorTemp}
                indoorHum={sim.indoorHum}
                outdoorMin={sim.outdoorMin}
                outdoorMax={sim.outdoorMax}
                outdoorPop={sim.outdoorPop}
              />

              {/* Portrait Band 3: Unboxed 3-Slot Forecast Strip */}
              {renderUnboxedForecast(false)}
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
    const stockGroup = STOCK_PAGES_DEFAULT[sim.ota0Page - 1] ?? STOCK_PAGES_DEFAULT[0];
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
            const isDown = st.change.startsWith('-') && !st.change.startsWith('--');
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
                    className="min-w-[148px] h-[36px] px-2.5 rounded-lg flex items-center justify-center text-[14.5px] font-black font-mono border-2 border-[#161817]"
                    style={isUp ? { backgroundColor: G3, color: G0 } : { backgroundColor: G0, color: G3 }}
                  >
                    {isUp ? `▲ ${st.change}` : (isDown ? `▼ ${st.change}` : st.change)}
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

    // Page 0: AI Voice Assistant (Exact v2.6 ota_1_voice.yaml layout)
    if (sim.ota1Page === 0) {
      const voiceExamples = isEn
        ? ['What is the weather tomorrow?', 'Turn on the living room light', 'Set a 10 minute timer']
        : ['「請問明天會下雨嗎？」', '「幫我打開客廳檯燈」', '「設定 10 分鐘計時器」'];
      return (
        <div data-testid="sim-ota1-voice" className="w-full h-full flex flex-col justify-between p-5 gap-3" style={{ color: G3 }}>
          {/* Portrait/Landscape Top Clock + Date + Menu */}
          <div className="flex items-start justify-between border-b border-[#161817] pb-2.5">
            <div>
              <div className="text-[52px] font-black font-mono leading-[0.9]">{parsed.hhmm}</div>
              <div className="text-[16px] font-mono font-bold mt-1">
                {parsed.year}-{String(parsed.month).padStart(2, '0')}-{String(parsed.day).padStart(2, '0')}
              </div>
            </div>
            {renderMenuButton()}
          </div>

          <div className="flex-1 flex flex-col justify-between gap-2.5">
            {/* Dithered Status Pill */}
            <div
              className="rounded-[10px] border border-[#161817] px-3.5 py-2 text-[16px] font-bold text-center truncate"
              style={sim.voiceStatus === 'listening' ? { backgroundColor: G3, color: G0 } : cardBgStyle(displayMode, 'G1')}
            >
              {sim.voiceStatus === 'listening'
                ? tr.voiceListening
                : sim.voiceStatus === 'done'
                  ? tr.voiceReplyDone
                  : tr.voiceIdleHint}
            </div>

            {/* Active Q&A or Clickable Example Chips */}
            {sim.voiceLastReply ? (
              <div className="flex-1 flex flex-col gap-2.5">
                <div
                  className="rounded-[10px] border border-[#161817] px-3.5 py-2.5 text-[18px] font-bold"
                  style={cardBgStyle(displayMode, 'G1')}
                >
                  {sim.voiceLastQuestion}
                </div>
                <div
                  data-testid="sim-voice-reply"
                  className="flex-1 text-[21px] font-bold leading-snug px-1"
                >
                  {sim.voiceLastReply}
                </div>
                <div className="grid grid-cols-1 gap-1.5">
                  {voiceExamples.slice(0, isLand ? 1 : 2).map((ex) => (
                    <button
                      key={ex}
                      type="button"
                      onClick={() => dispatch({ type: 'VOICE_SEND_COMMAND', text: ex.replace(/[「」]/g, '') })}
                      className="h-11 rounded-[10px] border border-[#161817] text-[15px] font-bold cursor-pointer"
                      style={cardBgStyle(displayMode, 'G1')}
                    >
                      {ex}
                    </button>
                  ))}
                </div>
              </div>
            ) : (
              <div className="flex-1 flex flex-col gap-2.5 pt-1">
                <div className="text-[16px] font-bold">
                  {isEn ? 'Try asking:' : '試著點擊範例或按下方按鈕開始對話：'}
                </div>
                {voiceExamples.map((ex) => (
                  <button
                    key={ex}
                    type="button"
                    onClick={() => dispatch({ type: 'VOICE_SEND_COMMAND', text: ex.replace(/[「」]/g, '') })}
                    className="h-14 rounded-xl border border-[#161817] text-[18px] font-bold cursor-pointer"
                    style={cardBgStyle(displayMode, 'G1')}
                  >
                    {ex}
                  </button>
                ))}
              </div>
            )}

            {/* Text-Only Reply Toggle Row */}
            <button
              type="button"
              onClick={() => dispatch({ type: 'UPDATE_NVS', patch: { textOnlyReply: !sim.nvs.textOnlyReply } })}
              className="h-12 rounded-xl border border-[#161817] px-4 flex items-center justify-between cursor-pointer"
              style={cardBgStyle(displayMode, 'G1')}
            >
              <span className="text-[16px] font-bold">
                {isEn ? 'Text-Only Reply (Mute TTS)' : '僅文字回覆 (關閉語音朗讀)'}
              </span>
              <span
                className="w-[48px] h-[24px] rounded-full border-2 border-[#161817] p-0.5 flex items-center"
                style={{ backgroundColor: sim.nvs.textOnlyReply ? G3 : G0 }}
              >
                <span
                  className="w-4 h-4 rounded-full block transition-all"
                  style={{
                    backgroundColor: sim.nvs.textOnlyReply ? G0 : G3,
                    marginLeft: sim.nvs.textOnlyReply ? 'auto' : '0px',
                  }}
                />
              </span>
            </button>

            {/* Primary Black Voice Action Button */}
            <button
              type="button"
              data-testid="sim-voice-ptt-btn"
              onClick={() => dispatch({ type: 'VOICE_START_OR_STOP' })}
              className="w-full h-[68px] rounded-xl text-[20px] font-black flex items-center justify-center gap-2.5 cursor-pointer"
              style={{ backgroundColor: G3, color: G0 }}
            >
              <Mic size={22} />
              <span>{sim.voiceStatus === 'listening' ? tr.voiceStopBtn : tr.voiceStartBtn}</span>
            </button>

            {/* Unified Bottom Nav Bar (exact v2.6 ota_1_voice.yaml) */}
            <div className="grid grid-cols-2 border-t border-[#161817] pt-2 text-[16px] font-bold divide-x divide-[#161817]">
              <button
                type="button"
                data-testid="sim-ota1-tab-2"
                onClick={() => dispatch({ type: 'SET_OTA1_PAGE', page: 2 })}
                className="py-1 text-center cursor-pointer"
              >
                {isEn ? '← Device Status' : '← 設備狀態'}
              </button>
              <button
                type="button"
                data-testid="sim-ota1-tab-1"
                onClick={() => dispatch({ type: 'SET_OTA1_PAGE', page: 1 })}
                className="py-1 text-center cursor-pointer"
              >
                {isEn ? 'Home Control →' : '家電控制 →'}
              </button>
            </div>
          </div>
        </div>
      );
    }

    // Page 1 Layer 1: Exact v2.6 Paginated 2x2 HA Smart Home Cards (with Left Black Accent Bar for ON)
    if (sim.ota1Page === 1) {
      const slotOffset = sim.haHomePageIdx * 4;
      const visibleDevices = sim.haDevices.slice(slotOffset, slotOffset + 4);
      return (
        <div data-testid="sim-ota1-ha-l1" className="w-full h-full flex flex-col justify-between p-4 gap-3" style={{ color: G3 }}>
          {/* Header: Title + [第 1/2 頁] Pagination Pill + Menu */}
          <div className="flex items-center justify-between border-b border-[#161817] pb-2.5">
            <span className="text-[26px] font-black">{tr.titleSmartHome}</span>
            <div className="flex items-center gap-2">
              <button
                type="button"
                data-testid="sim-ha-page-toggle"
                onClick={() => dispatch({ type: 'HA_SET_PAGE', page: sim.haHomePageIdx === 0 ? 1 : 0 })}
                className="h-9 px-3 rounded-[10px] border border-[#161817] text-[15px] font-bold cursor-pointer"
                style={cardBgStyle(displayMode, 'G1')}
              >
                {isEn ? `P ${sim.haHomePageIdx + 1}/2 ▶` : `第 ${sim.haHomePageIdx + 1}/2 頁`}
              </button>
              {renderMenuButton()}
            </div>
          </div>

          {/* 2x2 Tactile Cards (Page 1: 4 Lights, Page 2: Circ. Fan & Speaker) */}
          <div className="flex-1 grid grid-cols-2 grid-rows-2 gap-3.5">
            {visibleDevices.map((dev) => {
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
                  className="rounded-[14px] p-4 flex flex-col justify-between relative overflow-hidden"
                  style={
                    active
                      ? { backgroundColor: G0, color: G3, border: `3px solid ${G3}` }
                      : { ...cardBgStyle(displayMode, 'G1'), color: G3, border: `1px solid ${G3}` }
                  }
                >
                  {/* Exact v2.6 Left Solid Black Accent Bar when ON */}
                  {active && (
                    <div
                      className="absolute left-1.5 top-3.5 bottom-3.5 w-2 rounded-full pointer-events-none"
                      style={{ backgroundColor: G3 }}
                    />
                  )}

                  <div className="flex items-start justify-between pl-2.5">
                    <button
                      type="button"
                      onClick={() => dispatch({ type: 'HA_TOGGLE_DEVICE', idx: dev.idx })}
                      className="flex items-center gap-2 cursor-pointer"
                    >
                      {dev.kind === 'light' ? (
                        <Lightbulb size={26} strokeWidth={2.2} />
                      ) : dev.kind === 'fan' ? (
                        <Fan size={26} strokeWidth={2.2} />
                      ) : (
                        <Speaker size={26} strokeWidth={2.2} />
                      )}
                      {dev.kind === 'speaker' && (active ? <Play size={16} /> : <Pause size={16} />)}
                    </button>
                    <button
                      type="button"
                      data-testid={`sim-ha-detail-btn-${dev.idx}`}
                      aria-label={`細調 ${dev.nameZh}`}
                      onClick={() => dispatch({ type: 'HA_OPEN_DETAIL', idx: dev.idx })}
                      className="w-10 h-10 rounded-lg border border-[#161817]/60 flex items-center justify-center cursor-pointer"
                      style={{ backgroundColor: G0, color: G3 }}
                    >
                      <Sliders size={18} />
                    </button>
                  </div>

                  <button
                    type="button"
                    data-testid={`sim-ha-toggle-${dev.idx}`}
                    onClick={() => dispatch({ type: 'HA_TOGGLE_DEVICE', idx: dev.idx })}
                    className="text-left pl-2.5 mt-auto cursor-pointer"
                  >
                    <div className="text-[25px] font-black leading-tight">
                      {isEn ? dev.nameEn : dev.nameZh}
                    </div>
                    <div className="text-[14px] font-mono font-semibold opacity-80 mt-1.5">{subMetric}</div>
                    <div className="text-[18px] font-black mt-3">{active ? tr.haOn : tr.haOff}</div>
                  </button>
                </div>
              );
            })}
          </div>

          {/* Unified Bottom Nav Bar (exact v2.6 ota_1_voice.yaml) */}
          <div className="grid grid-cols-2 border-t border-[#161817] pt-2 text-[16px] font-bold divide-x divide-[#161817]">
            <button
              type="button"
              data-testid="sim-ota1-tab-0"
              onClick={() => dispatch({ type: 'SET_OTA1_PAGE', page: 0 })}
              className="py-1 text-center cursor-pointer"
            >
              {isEn ? '← Voice Chat' : '← 語音對話'}
            </button>
            <button
              type="button"
              data-testid="sim-ota1-tab-2"
              onClick={() => dispatch({ type: 'SET_OTA1_PAGE', page: 2 })}
              className="py-1 text-center cursor-pointer"
            >
              {isEn ? 'Device Status →' : '設備狀態 →'}
            </button>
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
              onClick={() => setPhotoWatchMode(true)}
              title="切換 4 灰階相框腕錶預覽 (v2.9)"
              className="px-2.5 h-9 rounded-lg border-2 border-[#161817] text-[12px] font-extrabold cursor-pointer"
              style={cardBgStyle(displayMode, 'G1')}
            >
              {isEn ? '⌚ Watch' : '⌚ 相框腕錶'}
            </button>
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
      {sim.slot === 'ota_3' && renderOta3()}
      {renderMenuOverlay()}
    </div>
  );
};
