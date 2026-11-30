import { EInkIconName, EPD_PALETTE, Page, Widget } from '../types/studio';
import { applyEInkQuantization } from './imageProcessor';

// Cached offscreen 4x4 Bayer CanvasPatterns & HTMLImageElements for crisp synchronous rasterization
const bayerPatternCache = new Map<string, CanvasPattern | null>();
const imageElementCache = new Map<string, HTMLImageElement>();

function getBayerPattern(
  ctx: CanvasRenderingContext2D,
  kind: 'dither_12_5' | 'dither_25'
): CanvasPattern | null {
  const key = kind;
  if (bayerPatternCache.has(key)) return bayerPatternCache.get(key) ?? null;
  if (typeof document === 'undefined') return null;

  const tile = document.createElement('canvas');
  tile.width = 4;
  tile.height = 4;
  const tctx = tile.getContext('2d');
  if (!tctx) return null;

  tctx.fillStyle = EPD_PALETTE.G0;
  tctx.fillRect(0, 0, 4, 4);
  tctx.fillStyle = EPD_PALETTE.G3;

  // 4x4 Bayer ordered dot matrix:
  // 12.5% = 2/16 dots; 25% = 4/16 evenly spaced dots
  const dots: [number, number][] =
    kind === 'dither_12_5'
      ? [
          [0, 0],
          [2, 2],
        ]
      : [
          [0, 0],
          [2, 0],
          [1, 2],
          [3, 2],
        ];
  for (const [dx, dy] of dots) {
    tctx.fillRect(dx, dy, 1, 1);
  }

  const pat = ctx.createPattern(tile, 'repeat');
  bayerPatternCache.set(key, pat);
  return pat;
}

function getCachedImage(src: string): HTMLImageElement | null {
  if (!src || typeof Image === 'undefined') return null;
  let img = imageElementCache.get(src);
  if (!img) {
    img = new Image();
    img.crossOrigin = 'anonymous';
    img.src = src;
    imageElementCache.set(src, img);
  }
  return img.complete && img.naturalWidth > 0 ? img : null;
}

function drawRoundedRect(
  ctx: CanvasRenderingContext2D,
  x: number,
  y: number,
  w: number,
  h: number,
  r: number
) {
  const radius = Math.max(0, Math.min(r, w / 2, h / 2));
  ctx.beginPath();
  ctx.moveTo(x + radius, y);
  ctx.arcTo(x + w, y, x + w, y + h, radius);
  ctx.arcTo(x + w, y + h, x, y + h, radius);
  ctx.arcTo(x, y + h, x, y, radius);
  ctx.arcTo(x, y, x + w, y, radius);
  ctx.closePath();
}

function resolveFillStyle(
  ctx: CanvasRenderingContext2D,
  bg: Widget['style']['bg']
): string | CanvasPattern | null {
  if (bg === 'transparent') return null;
  if (bg === 'dither_12_5' || bg === 'dither_25') {
    return getBayerPattern(ctx, bg) ?? (bg === 'dither_12_5' ? '#d4d8d5' : '#aeb5b1');
  }
  return EPD_PALETTE[bg];
}

