import { ProjectIR } from '../types/studio';
import type {
  FirmwareLocale,
  ForecastSlot,
  StockPageGroup,
  StockQuoteItem,
  VoiceMemoItem,
} from './firmwareCore';

const STORAGE_KEY_URL = 'stickyui_pi_base_url';
const STORAGE_KEY_TOKEN = 'stickyui_pi_sync_token';

export interface PiConnectionConfig {
  baseUrl: string;
  token: string;
}

export interface PiStateSummary {
  ok: boolean;
  locale?: string;
  timezone?: string;
  fetch_ok?: boolean;
  has_sleep_image?: boolean;
  pages_count: number;
  memos_count: number;
}

export interface PiSimulatorSyncPayload {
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
  simDateIso: string;
  timezone?: string;
  sourceUrl: string;
}

export function loadPiConfig(): PiConnectionConfig {
  if (typeof window === 'undefined') {
    return { baseUrl: '', token: '' };
  }
  try {
    return {
      baseUrl: window.localStorage.getItem(STORAGE_KEY_URL) ?? '',
      token: window.localStorage.getItem(STORAGE_KEY_TOKEN) ?? '',
    };
  } catch {
    return { baseUrl: '', token: '' };
  }
}

export function savePiConfig(config: PiConnectionConfig): void {
  if (typeof window === 'undefined') return;
  try {
    window.localStorage.setItem(STORAGE_KEY_URL, config.baseUrl.trim().replace(/\/+$/, ''));
    window.localStorage.setItem(STORAGE_KEY_TOKEN, config.token.trim());
  } catch {
    // Ignore storage quota errors
  }
}

function buildUrl(baseUrl: string, path: string): string {
  const cleanBase = baseUrl.trim().replace(/\/+$/, '');
  return cleanBase ? `${cleanBase}${path}` : path;
}

function buildAuthHeaders(token: string, extra?: Record<string, string>): Record<string, string> {
  const headers: Record<string, string> = { ...(extra ?? {}) };
  const clean = token.trim();
  if (clean) {
    headers['Authorization'] = clean.startsWith('Bearer ') ? clean : `Bearer ${clean}`;
  }
  return headers;
}

function mapWmoWeather(code: number): { zh: string; en: string; kind: 'sun' | 'cloud' | 'rain' } {
  if (code === 0 || code === 1) return { zh: '晴朗', en: 'Clear', kind: 'sun' };
  if (code === 2) return { zh: '多雲時晴', en: 'Partly Cloudy', kind: 'cloud' };
  if (code === 3 || code === 45 || code === 48) return { zh: '陰天多雲', en: 'Cloudy', kind: 'cloud' };
  if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {
    return { zh: '陣雨', en: 'Rain', kind: 'rain' };
  }
  if (code >= 95) return { zh: '雷陣雨', en: 'Thunderstorm', kind: 'rain' };
  if (code >= 71 && code <= 77) return { zh: '降雪', en: 'Snow', kind: 'cloud' };
  return { zh: '多雲', en: 'Cloudy', kind: 'cloud' };
}

function extractTimeHm(ts: string): string {
  const m = /(\d{2}:\d{2})/.exec(ts);
  return m ? m[1] : ts.slice(0, 5) || '--:--';
}

export async function checkPiConnection(config: PiConnectionConfig): Promise<PiStateSummary> {
  const res = await fetch(buildUrl(config.baseUrl, '/api/studio/state'), {
    method: 'GET',
    headers: buildAuthHeaders(config.token),
  });
  if (!res.ok) {
    throw new Error(`HTTP ${res.status}`);
  }
  const data = await res.json();
  return {
    ok: Boolean(data?.ok),
    locale: data?.locale,
    timezone: data?.timezone,
    fetch_ok: data?.fetch_ok,
    has_sleep_image: data?.has_sleep_image,
    pages_count: Array.isArray(data?.pages) ? data.pages.length : 0,
    memos_count: Array.isArray(data?.memos) ? data.memos.length : 0,
  };
}

