import React, { useState } from 'react';
import {
  BatteryCharging,
  Cpu,
  Globe,
  Mic,
  Moon,
  MoreHorizontal,
  PanelRightClose,
  PenTool,
  Pin,
  Power,
  Send,
  SlidersHorizontal,
  Sun,
  Thermometer,
  Usb,
} from 'lucide-react';
import { StudioStore } from '../store/useStudioStore';
import { FirmwareSlot } from '../utils/firmwareCore';

interface VirtualHardwarePanelProps {
  store: StudioStore;
  pinned?: boolean;
  onTogglePin?: () => void;
}

type HardwareTab = 'controls' | 'voice_env' | 'prefs';

const SLOTS: { id: FirmwareSlot; label: string; sub: string }[] = [
  { id: 'ota_0', label: 'ota_0 看板', sub: '時鐘 · 股市 · 設定' },
  { id: 'ota_1', label: 'ota_1 智慧', sub: 'AI 語音 · HA 家電' },
  { id: 'ota_2', label: 'ota_2 閱讀', sub: '電子書櫃 · 閱讀' },
  { id: 'ota_3', label: 'ota_3 副屏', sub: 'USB 921600' },
];

const QUICK_VOICE_CMDS = [
  '打開客廳檯燈',
  '關閉全部家電',
  '開啟循環扇',
  '記一下明天十點開會',
];

