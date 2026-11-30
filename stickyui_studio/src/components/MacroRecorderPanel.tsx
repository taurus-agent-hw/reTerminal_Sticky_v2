import React, { useState } from 'react';
import { Film, Play, Plus, Trash2, Volume2, X } from 'lucide-react';
import { ZH_TW } from '../i18n/zhTw';
import { StudioStore } from '../store/useStudioStore';
import { InteractionMacro, PhysicalKeyTrigger } from '../types/studio';

interface MacroRecorderPanelProps {
  store: StudioStore;
}

const KEY_OPTIONS: PhysicalKeyTrigger[] = ['KEY_OK', 'KEY_UP', 'KEY_DOWN'];

export const MacroRecorderPanel: React.FC<MacroRecorderPanelProps> = ({ store }) => {
  const [activeMacroId, setActiveMacroId] = useState<string | null>(
    store.project.macros[0]?.id ?? null
  );

  if (!store.macroPanelOpen) return null;

  const pageMacros = store.project.macros.filter((m) => m.trigger.pageId === store.activePage.id);
  const selectedMacro =
    store.project.macros.find((m) => m.id === activeMacroId) ??
    pageMacros[0] ??
    store.project.macros[0] ??
    null;

  const handleCreateMacro = () => {
    const firstWidget = store.selectedWidgets[0] ?? store.activePage.widgets[0];
    const id = `macro_${Math.random().toString(36).slice(2, 7)}`;
    const next: InteractionMacro = {
      id,
      name: `互動劇本 #${store.project.macros.length + 1}`,
      trigger: firstWidget
        ? {
            kind: 'widget_tap',
            pageId: store.activePage.id,
            widgetId: firstWidget.id,
            label: `點擊：${firstWidget.name}`,
          }
        : {
            kind: 'physical_key',
            pageId: store.activePage.id,
            key: 'KEY_OK',
            label: ZH_TW.macro.keyLabels.KEY_OK,
          },
      steps: [
        {
          id: `st_${Math.random().toString(36).slice(2, 6)}`,
          delayMs: 120,
          description: '觸發 1-bit 局部刷新',
          refreshType: 'partial_1bit',
          buzzerBeep: true,
          patches: firstWidget
            ? [{ widgetId: firstWidget.id, label: `${firstWidget.binding.label || firstWidget.name} (已觸發)` }]
            : [],
        },
      ],
    };
    store.addMacro(next);
    setActiveMacroId(id);
  };

  const handleCaptureStep = () => {
    if (!selectedMacro) return;
    const target = store.selectedWidgets[0] ?? store.activePage.widgets[0];
    if (!target) return;
    store.updateMacro(selectedMacro.id, (m) => ({
      ...m,
      steps: [
        ...m.steps,
        {
          id: `st_${Math.random().toString(36).slice(2, 6)}`,
          delayMs: 250,
          description: `擷取「${target.name}」目前外觀狀態`,
          refreshType: target.refresh.partial_enabled ? 'partial_1bit' : 'full_4g',
          buzzerBeep: false,
          patches: [
            {
              widgetId: target.id,
              label: target.binding.label,
              checked: target.binding.checked,
              progress: target.binding.progress,
              bg: target.style.bg,
              fg: target.style.fg,
            },
          ],
        },
      ],
    }));
    store.showToast('已擷取目前元素狀態為新步驟');
  };

  return (
    <section
      data-testid="macro-recorder-panel"
      className="h-[220px] bg-white border-t border-slate-300 flex flex-col shrink-0 z-20"
    >
      {/* Header */}
      <div className="h-9 px-3 border-b border-slate-200 bg-slate-50 flex items-center justify-between">
        <div className="flex items-center gap-2">
          <Film size={14} className="text-rose-600" />
          <span className="text-xs font-extrabold text-slate-900">{ZH_TW.macro.title}</span>
          <span className="text-[11px] text-slate-500">
            （本頁 {pageMacros.length} 筆 / 全部 {store.project.macros.length} 筆）
          </span>
        </div>
        <div className="flex items-center gap-1.5">
          <button
            type="button"
            onClick={handleCreateMacro}
            className="h-6 px-2.5 text-[11px] font-bold rounded bg-slate-900 text-white hover:bg-slate-800 inline-flex items-center gap-1"
          >
            <Plus size={12} />
            <span>{ZH_TW.macro.newMacro}</span>
          </button>
          <button
            type="button"
            onClick={() => store.setMacroPanelOpen(false)}
            aria-label={ZH_TW.macro.close}
            className="p-1 rounded hover:bg-slate-200 text-slate-600"
          >
            <X size={14} />
          </button>
        </div>
      </div>

      {/* Body */}
      <div className="flex-1 min-h-0 flex overflow-hidden">
        {/* Macro List */}
        <div className="w-[230px] border-r border-slate-200 p-2 overflow-y-auto studio-scroll space-y-1">
          {store.project.macros.length === 0 ? (
            <p className="text-[11px] text-slate-500 p-2 leading-relaxed">{ZH_TW.macro.noMacros}</p>
          ) : (
            store.project.macros.map((m) => {
              const active = selectedMacro?.id === m.id;
              return (
                <button
                  key={m.id}
                  type="button"
                  onClick={() => setActiveMacroId(m.id)}
                  className={`w-full px-2.5 py-1.5 rounded-md border text-left transition-colors ${
                    active
                      ? 'bg-blue-50 border-blue-400 text-blue-950'
                      : 'bg-white border-slate-200 hover:bg-slate-50 text-slate-700'
                  }`}
                >
                  <div className="text-xs font-bold truncate">{m.name}</div>
                  <div className="text-[10px] text-slate-500 truncate mt-0.5">{m.trigger.label}</div>
                </button>
              );
            })
          )}
        </div>

        {/* Selected Macro Editor */}
        {selectedMacro ? (
          <div className="flex-1 p-2.5 overflow-y-auto studio-scroll space-y-2.5">
            <div className="flex items-center justify-between gap-2 flex-wrap">
              <div className="flex items-center gap-2 flex-wrap">
                <input
                  type="text"
                  value={selectedMacro.name}
                  onChange={(e) =>
                    store.updateMacro(selectedMacro.id, (m) => ({ ...m, name: e.target.value }))
                  }
                  className="h-7 px-2 text-xs font-bold border border-slate-300 rounded w-[180px]"
                />
                <select
                  value={selectedMacro.trigger.kind}
                  onChange={(e) => {
                    const kind = e.target.value as 'widget_tap' | 'physical_key';
                    const firstW = store.activePage.widgets[0];
                    store.updateMacro(selectedMacro.id, (m) => ({
                      ...m,
                      trigger:
                        kind === 'physical_key'
                          ? {
                              kind: 'physical_key',
                              pageId: store.activePage.id,
                              key: 'KEY_OK',
                              label: ZH_TW.macro.keyLabels.KEY_OK,
                            }
                          : {
                              kind: 'widget_tap',
                              pageId: store.activePage.id,
                              widgetId: firstW?.id ?? '',
                              label: `點擊：${firstW?.name ?? '元素'}`,
                            },
                    }));
                  }}
                  className="h-7 px-2 text-xs font-semibold border border-slate-300 rounded bg-white"
                >
                  <option value="widget_tap">{ZH_TW.macro.triggerWidget}</option>
                  <option value="physical_key">{ZH_TW.macro.triggerKey}</option>
                </select>

                {selectedMacro.trigger.kind === 'physical_key' ? (
                  <select
                    value={selectedMacro.trigger.key}
                    onChange={(e) => {
                      const key = e.target.value as PhysicalKeyTrigger;
                      store.updateMacro(selectedMacro.id, (m) => ({
                        ...m,
                        trigger: {
                          kind: 'physical_key',
                          pageId: store.activePage.id,
                          key,
                          label: ZH_TW.macro.keyLabels[key],
                        },
                      }));
                    }}
                    className="h-7 px-2 text-xs font-semibold border border-slate-300 rounded bg-white"
                  >
                    {KEY_OPTIONS.map((k) => (
                      <option key={k} value={k}>
                        {ZH_TW.macro.keyLabels[k]}
                      </option>
                    ))}
                  </select>
                ) : (
                  <select
                    value={selectedMacro.trigger.widgetId}
                    onChange={(e) => {
                      const w = store.activePage.widgets.find((item) => item.id === e.target.value);
                      store.updateMacro(selectedMacro.id, (m) => ({
                        ...m,
                        trigger: {
                          kind: 'widget_tap',
                          pageId: store.activePage.id,
                          widgetId: e.target.value,
                          label: `點擊：${w?.name ?? e.target.value}`,
                        },
                      }));
                    }}
                    className="h-7 px-2 text-xs font-semibold border border-slate-300 rounded bg-white max-w-[180px]"
                  >
                    {store.activePage.widgets.map((w) => (
                      <option key={w.id} value={w.id}>
                        {w.name}
                      </option>
                    ))}
                  </select>
                )}
              </div>

              <div className="flex items-center gap-1.5">
                <button
                  type="button"
                  onClick={handleCaptureStep}
                  className="h-7 px-2.5 text-[11px] font-bold rounded border border-slate-300 bg-white hover:bg-slate-100 text-slate-800"
                >
                  {ZH_TW.macro.captureStep}
                </button>
                <button
                  type="button"
                  data-testid="play-macro-btn"
                  onClick={() => store.playMacro(selectedMacro)}
                  className="h-7 px-2.5 text-[11px] font-bold rounded bg-blue-700 hover:bg-blue-800 text-white inline-flex items-center gap-1"
                >
                  <Play size={11} />
                  <span>{ZH_TW.macro.playPreview}</span>
                </button>
                <button
                  type="button"
                  onClick={() => store.deleteMacro(selectedMacro.id)}
                  title={ZH_TW.macro.deleteMacro}
                  className="h-7 w-7 flex items-center justify-center rounded border border-slate-200 text-slate-500 hover:bg-red-50 hover:text-red-600"
                >
                  <Trash2 size={12} />
                </button>
              </div>
            </div>

            {/* Steps Timeline */}
            <div className="space-y-1.5">
              {selectedMacro.steps.map((step, idx) => (
                <div
                  key={step.id}
                  className="px-2.5 py-1.5 rounded-md border border-slate-200 bg-slate-50 flex items-center justify-between gap-2 text-xs"
                >
                  <div className="flex items-center gap-2 min-w-0">
                    <span className="w-5 h-5 rounded-full bg-slate-900 text-white text-[10px] font-mono font-bold flex items-center justify-center shrink-0">
                      {idx + 1}
                    </span>
                    <span className="font-mono-tabular text-[11px] text-slate-500 shrink-0">
                      +{step.delayMs}ms
                    </span>
                    <span className="font-semibold text-slate-800 truncate">
                      {step.description}
                    </span>
                  </div>
                  <div className="flex items-center gap-2 shrink-0">
                    <span
                      className={`text-[10px] font-bold px-1.5 py-0.5 rounded ${
                        step.refreshType === 'full_4g'
                          ? 'bg-slate-900 text-white'
                          : 'bg-blue-100 text-blue-900'
                      }`}
                    >
                      {step.refreshType === 'full_4g'
                        ? ZH_TW.macro.full4G
                        : ZH_TW.macro.partial1Bit}
                    </span>
                    {step.buzzerBeep && <Volume2 size={12} className="text-slate-600" />}
                  </div>
                </div>
              ))}
            </div>
          </div>
        ) : (
          <div className="flex-1 flex items-center justify-center text-xs text-slate-400">
            {ZH_TW.macro.noMacros}
          </div>
        )}
      </div>
    </section>
  );
};
