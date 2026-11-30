import React, { useEffect, useMemo, useRef, useState } from 'react';
import {
  Check,
  CloudDownload,
  CloudUpload,
  Coffee,
  Copy,
  Download,
  ImageDown,
  Send,
  Wifi,
  X,
} from 'lucide-react';
import { ZH_TW } from '../i18n/zhTw';
import { StudioStore } from '../store/useStudioStore';
import { ExportTarget } from '../types/studio';
import {
  exportAdafruitGfx,
  exportAgentPrompt,
  exportEspHomeYaml,
  exportEspIdfHeader,
  exportLayoutJson,
  exportLvglC,
} from '../utils/exporters';
import {
  checkPiConnection,
  loadPiConfig,
  loadProjectFromPi,
  pushCanvasAsSleepImage,
  savePiConfig,
  saveProjectToPi,
} from '../utils/piBridge';
import { rasterizePageToCanvas } from '../utils/rasterizer';

interface ExportModalProps {
  open: boolean;
  onClose: () => void;
  store: StudioStore;
}

const TARGET_TABS: { id: ExportTarget; filename: string }[] = [
  { id: 'json_ir', filename: 'stickyui_project.stickyui.json' },
  { id: 'esp_idf', filename: 'ui_layout.h' },
  { id: 'esphome', filename: 'display_pages.yaml' },
  { id: 'lvgl', filename: 'ui_lvgl_gen.c' },
  { id: 'adafruit_gfx', filename: 'ui_gfx_gen.ino' },
  { id: 'agent_bundle', filename: 'agent_implementation_prompt.md' },
];

