import { DisplayMode, DitherPattern, EPD_PALETTE, ImageBindingData } from '../types/studio';

const BAYER_4X4 = [
  [0, 8, 2, 10],
  [12, 4, 14, 6],
  [3, 11, 1, 9],
  [15, 7, 13, 5],
];

function hexToRgb(hex: string): [number, number, number] {
  const clean = hex.replace('#', '');
  return [
    parseInt(clean.slice(0, 2), 16),
    parseInt(clean.slice(2, 4), 16),
    parseInt(clean.slice(4, 6), 16),
  ];
}

const RGB_G0 = hexToRgb(EPD_PALETTE.G0);
const RGB_G1 = hexToRgb(EPD_PALETTE.G1);
const RGB_G2 = hexToRgb(EPD_PALETTE.G2);
const RGB_G3 = hexToRgb(EPD_PALETTE.G3);

export function applyEInkQuantization(
  imageData: ImageData,
  displayMode: DisplayMode,
  ditherPattern: DitherPattern,
  options: {
    threshold?: number;
    contrast?: number;
    invert?: boolean;
    ditherMode?: ImageBindingData['ditherMode'];
  } = {}
): Uint8Array {
  const { data, width, height } = imageData;
  const thresholdVal = options.threshold ?? 138;
  const contrastVal = options.contrast ?? 12;
  const invert = options.invert ?? false;
  const ditherMode = options.ditherMode ?? 'auto';

  const factor = (259 * (contrastVal + 255)) / (255 * (259 - contrastVal));
  const lum = new Float32Array(width * height);
  const alphaMask = new Uint8Array(width * height);

  for (let i = 0; i < width * height; i++) {
    const idx = i * 4;
    const a = data[idx + 3];
    alphaMask[i] = a;
    if (a < 24) {
      lum[i] = 240; // Transparent pixels blend to paper white G0
      continue;
    }
    let v = 0.299 * data[idx] + 0.587 * data[idx + 1] + 0.114 * data[idx + 2];
    v = Math.max(0, Math.min(255, factor * (v - 128) + 128));
    if (invert) v = 255 - v;
    lum[i] = v;
  }

  // Output 1-bit packed bitmap bytes (MSB first, row-padded to 8px) for firmware export
  const bytesPerRow = Math.ceil(width / 8);
  const packed1Bit = new Uint8Array(bytesPerRow * height);

  if (displayMode === '4g_grayscale') {
    for (let y = 0; y < height; y++) {
      for (let x = 0; x < width; x++) {
        const i = y * width + x;
        const idx = i * 4;
        if (alphaMask[i] < 24) {
          data[idx + 3] = 0;
          continue;
        }
        const v = lum[i];
        let rgb = RGB_G3;
        if (v >= 204) rgb = RGB_G0;
        else if (v >= 142) rgb = RGB_G1;
        else if (v >= 72) rgb = RGB_G2;
        else rgb = RGB_G3;

        if (v < thresholdVal) {
          packed1Bit[y * bytesPerRow + (x >> 3)] |= 0x80 >> (x & 7);
        }
        data[idx] = rgb[0];
        data[idx + 1] = rgb[1];
        data[idx + 2] = rgb[2];
        data[idx + 3] = 255;
      }
    }
    return packed1Bit;
  }

  // Mode A: 1-bit conversion
  const effectiveAlgo =
    ditherMode === 'auto'
      ? ditherPattern === 'floyd_steinberg'
        ? 'floyd'
        : 'bayer'
      : ditherMode;

  if (effectiveAlgo === 'floyd') {
    for (let y = 0; y < height; y++) {
      for (let x = 0; x < width; x++) {
        const i = y * width + x;
        const idx = i * 4;
        if (alphaMask[i] < 24) {
          data[idx + 3] = 0;
          continue;
        }
        const oldVal = lum[i];
        const isWhite = oldVal >= thresholdVal;
        const newVal = isWhite ? 236 : 22;
        const err = oldVal - newVal;
        const rgb = isWhite ? RGB_G0 : RGB_G3;
        if (!isWhite) {
          packed1Bit[y * bytesPerRow + (x >> 3)] |= 0x80 >> (x & 7);
        }
        data[idx] = rgb[0];
        data[idx + 1] = rgb[1];
        data[idx + 2] = rgb[2];
        data[idx + 3] = 255;

        if (x + 1 < width) lum[i + 1] += (err * 7) / 16;
        if (y + 1 < height) {
          if (x > 0) lum[i + width - 1] += (err * 3) / 16;
          lum[i + width] += (err * 5) / 16;
          if (x + 1 < width) lum[i + width + 1] += (err * 1) / 16;
        }
      }
    }
    return packed1Bit;
  }

  if (effectiveAlgo === 'threshold') {
    for (let y = 0; y < height; y++) {
      for (let x = 0; x < width; x++) {
        const i = y * width + x;
        const idx = i * 4;
        if (alphaMask[i] < 24) {
          data[idx + 3] = 0;
          continue;
        }
        const isWhite = lum[i] >= thresholdVal;
        const rgb = isWhite ? RGB_G0 : RGB_G3;
        if (!isWhite) {
          packed1Bit[y * bytesPerRow + (x >> 3)] |= 0x80 >> (x & 7);
        }
        data[idx] = rgb[0];
        data[idx + 1] = rgb[1];
        data[idx + 2] = rgb[2];
        data[idx + 3] = 255;
      }
    }
    return packed1Bit;
  }

  // Ordered Bayer 4x4 dithering centered around user threshold
  const thresholdShift = thresholdVal - 128;
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      const i = y * width + x;
      const idx = i * 4;
      if (alphaMask[i] < 24) {
        data[idx + 3] = 0;
        continue;
      }
      const v = lum[i] - thresholdShift;
      let isWhite: boolean;
      if (v <= 24) isWhite = false;
      else if (v >= 232) isWhite = true;
      else {
        const bayerT = ((BAYER_4X4[y & 3][x & 3] + 0.5) / 16) * 255;
        isWhite = v >= bayerT;
      }
      const rgb = isWhite ? RGB_G0 : RGB_G3;
      if (!isWhite) {
        packed1Bit[y * bytesPerRow + (x >> 3)] |= 0x80 >> (x & 7);
      }
      data[idx] = rgb[0];
      data[idx + 1] = rgb[1];
      data[idx + 2] = rgb[2];
      data[idx + 3] = 255;
    }
  }
  return packed1Bit;
}

