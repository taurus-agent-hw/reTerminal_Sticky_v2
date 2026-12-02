import React, { useEffect, useRef, useState } from 'react';
import {
  BatteryMedium,
  BookOpen,
  CheckSquare,
  ChevronRight,
  Clock,
  Cloud,
  CloudRain,
  Droplets,
  Fan,
  Folder,
  Image as ImageIcon,
  Lightbulb,
  Menu,
  Mic,
  Moon,
  MoreHorizontal,
  Pin,
  Power,
  Radio,
  RefreshCw,
  Settings,
  SlidersHorizontal,
  Sparkles,
  StickyNote,
  Sun,
  Thermometer,
  Umbrella,
  Usb,
  Volume2,
  Wifi,
} from 'lucide-react';
import {
  BackgroundTone,
  DisplayMode,
  DitherPattern,
  EInkIconName,
  EPD_PALETTE,
  GrayTone,
  Widget,
} from '../types/studio';
import { applyEInkQuantization } from '../utils/imageProcessor';

export function renderEInkIcon(
  icon: EInkIconName | undefined,
  size: number,
  color: string,
  strokeWidth = 2.1
): React.ReactNode {
  const props = { size, color, strokeWidth };
  switch (icon) {
    case 'battery':
      return <BatteryMedium {...props} />;
    case 'wifi':
      return <Wifi {...props} />;
    case 'usb':
      return <Usb {...props} />;
    case 'settings':
      return <Settings {...props} />;
    case 'pin':
      return <Pin {...props} />;
    case 'power':
      return <Power {...props} />;
    case 'radio':
      return <Radio {...props} />;
    case 'more_horizontal':
      return <MoreHorizontal {...props} />;
    case 'lightbulb':
      return <Lightbulb {...props} />;
    case 'fan':
      return <Fan {...props} />;
    case 'thermometer':
      return <Thermometer {...props} />;
    case 'droplets':
      return <Droplets {...props} />;
    case 'speaker':
      return <Volume2 {...props} />;
    case 'mic':
      return <Mic {...props} />;
    case 'sliders':
      return <SlidersHorizontal {...props} />;
    case 'sun':
      return <Sun {...props} />;
    case 'cloud':
      return <Cloud {...props} />;
    case 'cloud_rain':
      return <CloudRain {...props} />;
    case 'moon':
      return <Moon {...props} />;
    case 'clock':
      return <Clock {...props} />;
    case 'book':
      return <BookOpen {...props} />;
    case 'note':
      return <StickyNote {...props} />;
    case 'folder':
      return <Folder {...props} />;
    case 'check_square':
      return <CheckSquare {...props} />;
    case 'sparkles':
      return <Sparkles {...props} />;
    case 'chevron_right':
      return <ChevronRight {...props} />;
    case 'hamburger':
      return <Menu {...props} />;
    case 'umbrella':
      return <Umbrella {...props} />;
    case 'refresh_cw':
      return <RefreshCw {...props} />;
    case 'battery_minimal':
      return (
        <svg width={size} height={Math.round(size * 0.5)} viewBox="0 0 36 18" fill="none">
          <rect x="1" y="2" width="29" height="14" stroke={color} strokeWidth="2" />
          <rect x="30" y="6" width="3.5" height="6" fill={color} />
          <rect x="4" y="5" width="20" height="8" fill={color} />
        </svg>
      );
    case 'sky_arch':
      return (
        <svg width="100%" height="100%" viewBox="0 0 288 152" preserveAspectRatio="xMidYMid meet">
          {/* Zenith tick */}
          <line x1="144" y1="2" x2="144" y2="8" stroke={color} strokeWidth="2" />
          {/* Double horology arch bezel */}
          <path d="M 12 140 A 132 132 0 0 1 276 140" fill="none" stroke={color} strokeWidth="2.4" />
          <path d="M 16 140 A 128 128 0 0 1 272 140" fill="none" stroke={color} strokeWidth="1" />
          {/* 45° cardinal ticks */}
          {[0, 45, 90, 135, 180].map((deg) => {
            const rad = (deg * Math.PI) / 180;
            const x0 = 144 - Math.cos(rad) * 121;
            const y0 = 140 - Math.sin(rad) * 121;
            const x1 = 144 - Math.cos(rad) * 128;
            const y1 = 140 - Math.sin(rad) * 128;
            return <line key={deg} x1={x0} y1={y0} x2={x1} y2={y1} stroke={color} strokeWidth="2" />;
          })}
          {/* Crisp 2px horizon baseline */}
          <line x1="2" y1="140" x2="286" y2="140" stroke={color} strokeWidth="2" />
          {/* Concentric sharp Sun orb + 8 rays */}
          <g transform="translate(106, 62)">
            <circle cx="0" cy="0" r="14" fill={color} />
            <circle cx="0" cy="0" r="10.5" fill={EPD_PALETTE.G0} />
            <circle cx="0" cy="0" r="7.5" fill={color} />
            {[0, 45, 90, 135, 180, 225, 270, 315].map((d) => {
              const r = (d * Math.PI) / 180;
              return (
                <line
                  key={d}
                  x1={Math.cos(r) * 18}
                  y1={Math.sin(r) * 18}
                  x2={Math.cos(r) * 23}
                  y2={Math.sin(r) * 23}
                  stroke={color}
                  strokeWidth="2"
                />
              );
            })}
          </g>
          {/* Lower-right bold carved cloud */}
          <g transform="translate(184, 114)">
            <circle cx="-13" cy="2" r="12.5" fill={color} />
            <circle cx="-2" cy="-5" r="16.5" fill={color} />
            <circle cx="13" cy="3" r="12.5" fill={color} />
            <rect x="-13" y="-2" width="26" height="17" fill={color} />
            <circle cx="-13" cy="2" r="9.5" fill={EPD_PALETTE.G0} />
            <circle cx="-2" cy="-5" r="13.5" fill={EPD_PALETTE.G0} />
            <circle cx="13" cy="3" r="9.5" fill={EPD_PALETTE.G0} />
            <rect x="-13" y="0" width="26" height="12.5" fill={EPD_PALETTE.G0} />
          </g>
        </svg>
      );
    case 'nordic_house':
      return (
        <svg width="100%" height="100%" viewBox="0 0 220 156" preserveAspectRatio="none">
          <defs>
            <pattern id="nordicGableDither" width="4" height="4" patternUnits="userSpaceOnUse">
              <rect width="1" height="1" fill={color} />
            </pattern>
          </defs>
          {/* 12.5% dithered upper gable triangle only; pure white wall interior */}
          <polygon points="110,4 12,50 208,50" fill="url(#nordicGableDither)" />
          <line x1="2" y1="50" x2="110" y2="2" stroke={color} strokeWidth="3.2" strokeLinecap="round" />
          <line x1="110" y1="2" x2="218" y2="50" stroke={color} strokeWidth="3.2" strokeLinecap="round" />
          <line x1="12" y1="46" x2="12" y2="154" stroke={color} strokeWidth="3" />
          <line x1="208" y1="46" x2="208" y2="154" stroke={color} strokeWidth="3" />
        </svg>
      );
    case 'pine_tree':
      return (
        <svg width="100%" height="100%" viewBox="0 0 28 34" preserveAspectRatio="xMidYMax meet">
          <line x1="14" y1="22" x2="14" y2="34" stroke={color} strokeWidth="3" />
          <polygon points="14,2 3,22 25,22" fill="none" stroke={color} strokeWidth="2.2" strokeLinejoin="round" />
        </svg>
      );
    case 'qr_ap': {
      const n = 21;
      const cell = 6;
      const cells: React.ReactElement[] = [];
      for (let r = 0; r < n; r++) {
        for (let c = 0; c < n; c++) {
          const inTL = r < 7 && c < 7;
          const inTR = r < 7 && c >= n - 7;
          const inBL = r >= n - 7 && c < 7;
          let dark = false;
          if (inTL || inTR || inBL) {
            const lr = inBL ? r - (n - 7) : r;
            const lc = inTR ? c - (n - 7) : c;
            dark = lr === 0 || lr === 6 || lc === 0 || lc === 6 || (lr >= 2 && lr <= 4 && lc >= 2 && lc <= 4);
          } else {
            dark = ((r * 17 + c * 31 + r * c) % 3) === 0;
          }
          if (dark) {
            cells.push(<rect key={`${r}-${c}`} x={c * cell} y={r * cell} width={cell} height={cell} fill={color} />);
          }
        }
      }
      return (
        <svg width="100%" height="100%" viewBox={`0 0 ${n * cell} ${n * cell}`} preserveAspectRatio="xMidYMid meet">
          <rect width={n * cell} height={n * cell} fill={EPD_PALETTE.G0} />
          {cells}
        </svg>
      );
    }
    default:
      return <Sparkles {...props} />;
  }
}

