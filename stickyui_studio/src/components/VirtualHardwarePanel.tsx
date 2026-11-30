import React, { useCallback, useEffect, useState } from 'react';
import {
  BatteryCharging,
  Cpu,
  Globe,
  Mic,
  Moon,
  MoreHorizontal,
  PenTool,
  Power,
  Send,
  Sun,
  Thermometer,
  RefreshCw,
  Usb,
  Wifi,
} from 'lucide-react';
import { StudioStore } from '../store/useStudioStore';
import { FirmwareSlot } from '../utils/firmwareCore';
import { fetchPiLiveSimulatorState, loadPiConfig, savePiConfig } from '../utils/piBridge';

interface VirtualHardwarePanelProps {
  store: StudioStore;
}

const SLOTS: { id: FirmwareSlot; label: string; sub: string }[] = [
  { id: 'ota_0', label: 'ota_0 看板', sub: '時鐘/股市/USB' },
  { id: 'ota_1', label: 'ota_1 智慧', sub: '語音/HA 6家電' },
  { id: 'ota_2', label: 'ota_2 閱讀', sub: 'CrossPoint書櫃' },
];

const QUICK_VOICE_CMDS = [
  '打開客廳檯燈',
  '關閉全部家電',
  '開啟循環扇',
  '播放音樂',
  '記一下明天十點開會',
];