/**
 * Downscales an uploaded image File to fit within maxDim (keeping localStorage lightweight)
 * and returns a clean Data URL + natural aspect dimensions.
 */
export function loadUploadedImageFile(
  file: File,
  maxDim = 360
): Promise<{ src: string; width: number; height: number }> {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onerror = () => reject(new Error('無法讀取圖片檔案'));
    reader.onload = () => {
      const img = new Image();
      img.onerror = () => reject(new Error('不支援的圖片格式'));
      img.onload = () => {
        const scale = Math.min(1, maxDim / Math.max(img.width, img.height, 1));
        const w = Math.max(16, Math.round(img.width * scale));
        const h = Math.max(16, Math.round(img.height * scale));
        const canvas = document.createElement('canvas');
        canvas.width = w;
        canvas.height = h;
        const ctx = canvas.getContext('2d');
        if (!ctx) {
          reject(new Error('無法初始化圖片畫布'));
          return;
        }
        ctx.drawImage(img, 0, 0, w, h);
        resolve({
          src: canvas.toDataURL('image/png'),
          width: w,
          height: h,
        });
      };
      img.src = String(reader.result);
    };
    reader.readAsDataURL(file);
  });
}

export function formatCBitmapPlaceholder(symbolName: string, w: number, h: number): string {
  const bytesPerRow = Math.ceil(w / 8);
  const totalBytes = bytesPerRow * h;
  return `// 1-bit MSB Bitmap (${w}x${h}, ${totalBytes} bytes) — run image converter or export PNG\nstatic const uint8_t ${symbolName}_bits[${totalBytes}] = { /* 1-bit packed pixels */ };`;
}