export async function fetchPiLiveSimulatorState(
  config: PiConnectionConfig
): Promise<PiSimulatorSyncPayload> {
  const url = buildUrl(config.baseUrl, '/api/studio/state');
  const res = await fetch(url, {
    method: 'GET',
    headers: buildAuthHeaders(config.token),
  });
  if (!res.ok) {
    throw new Error(`HTTP ${res.status}`);
  }
  const data = await res.json();
  if (!data?.ok) {
    throw new Error(data?.error || 'Pi 回傳狀態異常');
  }

  // 1. Transform stock pages
  let stockPages: StockPageGroup[] | undefined;
  if (Array.isArray(data.pages) && data.pages.length > 0) {
    stockPages = data.pages.map((pg: Record<string, unknown>, idx: number) => {
      const rawItems = Array.isArray(pg.items) ? pg.items : [];
      const rawSparks = Array.isArray(pg.sparks) ? pg.sparks : [];
      const items: StockQuoteItem[] = rawItems.map((row: unknown, rIdx: number) => {
        const arr = Array.isArray(row) ? row : [];
        const code = String(arr[0] ?? '');
        const name = String(arr[1] ?? code);
        const price = String(arr[2] ?? '--');
        const change = String(arr[3] ?? '0.00%');
        const sp = Array.isArray(rawSparks[rIdx])
          ? (rawSparks[rIdx] as unknown[])
              .map((v) => Number(v))
              .filter((v) => Number.isFinite(v))
          : [];
        const fallbackBase = Number.parseFloat(price.replace(/,/g, '')) || 100;
        return {
          code,
          name,
          nameEn: name,
          price,
          change,
          spark: sp.length >= 2 ? sp : [fallbackBase * 0.995, fallbackBase, fallbackBase * 1.002],
        };
      });
      const title = String(pg.title ?? `自選股 P${idx + 1}`);
      const note = String(pg.note ?? '');
      const tsStr = String(pg.ts ?? '');
      return {
        page: Number(pg.p ?? idx + 1),
        titleZh: title,
        titleEn: title,
        subtitleZh: note,
        subtitleEn: note,
        updatedAt: extractTimeHm(tsStr) || tsStr || '--:--',
        items,
      };
    });
  }

  // 2. Transform weather env & 3-slot forecast
  const env = (data.env && typeof data.env === 'object' ? data.env : {}) as Record<string, unknown>;
  const outdoorMin = typeof env.weather_tmin === 'number' ? Math.round(env.weather_tmin) : undefined;
  const outdoorMax = typeof env.weather_tmax === 'number' ? Math.round(env.weather_tmax) : undefined;
  const outdoorPop = typeof env.weather_pop === 'number' ? Math.round(env.weather_pop) : undefined;
  const wCode =
    typeof env.weather_cur_code === 'number'
      ? env.weather_cur_code
      : typeof env.weather_code === 'number'
        ? env.weather_code
        : undefined;
  const mappedW = wCode !== undefined ? mapWmoWeather(wCode) : undefined;

  let forecast: ForecastSlot[] | undefined;
  if (Array.isArray(env.weather_slots) && env.weather_slots.length > 0) {
    forecast = env.weather_slots.slice(0, 3).map((sl: Record<string, unknown>) => {
      const h = Number(sl.h ?? 0);
      const label = `${String(h).padStart(2, '0')}:00`;
      const sm = mapWmoWeather(Number(sl.code ?? 2));
      return {
        labelZh: label,
        labelEn: label,
        temp: Math.round(Number(sl.t ?? outdoorMax ?? 25)),
        pop: Math.round(Number(sl.pop ?? 0)),
        kind: sm.kind,
      };
    });
  }

  // 3. Transform memos
  let memos: VoiceMemoItem[] | undefined;
  if (Array.isArray(data.memos)) {
    memos = data.memos.slice(0, 12).map((m: Record<string, unknown>, idx: number) => {
      const title = String(m.title ?? '').trim();
      const body = String(m.body ?? '').trim();
      const text = title && body && body !== title ? `${title}：${body}` : title || body || '(空白備忘)';
      return {
        id: String(m.id ?? `pi-memo-${idx}`),
        time: extractTimeHm(String(m.ts ?? '')),
        text,
        synced: true,
      };
    });
  }

  // 4. Transform agenda
  let agendas: { time: string; title: string }[] | undefined;
  if (Array.isArray(data.agenda) && data.agenda.length > 0) {
    agendas = data.agenda.slice(0, 8).map((a: Record<string, unknown>) => ({
      time: extractTimeHm(String(a.time ?? a.ts ?? a.start ?? '')),
      title: String(a.title ?? a.summary ?? '').trim() || '行程',
    }));
  }

  const locale: FirmwareLocale | undefined =
    data.locale === 'en-US' ? 'en-US' : data.locale === 'zh-TW' ? 'zh-TW' : undefined;

  return {
    stockPages,
    memos,
    agendas,
    outdoorMin,
    outdoorMax,
    outdoorPop,
    outdoorWeatherZh: mappedW?.zh,
    outdoorWeatherEn: mappedW?.en,
    forecast,
    locale,
    simDateIso: new Date().toISOString(),
    timezone: typeof data.timezone === 'string' ? data.timezone : undefined,
    sourceUrl: config.baseUrl.trim() || window.location.origin,
  };
}