export const VirtualHardwarePanel: React.FC<VirtualHardwarePanelProps> = ({ store }) => {
  const { firmwareSim: sim, dispatchFirmware } = store;
  const [voiceInput, setVoiceInput] = useState('');
  const [piBaseUrl, setPiBaseUrl] = useState<string>(() => loadPiConfig().baseUrl);
  const [piToken, setPiToken] = useState<string>(() => loadPiConfig().token);
  const [piAutoRefresh, setPiAutoRefresh] = useState<boolean>(false);
  const [piSyncing, setPiSyncing] = useState<boolean>(false);
  const [piMsg, setPiMsg] = useState<string>('');
  const [piErr, setPiErr] = useState<boolean>(false);

  const handleSyncPiNow = useCallback(async () => {
    const cfg = { baseUrl: piBaseUrl, token: piToken };
    savePiConfig(cfg);
    setPiSyncing(true);
    setPiErr(false);
    try {
      const payload = await fetchPiLiveSimulatorState(cfg);
      dispatchFirmware({ type: 'SYNC_FROM_PI', payload });
      const pagesN = payload.stockPages?.length ?? 0;
      const memosN = payload.memos?.length ?? 0;
      const tempTxt =
        payload.outdoorMin !== undefined && payload.outdoorMax !== undefined
          ? ` · ${payload.outdoorMin}°–${payload.outdoorMax}°C`
          : '';
      setPiMsg(`已同步（${pagesN} 頁股市 · ${memosN} 則備忘${tempTxt}）`);
    } catch (err) {
      setPiErr(true);
      setPiMsg(`同步失敗：${err instanceof Error ? err.message : '無法連線 Pi'}`);
    } finally {
      setPiSyncing(false);
    }
  }, [piBaseUrl, piToken, dispatchFirmware]);

  useEffect(() => {
    if (!piAutoRefresh) return;
    void handleSyncPiNow();
    const timer = window.setInterval(() => {
      void handleSyncPiNow();
    }, 30000);
    return () => window.clearInterval(timer);
  }, [piAutoRefresh, handleSyncPiNow]);

  const handleVoiceSubmit = (e: React.FormEvent) => {
    e.preventDefault();
    if (!voiceInput.trim()) return;
    dispatchFirmware({ type: 'VOICE_SEND_COMMAND', text: voiceInput.trim() });
    setVoiceInput('');
  };

  return (
    <aside
      data-testid="virtual-hardware-panel"
      className="w-[300px] bg-white border-l border-slate-200 flex flex-col shrink-0 overflow-y-auto studio-scroll"
    >
      {/* Header */}
      <div className="p-3.5 border-b border-slate-200 bg-slate-900 text-white space-y-1">
        <div className="flex items-center justify-between">
          <div className="flex items-center gap-1.5 text-xs font-extrabold tracking-wide">
            <Cpu size={14} />
            <span>reTerminal Sticky v2 實機模擬</span>
          </div>
          <span className="text-[10px] font-mono bg-white/15 px-1.5 py-0.5 rounded">
            {sim.slot}
          </span>
        </div>
        <p className="text-[11px] text-slate-300 leading-snug">
          完整還原四系統切換、實體三鍵長短按、農曆星象、HA 二層細調與 NVS 雙語狀態。
        </p>
      </div>

      {/* Raspberry Pi Live Data Sync */}
      <div className="p-3 border-b border-slate-200 bg-slate-50/70 space-y-2">
        <div className="flex items-center justify-between">
          <div className="flex items-center gap-1.5 text-[11px] font-extrabold text-slate-700 uppercase">
            <Wifi size={12} className={sim.piSyncMeta ? 'text-emerald-600' : 'text-slate-400'} />
            <span>樹莓派即時資料 (Live Pi)</span>
          </div>
          <span
            className={`text-[10px] font-mono px-1.5 py-0.5 rounded ${
              sim.piSyncMeta
                ? 'bg-emerald-100 text-emerald-800 font-bold'
                : 'bg-slate-200 text-slate-600'
            }`}
          >
            {sim.piSyncMeta ? sim.piSyncMeta.syncedAt : '離線模擬'}
          </span>
        </div>

        <div className="space-y-1.5">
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
        </div>

        <div className="flex items-center justify-between gap-2">
          <label className="inline-flex items-center gap-1.5 text-[11px] font-semibold text-slate-700 cursor-pointer">
            <input
              type="checkbox"
              checked={piAutoRefresh}
              onChange={(e) => setPiAutoRefresh(e.target.checked)}
            />
            <span>每 30 秒自動更新</span>
          </label>
          <button
            type="button"
            disabled={piSyncing}
            onClick={() => void handleSyncPiNow()}
            className="h-7 px-2.5 text-[11px] font-bold rounded bg-slate-900 hover:bg-slate-800 text-white inline-flex items-center gap-1 disabled:opacity-50"
          >
            <RefreshCw size={11} className={piSyncing ? 'animate-spin' : ''} />
            <span>{piSyncing ? '同步中' : '立即同步'}</span>
          </button>
        </div>

        {piMsg && (
          <p className={`text-[10.5px] leading-snug ${piErr ? 'text-red-600 font-semibold' : 'text-emerald-700 font-medium'}`}>
            {piMsg}
          </p>
        )}
      </div>

      {/* Quad-Boot Partition Switcher */}
      <div className="p-3 border-b border-slate-200 space-y-2">
        <div className="text-[11px] font-extrabold text-slate-700 uppercase">
          三系統開機分區 (Tri-Boot)
        </div>
        <div className="grid grid-cols-2 gap-1.5">
          {SLOTS.map((s) => (
            <button
              key={s.id}
              type="button"
              data-testid={`sim-boot-${s.id}`}
              onClick={() => dispatchFirmware({ type: 'BOOT_SLOT', slot: s.id })}
              className={`p-2 rounded-lg border text-left transition-colors ${
                sim.slot === s.id
                  ? 'bg-slate-900 border-slate-900 text-white'
                  : 'bg-white border-slate-200 hover:border-blue-500 text-slate-800'
              }`}
            >
              <div className="text-xs font-extrabold">{s.label}</div>
              <div className={`text-[10px] ${sim.slot === s.id ? 'text-slate-300' : 'text-slate-500'}`}>
                {s.sub}
              </div>
            </button>
          ))}
        </div>

        {/* Quick System Overlays */}
        <div className="grid grid-cols-2 gap-1.5 pt-1">
          <button
            type="button"
            data-testid="sim-panel-menu-btn"
            onClick={() => dispatchFirmware({ type: 'TOGGLE_MENU' })}
            className="h-8 rounded-md border border-slate-300 bg-slate-50 hover:bg-slate-100 text-xs font-bold text-slate-800 flex items-center justify-center gap-1"
          >
            <MoreHorizontal size={13} />
            <span>系統選單</span>
          </button>
          <button
            type="button"
            data-testid="sim-panel-sleep-btn"
            onClick={() =>
              dispatchFirmware(sim.sleeping ? { type: 'WAKE_FROM_SLEEP' } : { type: 'ENTER_SLEEP' })
            }
            className={`h-8 rounded-md border text-xs font-bold flex items-center justify-center gap-1 ${
              sim.sleeping
                ? 'bg-blue-700 border-blue-700 text-white'
                : 'bg-slate-50 border-slate-300 hover:bg-slate-100 text-slate-800'
            }`}
          >
            <Power size={13} />
            <span>{sim.sleeping ? '喚醒螢幕' : '待機休眠'}</span>
          </button>
        </div>
      </div>

      {/* Physical Side Keys (Short + Medium/Long Hold) */}
      <div className="p-3 border-b border-slate-200 space-y-2">
        <div className="text-[11px] font-extrabold text-slate-700 uppercase">
          右側實體三鍵（短按 / 長按）
        </div>
        <div className="grid grid-cols-3 gap-1.5">
          <button
            type="button"
            data-testid="sim-key-ok-short"
            onClick={() => dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_OK', hold: 'short' })}
            className="h-8 rounded bg-slate-700 hover:bg-slate-800 text-white text-[11px] font-bold"
          >
            OK 短按
          </button>
          <button
            type="button"
            data-testid="sim-key-up-short"
            onClick={() => dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_UP', hold: 'short' })}
            className="h-8 rounded border border-slate-300 bg-white hover:bg-slate-100 text-slate-800 text-[11px] font-bold"
          >
            UP 上鍵
          </button>
          <button
            type="button"
            data-testid="sim-key-down-short"
            onClick={() => dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_DOWN', hold: 'short' })}
            className="h-8 rounded border border-slate-300 bg-white hover:bg-slate-100 text-slate-800 text-[11px] font-bold"
          >
            DOWN 下鍵
          </button>
        </div>
        <div className="grid grid-cols-2 gap-1.5">
          <button
            type="button"
            data-testid="sim-key-ok-medium"
            onClick={() => dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_OK', hold: 'medium' })}
            className="h-7 rounded border border-slate-300 bg-slate-50 hover:bg-slate-100 text-[11px] font-bold text-slate-700"
          >
            中按 OK (開選單)
          </button>
          <button
            type="button"
            data-testid="sim-key-ok-long"
            onClick={() => dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_OK', hold: 'long' })}
            className="h-7 rounded border border-slate-300 bg-slate-50 hover:bg-slate-100 text-[11px] font-bold text-slate-700"
          >
            長按 OK (休眠)
          </button>
        </div>
      </div>

      {/* Simulated Voice Command Input */}
      <div className="p-3 border-b border-slate-200 space-y-2">
        <div className="text-[11px] font-extrabold text-slate-700 uppercase flex items-center gap-1">
          <Mic size={12} />
          <span>語音指令與備忘錄模擬</span>
        </div>
        <form onSubmit={handleVoiceSubmit} className="flex gap-1.5">
          <input
            type="text"
            data-testid="sim-voice-input"
            value={voiceInput}
            onChange={(e) => setVoiceInput(e.target.value)}
            placeholder="輸入語音指令，例如打開客廳檯燈..."
            className="flex-1 min-w-0 h-8 px-2 text-xs border border-slate-300 rounded-md focus:outline-none focus:ring-2 focus:ring-blue-600/30"
          />
          <button
            type="submit"
            data-testid="sim-voice-send-btn"
            aria-label="送出語音指令"
            className="h-8 w-8 rounded-md bg-blue-700 hover:bg-blue-800 text-white flex items-center justify-center shrink-0"
          >
            <Send size={13} />
          </button>
        </form>
        <div className="flex flex-wrap gap-1">
          {QUICK_VOICE_CMDS.map((cmd) => (
            <button
              key={cmd}
              type="button"
              onClick={() => dispatchFirmware({ type: 'VOICE_SEND_COMMAND', text: cmd })}
              className="px-2 py-1 text-[10px] font-bold rounded bg-slate-100 hover:bg-blue-50 hover:text-blue-800 text-slate-700"
            >
              {cmd}
            </button>
          ))}
        </div>
      </div>

      {/* Bilingual NVS & Clock Time Presets */}
      <div className="p-3 border-b border-slate-200 space-y-2.5">
        <div className="text-[11px] font-extrabold text-slate-700 uppercase flex items-center gap-1">
          <Globe size={12} />
          <span>NVS 系統參數與時間模擬</span>
        </div>

        {/* Live Bilingual Toggle */}
        <div className="grid grid-cols-2 gap-1.5">
          <button
            type="button"
            data-testid="sim-locale-zhtw"
            onClick={() => dispatchFirmware({ type: 'UPDATE_NVS', patch: { locale: 'zh-TW' } })}
            className={`h-7 text-xs font-bold rounded border ${
              sim.nvs.locale === 'zh-TW'
                ? 'bg-slate-900 border-slate-900 text-white'
                : 'bg-white border-slate-300 text-slate-700'
            }`}
          >
            繁體中文 zh-TW
          </button>
          <button
            type="button"
            data-testid="sim-locale-enus"
            onClick={() => dispatchFirmware({ type: 'UPDATE_NVS', patch: { locale: 'en-US' } })}
            className={`h-7 text-xs font-bold rounded border ${
              sim.nvs.locale === 'en-US'
                ? 'bg-slate-900 border-slate-900 text-white'
                : 'bg-white border-slate-300 text-slate-700'
            }`}
          >
            English en-US
          </button>
        </div>

        {/* Day/Night Sky Arch Time Presets */}
        <div className="grid grid-cols-3 gap-1">
          {[
            { label: '上午 10:25', iso: '2026-10-10T10:25:00+08:00', icon: <Sun size={11} /> },
            { label: '黃昏 17:15', iso: '2026-10-10T17:15:00+08:00', icon: <Sun size={11} /> },
            { label: '深夜 22:30', iso: '2026-10-10T22:30:00+08:00', icon: <Moon size={11} /> },
          ].map((preset) => (
            <button
              key={preset.iso}
              type="button"
              onClick={() => dispatchFirmware({ type: 'UPDATE_SENSORS', patch: { simDateIso: preset.iso } })}
              className={`h-7 px-1 text-[10px] font-bold rounded border flex items-center justify-center gap-0.5 ${
                sim.simDateIso === preset.iso
                  ? 'bg-blue-50 border-blue-500 text-blue-900'
                  : 'bg-white border-slate-200 text-slate-700'
              }`}
            >
              {preset.icon}
              <span>{preset.label}</span>
            </button>
          ))}
        </div>

        <div className="flex items-center justify-between text-xs font-bold text-slate-700">
          <span>休眠風格</span>
          <div className="inline-flex border border-slate-300 rounded overflow-hidden">
            <button
              type="button"
              onClick={() => dispatchFirmware({ type: 'UPDATE_NVS', patch: { sleepStyle: 'calendar' } })}
              className={`px-2 py-1 text-[10px] font-bold ${
                sim.nvs.sleepStyle === 'calendar' ? 'bg-slate-900 text-white' : 'bg-white text-slate-600'
              }`}
            >
              萬年曆
            </button>
            <button
              type="button"
              onClick={() => dispatchFirmware({ type: 'UPDATE_NVS', patch: { sleepStyle: 'custom_image' } })}
              className={`px-2 py-1 text-[10px] font-bold ${
                sim.nvs.sleepStyle === 'custom_image' ? 'bg-slate-900 text-white' : 'bg-white text-slate-600'
              }`}
            >
              自訂圖
            </button>
          </div>
        </div>
      </div>

      {/* Virtual Hardware Sensors (Battery + SHT4x) */}
      <div className="p-3 border-b border-slate-200 space-y-2.5">
        <div className="text-[11px] font-extrabold text-slate-700 uppercase flex items-center gap-1">
          <Thermometer size={12} />
          <span>虛擬感測器 (電池 / SHT4x)</span>
        </div>

        <label className="block space-y-1">
          <div className="flex justify-between text-[11px] font-bold text-slate-600">
            <span>電量</span>
            <span className="font-mono-tabular">{sim.batteryPct}%</span>
          </div>
          <input
            type="range"
            min={5}
            max={100}
            value={sim.batteryPct}
            onChange={(e) =>
              dispatchFirmware({ type: 'UPDATE_SENSORS', patch: { batteryPct: Number(e.target.value) } })
            }
            className="w-full"
          />
        </label>

        <div className="grid grid-cols-2 gap-2">
          <label className="flex items-center gap-1.5 text-[11px] font-bold text-slate-700 cursor-pointer">
            <input
              type="checkbox"
              checked={sim.charging}
              onChange={(e) =>
                dispatchFirmware({ type: 'UPDATE_SENSORS', patch: { charging: e.target.checked } })
              }
            />
            <BatteryCharging size={12} />
            <span>充電中</span>
          </label>
          <label className="flex items-center gap-1.5 text-[11px] font-bold text-slate-700 cursor-pointer">
            <input
              type="checkbox"
              checked={sim.usbPower}
              onChange={(e) =>
                dispatchFirmware({ type: 'UPDATE_SENSORS', patch: { usbPower: e.target.checked } })
              }
            />
            <Usb size={12} />
            <span>USB 供電</span>
          </label>
        </div>

        <div className="grid grid-cols-2 gap-2">
          <label className="space-y-1">
            <div className="flex justify-between text-[10px] font-bold text-slate-600">
              <span>室內溫度</span>
              <span className="font-mono-tabular">{sim.indoorTemp.toFixed(1)}°C</span>
            </div>
            <input
              type="range"
              min={15}
              max={35}
              step={0.5}
              value={sim.indoorTemp}
              onChange={(e) =>
                dispatchFirmware({ type: 'UPDATE_SENSORS', patch: { indoorTemp: Number(e.target.value) } })
              }
              className="w-full"
            />
          </label>
          <label className="space-y-1">
            <div className="flex justify-between text-[10px] font-bold text-slate-600">
              <span>室內濕度</span>
              <span className="font-mono-tabular">{sim.indoorHum}%</span>
            </div>
            <input
              type="range"
              min={20}
              max={90}
              value={sim.indoorHum}
              onChange={(e) =>
                dispatchFirmware({ type: 'UPDATE_SENSORS', patch: { indoorHum: Number(e.target.value) } })
              }
              className="w-full"
            />
          </label>
        </div>
      </div>

      {/* Jump to Editable Template in Design Mode */}
      <div className="p-3 mt-auto">
        <button
          type="button"
          data-testid="sim-edit-matching-page"
          onClick={() => store.openMatchingDesignPageFromSim()}
          className="w-full h-9 rounded-lg border border-blue-300 bg-blue-50 hover:bg-blue-100 text-blue-900 text-xs font-extrabold flex items-center justify-center gap-1.5"
        >
          <PenTool size={13} />
          <span>在設計模式編輯此系統版面</span>
        </button>
      </div>
    </aside>
  );
};