function drawVectorIcon(
  ctx: CanvasRenderingContext2D,
  icon: EInkIconName | undefined,
  x: number,
  y: number,
  w: number,
  h: number,
  color: string,
  strokeWidth = 2.4
) {
  const size = Math.min(w, h) * 0.72;
  const cx = x + w / 2;
  const cy = y + h / 2;
  const s = size / 24;

  ctx.save();
  ctx.translate(cx - 12 * s, cy - 12 * s);
  ctx.scale(s, s);
  ctx.strokeStyle = color;
  ctx.fillStyle = color;
  ctx.lineWidth = Math.max(1.8, strokeWidth);
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';

  switch (icon) {
    case 'battery':
      drawRoundedRect(ctx, 2, 7, 16, 10, 2);
      ctx.stroke();
      ctx.fillRect(5, 9.5, 9, 5);
      ctx.beginPath();
      ctx.moveTo(21, 10);
      ctx.lineTo(21, 14);
      ctx.stroke();
      break;
    case 'wifi':
      ctx.beginPath();
      ctx.arc(12, 19, 1.3, 0, Math.PI * 2);
      ctx.fill();
      for (const r of [5.5, 9.5, 13.5]) {
        ctx.beginPath();
        ctx.arc(12, 19, r, Math.PI * 1.22, Math.PI * 1.78);
        ctx.stroke();
      }
      break;
    case 'usb':
      ctx.beginPath();
      ctx.moveTo(12, 3);
      ctx.lineTo(12, 20);
      ctx.moveTo(9, 6);
      ctx.lineTo(12, 3);
      ctx.lineTo(15, 6);
      ctx.moveTo(12, 14);
      ctx.lineTo(7, 10);
      ctx.moveTo(12, 16);
      ctx.lineTo(17, 12);
      ctx.stroke();
      ctx.beginPath();
      ctx.arc(12, 20, 2, 0, Math.PI * 2);
      ctx.fill();
      break;
    case 'settings':
      ctx.beginPath();
      ctx.arc(12, 12, 4, 0, Math.PI * 2);
      ctx.stroke();
      for (let i = 0; i < 8; i++) {
        const a = (i * Math.PI) / 4;
        ctx.beginPath();
        ctx.moveTo(12 + Math.cos(a) * 6.5, 12 + Math.sin(a) * 6.5);
        ctx.lineTo(12 + Math.cos(a) * 9.5, 12 + Math.sin(a) * 9.5);
        ctx.stroke();
      }
      break;
    case 'power':
      ctx.beginPath();
      ctx.moveTo(12, 3);
      ctx.lineTo(12, 11);
      ctx.stroke();
      ctx.beginPath();
      ctx.arc(12, 13, 7, -Math.PI * 0.28, Math.PI * 1.28);
      ctx.stroke();
      break;
    case 'more_horizontal':
      for (const dx of [6, 12, 18]) {
        ctx.beginPath();
        ctx.arc(dx, 12, 1.8, 0, Math.PI * 2);
        ctx.fill();
      }
      break;
    case 'lightbulb':
      ctx.beginPath();
      ctx.arc(12, 9.5, 5.5, Math.PI * 0.78, Math.PI * 2.22);
      ctx.lineTo(14.5, 16.5);
      ctx.lineTo(9.5, 16.5);
      ctx.closePath();
      ctx.stroke();
      ctx.beginPath();
      ctx.moveTo(9.5, 19.5);
      ctx.lineTo(14.5, 19.5);
      ctx.moveTo(10.5, 22);
      ctx.lineTo(13.5, 22);
      ctx.stroke();
      break;
    case 'fan':
      ctx.beginPath();
      ctx.arc(12, 12, 2.2, 0, Math.PI * 2);
      ctx.fill();
      for (let i = 0; i < 4; i++) {
        const a = (i * Math.PI) / 2;
        ctx.beginPath();
        ctx.ellipse(
          12 + Math.cos(a) * 5.2,
          12 + Math.sin(a) * 5.2,
          4.2,
          2.2,
          a,
          0,
          Math.PI * 2
        );
        ctx.stroke();
      }
      break;
    case 'thermometer':
      ctx.beginPath();
      ctx.moveTo(10, 5);
      ctx.arc(12, 5, 2, Math.PI, 0);
      ctx.lineTo(14, 14.5);
      ctx.arc(12, 17.5, 3.6, -Math.PI * 0.3, Math.PI * 1.3);
      ctx.closePath();
      ctx.stroke();
      ctx.beginPath();
      ctx.arc(12, 17.5, 1.6, 0, Math.PI * 2);
      ctx.fill();
      break;
    case 'droplets':
      ctx.beginPath();
      ctx.moveTo(12, 3);
      ctx.quadraticCurveTo(18.5, 11.5, 18.5, 15.2);
      ctx.arc(12, 15.2, 6.5, 0, Math.PI);
      ctx.quadraticCurveTo(5.5, 11.5, 12, 3);
      ctx.stroke();
      break;
    case 'speaker':
      ctx.beginPath();
      ctx.moveTo(4, 9);
      ctx.lineTo(9, 9);
      ctx.lineTo(14, 5);
      ctx.lineTo(14, 19);
      ctx.lineTo(9, 15);
      ctx.lineTo(4, 15);
      ctx.closePath();
      ctx.stroke();
      ctx.beginPath();
      ctx.arc(16, 12, 3.5, -Math.PI * 0.35, Math.PI * 0.35);
      ctx.stroke();
      break;
    case 'mic':
      drawRoundedRect(ctx, 9, 3, 6, 11, 3);
      ctx.stroke();
      ctx.beginPath();
      ctx.arc(12, 11, 6, 0, Math.PI);
      ctx.moveTo(12, 17);
      ctx.lineTo(12, 21);
      ctx.moveTo(8.5, 21);
      ctx.lineTo(15.5, 21);
      ctx.stroke();
      break;
    case 'sun':
      ctx.beginPath();
      ctx.arc(12, 12, 4.5, 0, Math.PI * 2);
      ctx.stroke();
      for (let i = 0; i < 8; i++) {
        const a = (i * Math.PI) / 4;
        ctx.beginPath();
        ctx.moveTo(12 + Math.cos(a) * 7, 12 + Math.sin(a) * 7);
        ctx.lineTo(12 + Math.cos(a) * 9.8, 12 + Math.sin(a) * 9.8);
        ctx.stroke();
      }
      break;
    case 'cloud':
    case 'cloud_rain':
      ctx.beginPath();
      ctx.arc(9.5, 12, 4.2, Math.PI * 0.5, Math.PI * 1.55);
      ctx.arc(14, 10.5, 4.8, Math.PI * 1.05, Math.PI * 2.0);
      ctx.arc(17.5, 13.5, 3, -Math.PI * 0.5, Math.PI * 0.5);
      ctx.lineTo(9.5, 16.5);
      ctx.closePath();
      ctx.stroke();
      if (icon === 'cloud_rain') {
        for (const rx of [8, 12, 16]) {
          ctx.beginPath();
          ctx.moveTo(rx, 18.5);
          ctx.lineTo(rx - 1, 21.5);
          ctx.stroke();
        }
      }
      break;
    case 'moon':
      ctx.beginPath();
      ctx.arc(13, 12, 7.5, Math.PI * 0.3, Math.PI * 1.7);
      ctx.quadraticCurveTo(10, 12, 17.5, 18);
      ctx.stroke();
      break;
    case 'clock':
      ctx.beginPath();
      ctx.arc(12, 12, 8.5, 0, Math.PI * 2);
      ctx.stroke();
      ctx.beginPath();
      ctx.moveTo(12, 7);
      ctx.lineTo(12, 12);
      ctx.lineTo(16, 14);
      ctx.stroke();
      break;
    case 'book':
      ctx.beginPath();
      ctx.moveTo(4, 5);
      ctx.lineTo(11, 6.5);
      ctx.lineTo(11, 20);
      ctx.lineTo(4, 18.5);
      ctx.closePath();
      ctx.moveTo(20, 5);
      ctx.lineTo(13, 6.5);
      ctx.lineTo(13, 20);
      ctx.lineTo(20, 18.5);
      ctx.closePath();
      ctx.stroke();
      break;
    case 'note':
    case 'check_square':
      drawRoundedRect(ctx, 4, 4, 16, 16, 2.5);
      ctx.stroke();
      if (icon === 'check_square') {
        ctx.beginPath();
        ctx.moveTo(8, 12.5);
        ctx.lineTo(11, 15.5);
        ctx.lineTo(16.5, 9);
        ctx.stroke();
      } else {
        ctx.beginPath();
        ctx.moveTo(8, 9);
        ctx.lineTo(16, 9);
        ctx.moveTo(8, 13);
        ctx.lineTo(16, 13);
        ctx.moveTo(8, 17);
        ctx.lineTo(13, 17);
        ctx.stroke();
      }
      break;
    case 'folder':
      ctx.beginPath();
      ctx.moveTo(3, 6);
      ctx.lineTo(9.5, 6);
      ctx.lineTo(11.5, 8.5);
      ctx.lineTo(21, 8.5);
      ctx.lineTo(21, 19);
      ctx.lineTo(3, 19);
      ctx.closePath();
      ctx.stroke();
      break;
    case 'sliders':
      for (const [sy, kx] of [
        [7, 9],
        [12, 15],
        [17, 10],
      ]) {
        ctx.beginPath();
        ctx.moveTo(4, sy);
        ctx.lineTo(20, sy);
        ctx.stroke();
        ctx.beginPath();
        ctx.arc(kx, sy, 2, 0, Math.PI * 2);
        ctx.fill();
      }
      break;
    case 'pin':
      ctx.beginPath();
      ctx.arc(12, 9, 4.5, 0, Math.PI * 2);
      ctx.stroke();
      ctx.beginPath();
      ctx.moveTo(12, 13.5);
      ctx.lineTo(12, 21);
      ctx.stroke();
      break;
    case 'radio':
      ctx.beginPath();
      ctx.arc(12, 12, 2.2, 0, Math.PI * 2);
      ctx.fill();
      for (const r of [5.5, 9]) {
        ctx.beginPath();
        ctx.arc(12, 12, r, -Math.PI * 0.35, Math.PI * 0.35);
        ctx.stroke();
        ctx.beginPath();
        ctx.arc(12, 12, r, Math.PI * 0.65, Math.PI * 1.35);
        ctx.stroke();
      }
      break;
    case 'sparkles':
      ctx.beginPath();
      ctx.moveTo(12, 3);
      ctx.quadraticCurveTo(12, 12, 21, 12);
      ctx.quadraticCurveTo(12, 12, 12, 21);
      ctx.quadraticCurveTo(12, 12, 3, 12);
      ctx.quadraticCurveTo(12, 12, 12, 3);
      ctx.stroke();
      break;
    case 'chevron_right':
      ctx.beginPath();
      ctx.moveTo(9, 5);
      ctx.lineTo(16, 12);
      ctx.lineTo(9, 19);
      ctx.stroke();
      break;
    default:
      ctx.beginPath();
      ctx.arc(12, 12, 7.5, 0, Math.PI * 2);
      ctx.stroke();
      break;
  }

  ctx.restore();
}