export async function pushCanvasAsSleepImage(
  config: PiConnectionConfig,
  canvas: HTMLCanvasElement,
  options: { fit?: 'crop' | 'contain'; invert?: boolean; usbPush?: boolean } = {}
): Promise<{ ok: boolean; usb_pushed: boolean }> {
  const blob = await new Promise<Blob>((resolve, reject) => {
    canvas.toBlob((b) => (b ? resolve(b) : reject(new Error('無法轉換畫布 PNG'))), 'image/png');
  });

  const form = new FormData();
  form.append('image', blob, 'stickyui_sleep.png');
  form.append('fit', options.fit ?? 'contain');
  form.append('invert', options.invert ? 'true' : 'false');
  form.append('usb_push', options.usbPush ? 'true' : 'false');

  const res = await fetch(buildUrl(config.baseUrl, '/api/studio/sleep-image'), {
    method: 'POST',
    headers: buildAuthHeaders(config.token),
    body: form,
  });
  const data = await res.json().catch(() => ({}));
  if (!res.ok || !data?.ok) {
    throw new Error(data?.error || `HTTP ${res.status}`);
  }
  return { ok: true, usb_pushed: Boolean(data?.usb_pushed) };
}

export async function saveProjectToPi(
  config: PiConnectionConfig,
  project: ProjectIR
): Promise<{ ok: boolean; pages: number }> {
  const res = await fetch(buildUrl(config.baseUrl, '/api/ui-studio/project'), {
    method: 'POST',
    headers: buildAuthHeaders(config.token, { 'Content-Type': 'application/json' }),
    body: JSON.stringify(project),
  });
  const data = await res.json().catch(() => ({}));
  if (!res.ok || !data?.ok) {
    throw new Error(data?.error || `HTTP ${res.status}`);
  }
  return { ok: true, pages: Number(data?.pages ?? project.pages.length) };
}

export async function loadProjectFromPi(config: PiConnectionConfig): Promise<string> {
  const res = await fetch(buildUrl(config.baseUrl, '/api/ui-studio/project'), {
    method: 'GET',
    headers: buildAuthHeaders(config.token),
  });
  if (res.status === 404) {
    throw new Error('樹莓派尚未儲存過 StickyUI 專案');
  }
  if (!res.ok) {
    throw new Error(`HTTP ${res.status}`);
  }
  const data = await res.json();
  if (!data?.ok || !data?.project) {
    throw new Error(data?.error || '無效的專案回應');
  }
  return JSON.stringify(data.project, null, 2);
}