export function isTextEditableWidget(type: Widget['type']): boolean {
  return (
    type === 'text' ||
    type === 'hero_number' ||
    type === 'button' ||
    type === 'pill_badge' ||
    type === 'reader_text'
  );
}

/**
 * Resolves BackgroundTone into either solid 4G gray or authentic 1-bit Bayer dither classes.
 * Switching displayMode between 4g_grayscale and 1bit_dither updates every G1/G2 surface immediately!
 */
export function resolveBgPresentation(
  bg: BackgroundTone,
  displayMode: DisplayMode,
  ditherPattern: DitherPattern
): { className: string; backgroundColor?: string } {
  if (bg === 'transparent') return { className: '' };
  if (bg === 'dither_12_5') return { className: 'epd-dither-12-5' };
  if (bg === 'dither_25') return { className: 'epd-dither-25' };

  if (displayMode === '1bit_dither') {
    if (bg === 'G1') {
      return {
        className: ditherPattern === 'bayer_25' ? 'epd-dither-25' : 'epd-dither-12-5',
      };
    }
    if (bg === 'G2') {
      return {
        className: ditherPattern === 'bayer_12_5' ? 'epd-dither-25' : 'epd-dither-50',
      };
    }
    return { className: '', backgroundColor: EPD_PALETTE[bg] };
  }

  return { className: '', backgroundColor: EPD_PALETTE[bg] };
}