export const ExportModal: React.FC<ExportModalProps> = ({ open, onClose, store }) => {
  const [target, setTarget] = useState<ExportTarget>('esphome');
  const [scope, setScope] = useState<'current' | 'all'>('current');
  const [gt911YFlip, setGt911YFlip] = useState<boolean>(true);
  const [copied, setCopied] = useState(false);
  const pngCanvasRef = useRef<HTMLCanvasElement>(null);

  // Raspberry Pi live bridge state
  const [piBaseUrl, setPiBaseUrl] = useState<string>(() => loadPiConfig().baseUrl);
  const [piToken, setPiToken] = useState<string>(() => loadPiConfig().token);
  const [usbPush, setUsbPush] = useState<boolean>(false);
  const [piBusy, setPiBusy] = useState<boolean>(false);
  const [piStatus, setPiStatus] = useState<string>('');
  const [piError, setPiError] = useState<boolean>(false);

  const pageIds = useMemo(
    () => (scope === 'current' ? [store.activePage.id] : undefined),
    [scope, store.activePage.id]
  );

  const generatedCode = useMemo(() => {
    switch (target) {
      case 'json_ir':
        return exportLayoutJson(store.project, pageIds);
      case 'esp_idf':
        return exportEspIdfHeader(store.project, pageIds);
      case 'esphome':
        return exportEspHomeYaml(store.project, pageIds, { gt911YFlip });
      case 'lvgl':
        return exportLvglC(store.project, pageIds);
      case 'adafruit_gfx':
        return exportAdafruitGfx(store.project, pageIds);
      case 'agent_bundle':
        return exportAgentPrompt(store.project, pageIds);
    }
  }, [target, store.project, pageIds, gt911YFlip]);

  useEffect(() => {
    if (!open || !pngCanvasRef.current) return;
    rasterizePageToCanvas(store.activePage, pngCanvasRef.current);
  }, [open, store.activePage, target]);

  if (!open) return null;

  const activeMeta = TARGET_TABS.find((t) => t.id === target) ?? TARGET_TABS[0];

  const currentPiConfig = () => {
    const cfg = { baseUrl: piBaseUrl, token: piToken };
    savePiConfig(cfg);
    return cfg;
  };

  const handleCopy = async () => {
    try {
      await navigator.clipboard.writeText(generatedCode);
      setCopied(true);
      window.setTimeout(() => setCopied(false), 1800);
    } catch {
      // Clipboard fallback ignored
    }
  };

  const handleDownloadCode = () => {
    const blob = new Blob([generatedCode], { type: 'text/plain;charset=utf-8' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = activeMeta.filename;
    a.click();
    URL.revokeObjectURL(url);
  };

  const handleDownloadPng = () => {
    const canvas = pngCanvasRef.current;
    if (!canvas) return;
    rasterizePageToCanvas(store.activePage, canvas);
    const url = canvas.toDataURL('image/png');
    const a = document.createElement('a');
    a.href = url;
    a.download = `${store.activePage.id}_${store.activePage.width}x${store.activePage.height}.png`;
    a.click();
  };

  const handleTestPi = async () => {
    setPiBusy(true);
    setPiError(false);
    setPiStatus('連線測試中...');
    try {
      const info = await checkPiConnection(currentPiConfig());
      setPiStatus(
        `已連線（${info.timezone ?? 'UTC'} · ${info.locale ?? 'zh-TW'} · ${info.memos_count} 則備忘）`
      );
    } catch (err) {
      setPiError(true);
      setPiStatus(`連線失敗：${err instanceof Error ? err.message : '無法存取 Pi'}`);
    } finally {
      setPiBusy(false);
    }
  };

  const handlePushSleepImage = async () => {
    const canvas = pngCanvasRef.current;
    if (!canvas) return;
    setPiBusy(true);
    setPiError(false);
    setPiStatus('正在推送 480×800 休眠圖...');
    try {
      rasterizePageToCanvas(store.activePage, canvas);
      const res = await pushCanvasAsSleepImage(currentPiConfig(), canvas, {
        fit: 'contain',
        usbPush,
      });
      setPiStatus(
        res.usb_pushed
          ? '已更新 Pi 休眠圖並透過 USB 推送至實機'
          : '已更新 Pi 休眠圖（下次同步自動生效）'
      );
    } catch (err) {
      setPiError(true);
      setPiStatus(`推送失敗：${err instanceof Error ? err.message : '上傳錯誤'}`);
    } finally {
      setPiBusy(false);
    }
  };

  const handleSaveProjectPi = async () => {
    setPiBusy(true);
    setPiError(false);
    setPiStatus('正在儲存專案至 Pi...');
    try {
      const res = await saveProjectToPi(currentPiConfig(), store.project);
      setPiStatus(`已儲存專案至 Pi（共 ${res.pages} 頁）`);
    } catch (err) {
      setPiError(true);
      setPiStatus(`儲存失敗：${err instanceof Error ? err.message : '儲存錯誤'}`);
    } finally {
      setPiBusy(false);
    }
  };

  const handleLoadProjectPi = async () => {
    setPiBusy(true);
    setPiError(false);
    setPiStatus('正在從 Pi 載入專案...');
    try {
      const jsonText = await loadProjectFromPi(currentPiConfig());
      store.importProjectJson(jsonText);
      setPiStatus('已從 Pi 還原專案版面');
    } catch (err) {
      setPiError(true);
      setPiStatus(`載入失敗：${err instanceof Error ? err.message : '讀取錯誤'}`);
    } finally {
      setPiBusy(false);
    }
  };

  return (
    <div
      role="dialog"
      aria-modal="true"
      aria-label={ZH_TW.exportModal.title}
      className="fixed inset-0 z-50 bg-slate-900/50 backdrop-blur-[2px] flex items-center justify-center p-4"
    >
      <div className="bg-white border border-slate-200 rounded-xl shadow-2xl w-full max-w-[1120px] h-[86vh] flex flex-col overflow-hidden">
        {/* Header */}
        <div className="px-5 py-3.5 border-b border-slate-200 flex items-center justify-between bg-slate-50/80">
          <div>
            <h2 className="text-base font-extrabold text-slate-900">
              {ZH_TW.exportModal.title}
            </h2>
            <p className="text-xs text-slate-500 mt-0.5">
              單一真理來源 Layout JSON IR · 自由切換 6 種嵌入式繪圖框架、原生 {store.activePage.width}×{store.activePage.height} PNG 藍圖與樹莓派實機同步
            </p>
          </div>
          <button
            type="button"
            onClick={onClose}
            aria-label="關閉匯出視窗"
            className="p-1.5 rounded-md text-slate-500 hover:bg-slate-200/70 hover:text-slate-900"
          >
            <X size={18} />
          </button>
        </div>

        {/* Format Tabs & Options */}
        <div className="px-5 py-2.5 border-b border-slate-200 flex items-center justify-between gap-3 flex-wrap bg-white">
          <div className="flex items-center gap-1 flex-wrap">
            {TARGET_TABS.map((tab) => (
              <button
                key={tab.id}
                type="button"
                onClick={() => setTarget(tab.id)}
                className={`h-8 px-3 text-xs font-bold rounded-md transition-colors whitespace-nowrap ${
                  target === tab.id
                    ? 'bg-slate-900 text-white'
                    : 'bg-slate-100 text-slate-700 hover:bg-slate-200'
                }`}
              >
                {ZH_TW.exportModal.tabs[tab.id]}
              </button>
            ))}
          </div>

          <div className="flex items-center gap-3">
            <div className="inline-flex bg-slate-100 p-0.5 rounded-md border border-slate-200">
              <button
                type="button"
                onClick={() => setScope('current')}
                className={`h-7 px-2.5 text-xs font-bold rounded ${
                  scope === 'current' ? 'bg-white text-slate-900 shadow-xs' : 'text-slate-600'
                }`}
              >
                {ZH_TW.exportModal.scopeCurrent}
              </button>
              <button
                type="button"
                onClick={() => setScope('all')}
                className={`h-7 px-2.5 text-xs font-bold rounded ${
                  scope === 'all' ? 'bg-white text-slate-900 shadow-xs' : 'text-slate-600'
                }`}
              >
                {ZH_TW.exportModal.scopeAll} ({store.project.pages.length})
              </button>
            </div>

            {target === 'esphome' && (
              <label className="inline-flex items-center gap-1.5 text-xs font-bold text-slate-700 cursor-pointer whitespace-nowrap">
                <input
                  type="checkbox"
                  checked={gt911YFlip}
                  onChange={(e) => setGt911YFlip(e.target.checked)}
                />
                <span>{ZH_TW.exportModal.gt911Flip}</span>
              </label>
            )}
          </div>
        </div>

        {/* Body: Code Preview + Native PNG Raster Preview & Pi Live Bridge */}
        <div className="flex-1 min-h-0 flex overflow-hidden">
          <div className="flex-1 min-w-0 flex flex-col bg-slate-950 text-slate-100">
            <div className="px-4 py-2 border-b border-slate-800 flex items-center justify-between text-xs">
              <span className="font-mono text-slate-300 font-semibold">{activeMeta.filename}</span>
              <span className="font-mono text-slate-400">
                {generatedCode.split('\n').length} 行
              </span>
            </div>
            <pre className="flex-1 overflow-auto p-4 text-xs font-mono leading-relaxed text-slate-200 studio-scroll">
              <code>{generatedCode}</code>
            </pre>
          </div>

          {/* Right Sidebar: PNG Preview + Pi Live Sync */}
          <div className="w-[316px] border-l border-slate-200 bg-slate-50 p-4 flex flex-col gap-3 overflow-y-auto shrink-0 studio-scroll">
            <div className="w-full space-y-1.5">
              <div className="flex items-center justify-between">
                <span className="text-xs font-extrabold text-slate-800">原生像素藍圖 PNG</span>
                <span className="text-[11px] font-mono-tabular text-slate-500">
                  {store.activePage.width}×{store.activePage.height}
                </span>
              </div>
              <p className="text-[11px] text-slate-500 leading-relaxed">
                依當前頁面顯示模式（
                {store.activePage.display_mode === '1bit_dither' ? '1-bit 點陣' : '4 階灰階'}
                ）即時光柵化，可下載或直接推送至樹莓派實機。
              </p>
            </div>

            <div className="p-2 bg-white border border-slate-300 rounded-lg shadow-xs flex items-center justify-center max-h-[240px] w-full overflow-hidden">
              <canvas
                ref={pngCanvasRef}
                data-testid="export-png-preview"
                className="max-w-full max-h-[220px] object-contain border border-slate-900"
                style={{ imageRendering: 'pixelated' }}
              />
            </div>

            <button
              type="button"
              onClick={handleDownloadPng}
              className="w-full h-8 px-3 text-xs font-bold rounded-md border border-slate-300 bg-white hover:bg-slate-100 text-slate-900 inline-flex items-center justify-center gap-1.5"
            >
              <ImageDown size={14} />
              <span>{ZH_TW.exportModal.downloadPng}</span>
            </button>

            {/* Pi Live Integration Card */}
            <div className="border-t border-slate-200 pt-3 space-y-2">
              <div className="flex items-center justify-between">
                <span className="text-xs font-extrabold text-slate-800">直連樹莓派 / 實機同步</span>
                <button
                  type="button"
                  disabled={piBusy}
                  onClick={handleTestPi}
                  className="text-[11px] font-bold text-blue-700 hover:text-blue-900 inline-flex items-center gap-1 disabled:opacity-50"
                >
                  <Wifi size={12} />
                  <span>測試連線</span>
                </button>
              </div>

              <input
                type="text"
                value={piBaseUrl}
                onChange={(e) => setPiBaseUrl(e.target.value)}
                placeholder="Pi 位址（同源留空，如 http://pi:8765）"
                className="w-full h-7 px-2 text-[11px] bg-white border border-slate-300 rounded text-slate-800"
              />
              <input
                type="password"
                value={piToken}
                onChange={(e) => setPiToken(e.target.value)}
                placeholder="STICKY_SYNC_TOKEN（本機可留空）"
                className="w-full h-7 px-2 text-[11px] bg-white border border-slate-300 rounded text-slate-800"
              />

              <label className="inline-flex items-center gap-1.5 text-[11px] font-semibold text-slate-700 cursor-pointer">
                <input
                  type="checkbox"
                  checked={usbPush}
                  onChange={(e) => setUsbPush(e.target.checked)}
                />
                <span>上傳後同時透過 USB 推送至實機</span>
              </label>

              <button
                type="button"
                disabled={piBusy}
                onClick={handlePushSleepImage}
                className="w-full h-8 px-3 text-xs font-bold rounded-md bg-slate-900 hover:bg-slate-800 text-white inline-flex items-center justify-center gap-1.5 disabled:opacity-50"
              >
                <Send size={13} />
                <span>推送畫布為實機休眠圖</span>
              </button>

              <div className="grid grid-cols-2 gap-1.5">
                <button
                  type="button"
                  disabled={piBusy}
                  onClick={handleSaveProjectPi}
                  className="h-7 px-2 text-[11px] font-bold rounded border border-slate-300 bg-white hover:bg-slate-100 text-slate-800 inline-flex items-center justify-center gap-1 disabled:opacity-50"
                >
                  <CloudUpload size={12} />
                  <span>存至 Pi</span>
                </button>
                <button
                  type="button"
                  disabled={piBusy}
                  onClick={handleLoadProjectPi}
                  className="h-7 px-2 text-[11px] font-bold rounded border border-slate-300 bg-white hover:bg-slate-100 text-slate-800 inline-flex items-center justify-center gap-1 disabled:opacity-50"
                >
                  <CloudDownload size={12} />
                  <span>從 Pi 載入</span>
                </button>
              </div>

              {piStatus && (
                <p
                  className={`text-[11px] leading-snug ${
                    piError ? 'text-red-600 font-semibold' : 'text-emerald-700 font-medium'
                  }`}
                >
                  {piStatus}
                </p>
              )}
            </div>
          </div>
        </div>

        {/* Footer Actions */}
        <div className="px-5 py-3 border-t border-slate-200 bg-white flex items-center justify-between gap-2">
          <a
            href="https://buymeacoffee.com/taurus.lhw"
            target="_blank"
            rel="noopener noreferrer"
            className="h-8 px-3 text-xs font-bold rounded-md bg-[#FFDD00] hover:bg-[#f2d000] text-slate-900 border border-amber-400 inline-flex items-center gap-1.5"
          >
            <Coffee size={13} />
            <span>覺得好用？請作者喝杯咖啡 (Taurus x LHW)</span>
          </a>
          <div className="flex items-center gap-2">
          <button
            type="button"
            onClick={handleCopy}
            className="h-9 px-4 text-xs font-bold rounded-md border border-slate-300 bg-white hover:bg-slate-50 text-slate-800 inline-flex items-center gap-1.5"
          >
            {copied ? <Check size={14} className="text-emerald-600" /> : <Copy size={14} />}
            <span>{copied ? ZH_TW.exportModal.copied : ZH_TW.exportModal.copyCode}</span>
          </button>
          <button
            type="button"
            onClick={handleDownloadCode}
            className="h-9 px-4 text-xs font-bold rounded-md bg-blue-700 hover:bg-blue-800 text-white inline-flex items-center gap-1.5"
          >
            <Download size={14} />
            <span>{ZH_TW.exportModal.downloadFile}</span>
          </button>
          </div>
        </div>
      </div>
    </div>
  );
};