function drawWidgetToCanvas(ctx: CanvasRenderingContext2D, w: Widget, page: Page) {
  if (w.hidden) return;
  ctx.save();

  const fill = resolveFillStyle(ctx, w.style.bg);
  const strokeColor =
    w.style.border_color === 'transparent' ? null : EPD_PALETTE[w.style.border_color];

  if (w.type === 'line') {
    ctx.fillStyle = EPD_PALETTE[w.style.fg];
    ctx.fillRect(w.x, w.y, Math.max(2, w.w), Math.max(2, w.h));
    ctx.restore();
    return;
  }

  if (w.type === 'ellipse') {
    const cx = w.x + w.w / 2;
    const cy = w.y + w.h / 2;
    ctx.beginPath();
    ctx.ellipse(cx, cy, Math.max(2, w.w / 2), Math.max(2, w.h / 2), 0, 0, Math.PI * 2);
    if (fill) {
      ctx.fillStyle = fill;
      ctx.fill();
    }
    if (w.style.border_width > 0 && strokeColor) {
      ctx.strokeStyle = strokeColor;
      ctx.lineWidth = w.style.border_width;
      if (w.style.border_dashed) ctx.setLineDash([8, 6]);
      ctx.stroke();
      ctx.setLineDash([]);
    }
    ctx.restore();
    return;
  }

  if (w.style.shadow_hard) {
    ctx.fillStyle = EPD_PALETTE.G3;
    drawRoundedRect(ctx, w.x + 6, w.y + 6, w.w, w.h, w.style.radius);
    ctx.fill();
  }

  if (fill) {
    ctx.fillStyle = fill;
    drawRoundedRect(ctx, w.x, w.y, w.w, w.h, w.style.radius);
    ctx.fill();
  }

  if (w.type === 'image' && w.binding.image?.src) {
    const imgData = w.binding.image;
    const imgEl = getCachedImage(imgData.src);
    if (imgEl && typeof document !== 'undefined') {
      const tw = Math.max(1, Math.round(w.w));
      const th = Math.max(1, Math.round(w.h));
      const off = document.createElement('canvas');
      off.width = tw;
      off.height = th;
      const octx = off.getContext('2d', { willReadFrequently: true });
      if (octx) {
        octx.fillStyle = EPD_PALETTE.G0;
        octx.fillRect(0, 0, tw, th);
        octx.drawImage(imgEl, 0, 0, tw, th);
        const px = octx.getImageData(0, 0, tw, th);
        applyEInkQuantization(px, page.display_mode, page.dither_pattern, {
          threshold: imgData.threshold,
          contrast: imgData.contrast,
          invert: imgData.invert,
          ditherMode: imgData.ditherMode,
        });
        octx.putImageData(px, 0, 0);
        ctx.save();
        drawRoundedRect(ctx, w.x, w.y, w.w, w.h, w.style.radius);
        ctx.clip();
        ctx.drawImage(off, w.x, w.y, w.w, w.h);
        ctx.restore();
      }
    }
  }

  if (w.style.border_width > 0 && strokeColor) {
    ctx.strokeStyle = strokeColor;
    ctx.lineWidth = w.style.border_width;
    if (w.style.border_dashed) ctx.setLineDash([8, 6]);
    drawRoundedRect(
      ctx,
      w.x + w.style.border_width / 2,
      w.y + w.style.border_width / 2,
      Math.max(1, w.w - w.style.border_width),
      Math.max(1, w.h - w.style.border_width),
      w.style.radius
    );
    ctx.stroke();
    ctx.setLineDash([]);
  }

  ctx.fillStyle = EPD_PALETTE[w.style.fg];
  ctx.strokeStyle = EPD_PALETTE[w.style.fg];
  const fontFamily = w.style.font_mono
    ? '"JetBrains Mono", monospace'
    : '"Plus Jakarta Sans", "Noto Sans TC", sans-serif';

  if (w.type === 'progress_bar') {
    const pct = Math.max(0, Math.min(100, w.binding.progress ?? 60));
    ctx.fillStyle = EPD_PALETTE.G3;
    ctx.fillRect(w.x + 3, w.y + 3, Math.round(((w.w - 6) * pct) / 100), Math.max(4, w.h - 6));
    ctx.restore();
    return;
  }

  if (w.type === 'toggle_switch') {
    const checked = Boolean(w.binding.checked);
    ctx.textAlign = 'left';
    ctx.textBaseline = 'middle';
    ctx.font = `${w.style.font_weight} ${w.style.font_size}px ${fontFamily}`;
    ctx.fillText(w.binding.label, w.x + 14, w.y + w.h / 2);
    const swX = w.x + w.w - 74;
    const swY = w.y + (w.h - 34) / 2;
    ctx.fillStyle = checked ? EPD_PALETTE.G3 : EPD_PALETTE.G0;
    drawRoundedRect(ctx, swX, swY, 60, 34, 17);
    ctx.fill();
    ctx.strokeStyle = EPD_PALETTE.G3;
    ctx.lineWidth = 3;
    ctx.stroke();
    ctx.beginPath();
    ctx.arc(checked ? swX + 43 : swX + 17, swY + 17, 11, 0, Math.PI * 2);
    ctx.fillStyle = checked ? EPD_PALETTE.G0 : EPD_PALETTE.G3;
    ctx.fill();
    ctx.restore();
    return;
  }

  if (w.type === 'sparkline' && w.binding.sparkline) {
    const pts = w.binding.sparkline.points;
    if (pts.length > 1) {
      const minP = Math.min(...pts);
      const maxP = Math.max(...pts);
      const span = maxP - minP || 1;
      ctx.beginPath();
      pts.forEach((pt, idx) => {
        const px = w.x + 4 + (idx / (pts.length - 1)) * (w.w - 8);
        const py = w.y + w.h - 6 - ((pt - minP) / span) * (w.h - 12);
        if (idx === 0) ctx.moveTo(px, py);
        else ctx.lineTo(px, py);
      });
      ctx.lineWidth = w.binding.sparkline.strokeWidth || 3;
      ctx.stroke();
    }
    ctx.restore();
    return;
  }

  if (w.type === 'calendar_grid' && w.binding.calendar) {
    const cal = w.binding.calendar;
    const headers = ['日', '一', '二', '三', '四', '五', '六'];
    const colW = w.w / 7;
    const rowH = (w.h - 36) / 5;
    if (cal.highlightWeekend) {
      ctx.fillStyle = EPD_PALETTE.G1;
      ctx.fillRect(w.x, w.y, colW, w.h);
      ctx.fillRect(w.x + colW * 6, w.y, colW, w.h);
    }
    ctx.fillStyle = EPD_PALETTE.G3;
    ctx.textAlign = 'center';
    ctx.font = `700 18px ${fontFamily}`;
    headers.forEach((hLabel, idx) => {
      ctx.fillText(hLabel, w.x + idx * colW + colW / 2, w.y + 24);
    });
    for (let day = 1; day <= 30; day++) {
      const idx = day - 1;
      const col = idx % 7;
      const row = Math.floor(idx / 7);
      const cx = w.x + col * colW + colW / 2;
      const cy = w.y + 36 + row * rowH + rowH / 2 + 6;
      if (day === cal.today) {
        ctx.fillStyle = EPD_PALETTE.G3;
        drawRoundedRect(
          ctx,
          w.x + col * colW + 8,
          w.y + 38 + row * rowH + 4,
          colW - 16,
          rowH - 8,
          8
        );
        ctx.fill();
        ctx.fillStyle = EPD_PALETTE.G0;
      } else {
        ctx.fillStyle = EPD_PALETTE.G3;
      }
      ctx.font = '700 20px "JetBrains Mono", monospace';
      ctx.fillText(String(day), cx, cy);
    }
    ctx.restore();
    return;
  }

  if (w.type === 'icon') {
    drawVectorIcon(
      ctx,
      w.binding.icon,
      w.x,
      w.y,
      w.w,
      w.h,
      EPD_PALETTE[w.style.fg],
      w.style.stroke_width ?? 2.4
    );
    ctx.restore();
    return;
  }

  if (w.type === 'reader_text') {
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';
    ctx.font = `${w.style.font_weight} ${w.style.font_size}px ${fontFamily}`;
    const text = w.binding.label || '';
    const charsPerLine = Math.max(8, Math.floor((w.w - 24) / w.style.font_size));
    let yCursor = w.y + 12;
    for (const para of text.split('\n')) {
      for (let i = 0; i < para.length && yCursor < w.y + w.h - 24; i += charsPerLine) {
        ctx.fillText(para.slice(i, i + charsPerLine), w.x + 12, yCursor);
        yCursor += Math.round(w.style.font_size * (w.binding.readerText?.lineHeight ?? 1.55));
      }
      yCursor += 8;
    }
    ctx.restore();
    return;
  }

  // Text / Hero Number / Button / Pill Badge / Rect with text
  const text = w.binding.label || '';
  if (text && w.type !== 'rect' && w.type !== 'image') {
    ctx.font = `${w.style.font_weight} ${w.style.font_size}px ${fontFamily}`;
    const align =
      w.style.text_align || (w.type === 'button' || w.type === 'pill_badge' ? 'center' : 'left');
    ctx.textAlign = align;
    ctx.textBaseline = 'middle';
    const tx =
      align === 'center' ? w.x + w.w / 2 : align === 'right' ? w.x + w.w - 10 : w.x + 10;
    const ty = w.y + w.h / 2;
    ctx.fillText(text, tx, ty, Math.max(20, w.w - 14));
  }

  ctx.restore();
}

export function rasterizePageToCanvas(page: Page, canvas: HTMLCanvasElement): void {
  canvas.width = page.width;
  canvas.height = page.height;
  const ctx = canvas.getContext('2d', { willReadFrequently: true });
  if (!ctx) return;

  ctx.fillStyle = EPD_PALETTE.G0;
  ctx.fillRect(0, 0, page.width, page.height);

  const sorted = [...page.widgets].sort((a, b) => a.z - b.z);
  for (const w of sorted) {
    drawWidgetToCanvas(ctx, w, page);
  }

  const imageData = ctx.getImageData(0, 0, page.width, page.height);
  applyEInkQuantization(imageData, page.display_mode, page.dither_pattern, {
    threshold: 136,
    contrast: 8,
    ditherMode: 'auto',
  });
  ctx.putImageData(imageData, 0, 0);
}