export function resolveFgColor(fg: GrayTone, displayMode: DisplayMode): string {
  if (displayMode === '1bit_dither') {
    if (fg === 'G0' || fg === 'G1') return EPD_PALETTE.G0;
    return EPD_PALETTE.G3;
  }
  return EPD_PALETTE[fg];
}

export function resolveBorderColor(
  borderColor: GrayTone | 'transparent',
  displayMode: DisplayMode
): string {
  if (borderColor === 'transparent') return 'transparent';
  if (displayMode === '1bit_dither') {
    return borderColor === 'G0' ? EPD_PALETTE.G0 : EPD_PALETTE.G3;
  }
  return EPD_PALETTE[borderColor];
}

const LiveEInkImageCanvas: React.FC<{
  widget: Widget;
  displayMode: DisplayMode;
  ditherPattern: DitherPattern;
}> = ({ widget, displayMode, ditherPattern }) => {
  const canvasRef = useRef<HTMLCanvasElement>(null);
  const imgData = widget.binding.image;

  useEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas || !imgData?.src) return;
    let cancelled = false;
    const img = new Image();
    img.onload = () => {
      if (cancelled) return;
      const cw = Math.max(16, Math.round(widget.w));
      const ch = Math.max(16, Math.round(widget.h));
      canvas.width = cw;
      canvas.height = ch;
      const ctx = canvas.getContext('2d');
      if (!ctx) return;
      ctx.clearRect(0, 0, cw, ch);
      ctx.drawImage(img, 0, 0, cw, ch);
      const pixels = ctx.getImageData(0, 0, cw, ch);
      applyEInkQuantization(pixels, displayMode, ditherPattern, {
        threshold: imgData.threshold,
        contrast: imgData.contrast,
        invert: imgData.invert,
        ditherMode: imgData.ditherMode,
      });
      ctx.putImageData(pixels, 0, 0);
    };
    img.src = imgData.src;
    return () => {
      cancelled = true;
    };
  }, [
    imgData?.src,
    imgData?.threshold,
    imgData?.contrast,
    imgData?.invert,
    imgData?.ditherMode,
    widget.w,
    widget.h,
    displayMode,
    ditherPattern,
  ]);

  if (!imgData?.src) {
    return (
      <div className="w-full h-full flex flex-col items-center justify-center gap-1 border border-dashed border-slate-500 text-slate-600">
        <ImageIcon size={24} />
        <span className="text-xs font-bold">點擊右側匯入圖片</span>
      </div>
    );
  }

  return (
    <canvas
      ref={canvasRef}
      className="w-full h-full block"
      style={{ imageRendering: displayMode === '1bit_dither' ? 'pixelated' : 'auto' }}
    />
  );
};