export const VirtualHardwarePanel: React.FC<VirtualHardwarePanelProps> = ({
  store,
  pinned = true,
  onTogglePin,
}) => {
  const { firmwareSim: sim, dispatchFirmware } = store;
  const [tab, setTab] = useState<HardwareTab>('controls');
  const [voiceInput, setVoiceInput] = useState('');

  const handleVoiceSubmit = (e: React.FormEvent) => {
    e.preventDefault();
    if (!voiceInput.trim()) return;
    dispatchFirmware({ type: 'VOICE_SEND_COMMAND', text: voiceInput.trim() });
    setVoiceInput('');
  };

  return (
    <aside
      data-testid="virtual-hardware-panel"
      className="w-[300px] h-full bg-white border-l border-slate-200 flex flex-col shrink-0 select-none"
    >
      {/* Clean Compact Header */}
      <div className="px-4 py-3 border-b border-slate-200 bg-slate-50/90 flex items-center justify-between gap-2">
        <div className="flex items-center gap-2 min-w-0">
          <div className="w-6 h-6 rounded-md bg-slate-900 text-white flex items-center justify-center shrink-0">
            <Cpu size={13} />
          </div>
          <div className="min-w-0">
            <div className="text-xs font-extrabold text-slate-900 truncate">
              Sticky v2.6 模擬器
            </div>
            <div className="text-[10px] font-mono text-slate-500">
              目前分區：{sim.slot}
            </div>
          </div>
        </div>

        {onTogglePin && (
          <button
            type="button"
            onClick={onTogglePin}
            title={pinned ? '收合右側面板' : '釘選右側面板'}
            className="h-7 w-7 rounded-md border border-slate-200 bg-white hover:bg-slate-100 text-slate-600 flex items-center justify-center shrink-0"
          >
            {pinned ? <PanelRightClose size={14} /> : <Pin size={13} />}
          </button>
        )}
      </div>

      {/* 3 Spacious Tabs: 操作 / 語音環境 / 偏好 */}
      <div className="grid grid-cols-3 border-b border-slate-200 bg-slate-50/60 p-1.5 gap-1">
        {(
          [
            { id: 'controls', label: '操作', icon: <Cpu size={12} /> },
            { id: 'voice_env', label: '語音環境', icon: <Mic size={12} /> },
            { id: 'prefs', label: '偏好', icon: <SlidersHorizontal size={12} /> },
          ] as { id: HardwareTab; label: string; icon: React.ReactNode }[]
        ).map((item) => (
          <button
            key={item.id}
            type="button"
            data-testid={`sim-tab-${item.id}`}
            onClick={() => setTab(item.id)}
            className={`h-8 text-xs font-bold rounded-md flex items-center justify-center gap-1 transition-colors ${
              tab === item.id
                ? 'bg-white text-slate-900 shadow-xs border border-slate-200'
                : 'text-slate-500 hover:text-slate-900'
            }`}
          >
            {item.icon}
            <span>{item.label}</span>
          </button>
        ))}
      </div>

      {/* Tab Content */}
      <div className="flex-1 overflow-y-auto studio-scroll p-4 space-y-5">
        {tab === 'controls' && (
          <>
            {/* Quad-Boot Partition Switcher */}
            <section className="space-y-2.5">
              <div className="text-xs font-extrabold text-slate-800">
                四系統分區切換
              </div>
              <div className="grid grid-cols-2 gap-2">
                {SLOTS.map((s) => (
                  <button
                    key={s.id}
                    type="button"
                    data-testid={`sim-boot-${s.id}`}
                    onClick={() => dispatchFirmware({ type: 'BOOT_SLOT', slot: s.id })}
                    className={`p-2.5 rounded-lg border text-left transition-colors ${
                      sim.slot === s.id
                        ? 'bg-slate-900 border-slate-900 text-white shadow-xs'
                        : 'bg-white border-slate-200 hover:border-slate-400 text-slate-800'
                    }`}
                  >
                    <div className="text-xs font-extrabold">{s.label}</div>
                    <div
                      className={`text-[11px] mt-0.5 ${
                        sim.slot === s.id ? 'text-slate-300' : 'text-slate-500'
                      }`}
                    >
                      {s.sub}
                    </div>
                  </button>
                ))}
              </div>
            </section>

            {/* Physical Side Keys */}
            <section className="space-y-2.5 pt-1 border-t border-slate-100">
              <div className="text-xs font-extrabold text-slate-800">
                右側實體三鍵
              </div>
              <div className="grid grid-cols-3 gap-2">
                <button
                  type="button"
                  data-testid="sim-key-ok-short"
                  onClick={() => dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_OK', hold: 'short' })}
                  className="h-9 rounded-lg bg-slate-800 hover:bg-slate-900 text-white text-xs font-bold"
                >
                  OK
                </button>
                <button
                  type="button"
                  data-testid="sim-key-up-short"
                  onClick={() => dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_UP', hold: 'short' })}
                  className="h-9 rounded-lg border border-slate-300 bg-white hover:bg-slate-50 text-slate-800 text-xs font-bold"
                >
                  UP 上鍵
                </button>
                <button
                  type="button"
                  data-testid="sim-key-down-short"
                  onClick={() => dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_DOWN', hold: 'short' })}
                  className="h-9 rounded-lg border border-slate-300 bg-white hover:bg-slate-50 text-slate-800 text-xs font-bold"
                >
                  DOWN
                </button>
              </div>
              <div className="grid grid-cols-2 gap-2">
                <button
                  type="button"
                  data-testid="sim-key-ok-medium"
                  onClick={() => dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_OK', hold: 'medium' })}
                  className="h-8 rounded-lg border border-slate-200 bg-slate-50 hover:bg-slate-100 text-xs font-bold text-slate-700"
                >
                  中按 OK 選單
                </button>
                <button
                  type="button"
                  data-testid="sim-key-ok-long"
                  onClick={() => dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_OK', hold: 'long' })}
                  className="h-8 rounded-lg border border-slate-200 bg-slate-50 hover:bg-slate-100 text-xs font-bold text-slate-700"
                >
                  長按 OK 休眠
                </button>
              </div>
            </section>

            {/* Quick System Overlays */}
            <section className="space-y-2.5 pt-1 border-t border-slate-100">
              <div className="text-xs font-extrabold text-slate-800">
                系統快捷疊層
              </div>
              <div className="grid grid-cols-2 gap-2">
                <button
                  type="button"
                  data-testid="sim-panel-menu-btn"
                  onClick={() => dispatchFirmware({ type: 'TOGGLE_MENU' })}
                  className={`h-9 rounded-lg border text-xs font-bold flex items-center justify-center gap-1.5 ${
                    sim.menuOpen
                      ? 'bg-slate-900 border-slate-900 text-white'
                      : 'bg-white border-slate-200 hover:bg-slate-50 text-slate-800'
                  }`}
                >
                  <MoreHorizontal size={14} />
                  <span>系統選單</span>
                </button>
                <button
                  type="button"
                  data-testid="sim-panel-sleep-btn"
                  onClick={() =>
                    dispatchFirmware(sim.sleeping ? { type: 'WAKE_FROM_SLEEP' } : { type: 'ENTER_SLEEP' })
                  }
                  className={`h-9 rounded-lg border text-xs font-bold flex items-center justify-center gap-1.5 ${
                    sim.sleeping
                      ? 'bg-blue-700 border-blue-700 text-white'
                      : 'bg-white border-slate-200 hover:bg-slate-50 text-slate-800'
                  }`}
                >
                  <Power size={14} />
                  <span>{sim.sleeping ? '喚醒螢幕' : '萬年曆休眠'}</span>
                </button>
              </div>
            </section>
          </>
        )}

        {tab === 'voice_env' && (
          <>
            {/* Voice Command Input */}
            <section className="space-y-2.5">
              <div className="text-xs font-extrabold text-slate-800 flex items-center gap-1.5">
                <Mic size={13} />
                <span>模擬語音指令</span>
              </div>
              <form onSubmit={handleVoiceSubmit} className="flex gap-1.5">
                <input
                  type="text"
                  data-testid="sim-voice-input"
                  value={voiceInput}
                  onChange={(e) => setVoiceInput(e.target.value)}
                  placeholder="例如：打開客廳檯燈..."
                  className="flex-1 min-w-0 h-9 px-2.5 text-xs border border-slate-300 rounded-lg focus:outline-none focus:ring-2 focus:ring-blue-600/25"
                />
                <button
                  type="submit"
                  data-testid="sim-voice-send-btn"
                  aria-label="送出語音指令"
                  className="h-9 w-9 rounded-lg bg-blue-700 hover:bg-blue-800 text-white flex items-center justify-center shrink-0"
                >
                  <Send size={14} />
                </button>
              </form>
              <div className="flex flex-wrap gap-1.5">
                {QUICK_VOICE_CMDS.map((cmd) => (
                  <button
                    key={cmd}
                    type="button"
                    onClick={() => dispatchFirmware({ type: 'VOICE_SEND_COMMAND', text: cmd })}
                    className="px-2.5 py-1.5 text-[11px] font-bold rounded-md bg-slate-100 hover:bg-blue-50 hover:text-blue-800 text-slate-700 transition-colors"
                  >
                    {cmd}
                  </button>
                ))}
              </div>
            </section>

            {/* Sky Arch Time of Day */}
            <section className="space-y-2.5 pt-2 border-t border-slate-100">
              <div className="text-xs font-extrabold text-slate-800">
                星象弧時段模擬
              </div>
              <div className="grid grid-cols-3 gap-1.5">
                {[
                  { label: '10:25', iso: '2026-10-10T10:25:00+08:00', icon: <Sun size={12} /> },
                  { label: '17:15', iso: '2026-10-10T17:15:00+08:00', icon: <Sun size={12} /> },
                  { label: '22:30', iso: '2026-10-10T22:30:00+08:00', icon: <Moon size={12} /> },
                ].map((preset) => (
                  <button
                    key={preset.iso}
                    type="button"
                    onClick={() => dispatchFirmware({ type: 'UPDATE_SENSORS', patch: { simDateIso: preset.iso } })}
                    className={`h-8 px-1.5 text-xs font-bold rounded-lg border flex items-center justify-center gap-1 ${
                      sim.simDateIso === preset.iso
                        ? 'bg-slate-900 border-slate-900 text-white'
                        : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
                    }`}
                  >
                    {preset.icon}
                    <span>{preset.label}</span>
                  </button>
                ))}
              </div>
            </section>

            {/* Battery & SHT4x Sensors */}
            <section className="space-y-3 pt-2 border-t border-slate-100">
              <div className="text-xs font-extrabold text-slate-800 flex items-center gap-1.5">
                <Thermometer size={13} />
                <span>電池與 SHT4x 感測器</span>
              </div>

              <label className="block space-y-1.5">
                <div className="flex justify-between text-xs font-bold text-slate-600">
                  <span>剩餘電量</span>
                  <span className="font-mono-tabular text-slate-900">{sim.batteryPct}%</span>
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
                <label className="flex items-center gap-2 text-xs font-bold text-slate-700 cursor-pointer p-2 rounded-lg border border-slate-200 bg-slate-50/60">
                  <input
                    type="checkbox"
                    checked={sim.charging}
                    onChange={(e) =>
                      dispatchFirmware({ type: 'UPDATE_SENSORS', patch: { charging: e.target.checked } })
                    }
                  />
                  <BatteryCharging size={13} />
                  <span>充電中</span>
                </label>
                <label className="flex items-center gap-2 text-xs font-bold text-slate-700 cursor-pointer p-2 rounded-lg border border-slate-200 bg-slate-50/60">
                  <input
                    type="checkbox"
                    checked={sim.usbPower}
                    onChange={(e) =>
                      dispatchFirmware({ type: 'UPDATE_SENSORS', patch: { usbPower: e.target.checked } })
                    }
                  />
                  <Usb size={13} />
                  <span>USB 供電</span>
                </label>
              </div>

              <div className="grid grid-cols-2 gap-3">
                <label className="space-y-1">
                  <div className="flex justify-between text-[11px] font-bold text-slate-600">
                    <span>室內溫度</span>
                    <span className="font-mono-tabular text-slate-900">{sim.indoorTemp.toFixed(1)}°C</span>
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
                  <div className="flex justify-between text-[11px] font-bold text-slate-600">
                    <span>室內濕度</span>
                    <span className="font-mono-tabular text-slate-900">{sim.indoorHum}%</span>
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
            </section>
          </>
        )}

        {tab === 'prefs' && (
          <>
            {/* Language Switch */}
            <section className="space-y-2.5">
              <div className="text-xs font-extrabold text-slate-800 flex items-center gap-1.5">
                <Globe size={13} />
                <span>裝置顯示語言 (NVS)</span>
              </div>
              <div className="grid grid-cols-2 gap-2">
                <button
                  type="button"
                  data-testid="sim-locale-zhtw"
                  onClick={() => dispatchFirmware({ type: 'UPDATE_NVS', patch: { locale: 'zh-TW' } })}
                  className={`h-9 text-xs font-bold rounded-lg border ${
                    sim.nvs.locale === 'zh-TW'
                      ? 'bg-slate-900 border-slate-900 text-white'
                      : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
                  }`}
                >
                  繁體中文
                </button>
                <button
                  type="button"
                  data-testid="sim-locale-enus"
                  onClick={() => dispatchFirmware({ type: 'UPDATE_NVS', patch: { locale: 'en-US' } })}
                  className={`h-9 text-xs font-bold rounded-lg border ${
                    sim.nvs.locale === 'en-US'
                      ? 'bg-slate-900 border-slate-900 text-white'
                      : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
                  }`}
                >
                  English
                </button>
              </div>
            </section>

            {/* Sleep Style */}
            <section className="space-y-2.5 pt-2 border-t border-slate-100">
              <div className="text-xs font-extrabold text-slate-800">
                待機休眠風格
              </div>
              <div className="grid grid-cols-2 gap-2">
                <button
                  type="button"
                  onClick={() => dispatchFirmware({ type: 'UPDATE_NVS', patch: { sleepStyle: 'calendar' } })}
                  className={`h-9 text-xs font-bold rounded-lg border ${
                    sim.nvs.sleepStyle === 'calendar'
                      ? 'bg-slate-900 border-slate-900 text-white'
                      : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
                  }`}
                >
                  Style 2 萬年曆
                </button>
                <button
                  type="button"
                  onClick={() => dispatchFirmware({ type: 'UPDATE_NVS', patch: { sleepStyle: 'custom_image' } })}
                  className={`h-9 text-xs font-bold rounded-lg border ${
                    sim.nvs.sleepStyle === 'custom_image'
                      ? 'bg-slate-900 border-slate-900 text-white'
                      : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
                  }`}
                >
                  自訂桌布
                </button>
              </div>
            </section>
          </>
        )}
      </div>

      {/* Footer CTA: Jump directly to matching Design Mode Page */}
      <div className="p-3 border-t border-slate-200 bg-slate-50/70">
        <button
          type="button"
          data-testid="sim-edit-matching-page"
          onClick={() => store.openMatchingDesignPageFromSim()}
          className="w-full h-9 rounded-lg border border-blue-200 bg-blue-50 hover:bg-blue-100 text-blue-900 text-xs font-extrabold flex items-center justify-center gap-1.5 transition-colors"
        >
          <PenTool size={13} />
          <span>在設計模式編輯此版面</span>
        </button>
      </div>
    </aside>
  );
};