interface WidgetRendererProps {
  widget: Widget;
  displayMode: DisplayMode;
  ditherPattern: DitherPattern;
  isEditing?: boolean;
  onCommitText?: (nextText: string) => void;
  onCancelEdit?: () => void;
}

export const WidgetRenderer: React.FC<WidgetRendererProps> = ({
  widget,
  displayMode,
  ditherPattern,
  isEditing = false,
  onCommitText,
  onCancelEdit,
}) => {
  const { style, binding } = widget;
  const [draftText, setDraftText] = useState<string>(binding.label);
  const inputRef = useRef<HTMLInputElement | HTMLTextAreaElement>(null);

  useEffect(() => {
    if (isEditing) {
      setDraftText(binding.label);
      window.setTimeout(() => {
        inputRef.current?.focus();
        inputRef.current?.select();
      }, 0);
    }
  }, [isEditing, binding.label]);

  const bgPres = resolveBgPresentation(style.bg, displayMode, ditherPattern);
  const fgColor = resolveFgColor(style.fg, displayMode);
  const borderColor = resolveBorderColor(style.border_color, displayMode);
  const isMono = Boolean(style.font_mono);
  const textAlign = style.text_align ?? 'left';
  const justifyClass =
    textAlign === 'center' ? 'justify-center' : textAlign === 'right' ? 'justify-end' : 'justify-start';

  const baseContainerStyle: React.CSSProperties = {
    width: '100%',
    height: '100%',
    backgroundColor: bgPres.backgroundColor,
    color: fgColor,
    border:
      style.border_width > 0 && style.border_color !== 'transparent'
        ? `${style.border_width}px ${style.border_dashed ? 'dashed' : 'solid'} ${borderColor}`
        : 'none',
    borderRadius: widget.type === 'ellipse' ? '9999px' : `${style.radius}px`,
    boxShadow: style.shadow_hard ? `3px 3px 0px ${EPD_PALETTE.G3}` : undefined,
    fontSize: `${style.font_size}px`,
    fontWeight: style.font_weight,
    textAlign,
    boxSizing: 'border-box',
  };

  // Inline double-click text editor directly on canvas
  if (isEditing && isTextEditableWidget(widget.type)) {
    const isMultiLine = widget.type === 'reader_text';
    const commit = () => onCommitText?.(draftText);
    const onKeyDown = (e: React.KeyboardEvent) => {
      e.stopPropagation();
      if (e.key === 'Escape') {
        e.preventDefault();
        onCancelEdit?.();
      } else if (e.key === 'Enter' && (!isMultiLine || e.ctrlKey || e.metaKey)) {
        e.preventDefault();
        commit();
      }
    };

    return (
      <div
        className={`w-full h-full flex items-center ${bgPres.className} ${isMono ? 'font-mono-tabular' : ''}`}
        style={{
          ...baseContainerStyle,
          outline: '2px solid #2563eb',
          outlineOffset: '1px',
          backgroundColor:
            bgPres.backgroundColor && bgPres.backgroundColor !== 'transparent'
              ? bgPres.backgroundColor
              : 'rgba(236, 238, 237, 0.94)',
        }}
        onPointerDown={(e) => e.stopPropagation()}
      >
        {isMultiLine ? (
          <textarea
            ref={inputRef as React.RefObject<HTMLTextAreaElement>}
            data-testid="inline-text-editor"
            value={draftText}
            onChange={(e) => setDraftText(e.target.value)}
            onBlur={commit}
            onKeyDown={onKeyDown}
            className="w-full h-full bg-transparent outline-none resize-none p-2"
            style={{
              color: fgColor,
              fontSize: `${style.font_size}px`,
              fontWeight: style.font_weight,
              lineHeight: binding.readerText?.lineHeight ?? 1.65,
            }}
          />
        ) : (
          <input
            ref={inputRef as React.RefObject<HTMLInputElement>}
            data-testid="inline-text-editor"
            type="text"
            value={draftText}
            onChange={(e) => setDraftText(e.target.value)}
            onBlur={commit}
            onKeyDown={onKeyDown}
            className="w-full h-full bg-transparent outline-none px-1.5"
            style={{
              color: fgColor,
              fontSize: `${style.font_size}px`,
              fontWeight: style.font_weight,
              textAlign,
            }}
          />
        )}
      </div>
    );
  }

  switch (widget.type) {
    case 'rect':
    case 'ellipse':
      return <div className={`w-full h-full ${bgPres.className}`} style={baseContainerStyle} />;

    case 'line': {
      const lineBg = resolveBgPresentation(
        style.bg === 'transparent' ? style.fg : style.bg,
        displayMode,
        ditherPattern
      );
      return (
        <div className="w-full h-full flex items-center justify-center">
          <div
            className={`w-full h-full ${lineBg.className}`}
            style={{
              backgroundColor: lineBg.backgroundColor,
              borderRadius: `${style.radius}px`,
            }}
          />
        </div>
      );
    }

    case 'text':
      return (
        <div
          className={`w-full h-full flex items-center ${justifyClass} overflow-hidden px-1 leading-tight ${bgPres.className} ${isMono ? 'font-mono-tabular' : ''}`}
          style={baseContainerStyle}
        >
          <span className="w-full whitespace-pre-wrap break-words">{binding.label}</span>
        </div>
      );

    case 'hero_number':
      return (
        <div
          className={`w-full h-full flex items-center ${justifyClass} overflow-hidden leading-none tracking-tight ${bgPres.className} font-mono-tabular`}
          style={baseContainerStyle}
        >
          <span className="w-full">{binding.label}</span>
        </div>
      );

    case 'button':
      return (
        <div
          className={`w-full h-full flex items-center ${justifyClass} px-3 overflow-hidden ${bgPres.className} ${isMono ? 'font-mono-tabular' : ''}`}
          style={baseContainerStyle}
        >
          <span className="truncate">{binding.label}</span>
        </div>
      );

    case 'pill_badge':
      return (
        <div
          className={`w-full h-full flex items-center ${justifyClass} px-2 overflow-hidden ${bgPres.className} ${isMono ? 'font-mono-tabular' : ''}`}
          style={baseContainerStyle}
        >
          <span className="truncate">{binding.label}</span>
        </div>
      );

    case 'progress_bar': {
      const pct = Math.max(0, Math.min(100, binding.progress ?? 50));
      const fillColor = resolveFgColor(style.fg, displayMode);
      return (
        <div
          className={`w-full h-full relative overflow-hidden ${bgPres.className}`}
          style={baseContainerStyle}
        >
          <div
            className="h-full transition-[width] duration-150"
            style={{
              width: `${pct}%`,
              backgroundColor: fillColor,
            }}
          />
          {binding.label && widget.h >= 22 && (
            <span
              className="absolute inset-0 flex items-center justify-end pr-2 text-xs font-mono-tabular font-extrabold pointer-events-none"
              style={{
                color: pct > 72 ? EPD_PALETTE.G0 : EPD_PALETTE.G3,
              }}
            >
              {binding.label}
            </span>
          )}
        </div>
      );
    }

    case 'toggle_switch': {
      const checked = Boolean(binding.checked);
      const knobSize = Math.max(16, widget.h - 12);
      const trackBg = checked
        ? { className: '', backgroundColor: EPD_PALETTE.G3 }
        : resolveBgPresentation(style.bg === 'G3' ? 'G0' : style.bg, displayMode, ditherPattern);
      const knobColor = checked ? EPD_PALETTE.G0 : EPD_PALETTE.G3;
      return (
        <div
          className={`w-full h-full relative flex items-center px-1.5 ${trackBg.className}`}
          style={{
            ...baseContainerStyle,
            backgroundColor: trackBg.backgroundColor,
            borderRadius: `${Math.round(widget.h / 2)}px`,
          }}
        >
          <div
            className="rounded-full transition-all duration-150"
            style={{
              width: `${knobSize}px`,
              height: `${knobSize}px`,
              backgroundColor: knobColor,
              marginLeft: checked ? 'auto' : '0px',
            }}
          />
        </div>
      );
    }

    case 'icon': {
      const isFullFrameArt =
        binding.icon === 'sky_arch' ||
        binding.icon === 'nordic_house' ||
        binding.icon === 'pine_tree' ||
        binding.icon === 'qr_ap';
      const iconSize = Math.max(14, Math.min(widget.w, widget.h) - (style.border_width > 0 ? 12 : 4));
      return (
        <div
          className={`w-full h-full flex items-center justify-center ${bgPres.className}`}
          style={baseContainerStyle}
        >
          {isFullFrameArt ? (
            <div className="w-full h-full">{renderEInkIcon(binding.icon, iconSize, fgColor, style.stroke_width ?? 2.2)}</div>
          ) : (
            renderEInkIcon(binding.icon, iconSize, fgColor, style.stroke_width ?? 2.2)
          )}
        </div>
      );
    }

    case 'image':
      return (
        <div
          className={`w-full h-full overflow-hidden ${bgPres.className}`}
          style={baseContainerStyle}
        >
          <LiveEInkImageCanvas
            widget={widget}
            displayMode={displayMode}
            ditherPattern={ditherPattern}
          />
        </div>
      );

    case 'sparkline': {
      const pts = binding.sparkline?.points ?? [20, 40, 35, 60, 52, 75];
      const sw = binding.sparkline?.strokeWidth ?? 2.5;
      const maxVal = Math.max(...pts, 1);
      const minVal = Math.min(...pts, 0);
      const span = Math.max(1, maxVal - minVal);
      const pad = 6;
      const vw = Math.max(40, widget.w);
      const vh = Math.max(24, widget.h);
      const coords = pts.map((val, idx) => {
        const px = pad + (idx / Math.max(1, pts.length - 1)) * (vw - pad * 2);
        const py = vh - pad - ((val - minVal) / span) * (vh - pad * 2);
        return `${px.toFixed(1)},${py.toFixed(1)}`;
      });
      const areaPath =
        coords.length > 1
          ? `M ${pad},${vh - pad} L ${coords.join(' L ')} L ${(vw - pad).toFixed(1)},${vh - pad} Z`
          : '';
      const areaFill = displayMode === '1bit_dither' ? 'url(#epdDitherFill)' : EPD_PALETTE.G1;

      return (
        <div className={`w-full h-full overflow-hidden ${bgPres.className}`} style={baseContainerStyle}>
          <svg width="100%" height="100%" viewBox={`0 0 ${vw} ${vh}`} preserveAspectRatio="none">
            <defs>
              <pattern id="epdDitherFill" width="4" height="4" patternUnits="userSpaceOnUse">
                <rect width="1" height="1" fill={EPD_PALETTE.G3} />
                <rect x="2" y="2" width="1" height="1" fill={EPD_PALETTE.G3} />
              </pattern>
            </defs>
            {binding.sparkline?.showArea && areaPath && <path d={areaPath} fill={areaFill} />}
            <polyline
              fill="none"
              stroke={fgColor}
              strokeWidth={sw}
              strokeLinejoin="round"
              strokeLinecap="round"
              points={coords.join(' ')}
            />
          </svg>
        </div>
      );
    }

    case 'calendar_grid': {
      const cal = binding.calendar ?? { year: 2026, month: 10, today: 10, highlightWeekend: true };
      const headers = ['日', '一', '二', '三', '四', '五', '六'];
      const firstDay = new Date(cal.year, cal.month - 1, 1).getDay();
      const daysInMonth = new Date(cal.year, cal.month, 0).getDate();
      const rowsUsed = Math.min(6, Math.max(5, Math.ceil((firstDay + daysInMonth) / 7)));
      const totalSlots = rowsUsed * 7;
      const cells: (number | null)[] = [
        ...Array.from({ length: firstDay }, () => null),
        ...Array.from({ length: daysInMonth }, (_, i) => i + 1),
      ];
      while (cells.length < totalSlots) cells.push(null);

      // Exact 2026 Taiwan national holidays for matching sticky_sleep_calendar.h Style 2
      const twHolidays2026: Record<number, number[]> = {
        1: [1],
        2: [16, 17, 18, 19, 20, 27, 28],
        4: [3, 4, 5, 6],
        5: [1],
        6: [19],
        9: [25, 28],
        10: [9, 10, 25, 26],
        12: [25],
      };
      const monthHolidays = cal.year === 2026 ? (twHolidays2026[cal.month] ?? []) : [];

      const weekendBgClass = displayMode === '1bit_dither' ? 'epd-dither-12-5' : '';
      const weekendBgColor = displayMode === '4g_grayscale' ? EPD_PALETTE.G1 : undefined;

      return (
        <div
          className={`relative w-full h-full flex flex-col overflow-hidden ${bgPres.className}`}
          style={baseContainerStyle}
        >
          {/* Full-height G1 weekend vertical columns (Sun=0, Sat=6) — exact sticky_sleep_calendar.h Style 2 */}
          {cal.highlightWeekend && (
            <>
              <div
                className={`absolute top-0 bottom-0 left-[3px] rounded-[10px] pointer-events-none ${weekendBgClass}`}
                style={{ width: 'calc((100% / 7) - 6px)', backgroundColor: weekendBgColor }}
              />
              <div
                className={`absolute top-0 bottom-0 right-[3px] rounded-[10px] pointer-events-none ${weekendBgClass}`}
                style={{ width: 'calc((100% / 7) - 6px)', backgroundColor: weekendBgColor }}
              />
            </>
          )}

          {/* Weekday header row + 1px divider */}
          <div className="relative z-10 grid grid-cols-7 pt-1.5 pb-2 border-b" style={{ borderColor: EPD_PALETTE.G3 }}>
            {headers.map((h, idx) => (
              <div
                key={h}
                className="text-center"
                style={{
                  fontSize: `${Math.max(18, style.font_size)}px`,
                  fontWeight: idx === 0 || idx === 6 ? 800 : 500,
                  color: EPD_PALETTE.G3,
                }}
              >
                {h}
              </div>
            ))}
          </div>

          {/* Day cells: pure numbers, solid black pill for today, white 2px-border pill for Taiwan holidays */}
          <div
            className="relative z-10 flex-1 grid grid-cols-7 pt-1 font-mono-tabular"
            style={{ gridTemplateRows: `repeat(${rowsUsed}, minmax(0, 1fr))` }}
          >
            {cells.slice(0, totalSlots).map((day, idx) => {
              const col = idx % 7;
              const isWeekend = col === 0 || col === 6;
              const isToday = day === cal.today;
              const isHoliday = day !== null && !isToday && monthHolidays.includes(day);
              return (
                <div key={idx} className="flex items-center justify-center p-1">
                  {day !== null && (
                    <div
                      className="w-full h-full flex items-center justify-center rounded-[10px]"
                      style={{
                        fontSize: `${style.font_size}px`,
                        fontWeight: isToday || isHoliday || isWeekend ? 800 : 500,
                        backgroundColor: isToday
                          ? EPD_PALETTE.G3
                          : isHoliday
                            ? EPD_PALETTE.G0
                            : 'transparent',
                        border: isHoliday ? `2px solid ${EPD_PALETTE.G3}` : 'none',
                        color: isToday ? EPD_PALETTE.G0 : EPD_PALETTE.G3,
                      }}
                    >
                      {day}
                    </div>
                  )}
                </div>
              );
            })}
          </div>
        </div>
      );
    }

    case 'reader_text': {
      const vertical = Boolean(binding.readerText?.verticalMode);
      const lineHeight = binding.readerText?.lineHeight ?? 1.7;
      return (
        <div
          className={`w-full h-full overflow-hidden p-2 ${bgPres.className}`}
          style={{
            ...baseContainerStyle,
            writingMode: vertical ? 'vertical-rl' : 'horizontal-tb',
            lineHeight,
            whiteSpace: 'pre-wrap',
            wordBreak: 'break-word',
          }}
        >
          {binding.label}
        </div>
      );
    }

    default:
      return null;
  }
};
