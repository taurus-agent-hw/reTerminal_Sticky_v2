import React, { useRef } from 'react';
import {
  AlertTriangle,
  CheckCircle2,
  ImagePlus,
  Link2,
  PackagePlus,
  PanelRightClose,
  Pin,
  RefreshCw,
  Ungroup,
  Wrench,
  Zap,
} from 'lucide-react';
import { ICON_CATALOG } from '../data/templates';
import { ZH_TW } from '../i18n/zhTw';
import { StudioStore } from '../store/useStudioStore';
import {
  BackgroundTone,
  DitherPattern,
  EInkIconName,
  EPD_PALETTE,
  GrayTone,
  ImageBindingData,
  Partition,
} from '../types/studio';
import { pxToMm } from '../utils/geometry';
import { VirtualHardwarePanel } from './VirtualHardwarePanel';
import { renderEInkIcon } from './WidgetRenderer';

interface RightInspectorProps {
  store: StudioStore;
  onOpenSavePrefab: () => void;
  pinned?: boolean;
  onTogglePin?: () => void;
}

const BG_SWATCHES: { value: BackgroundTone; label: string; color?: string; cls?: string }[] = [
  { value: 'G0', label: '紙白 G0', color: EPD_PALETTE.G0 },
  { value: 'G1', label: '淺灰 G1', color: EPD_PALETTE.G1 },
  { value: 'G2', label: '深灰 G2', color: EPD_PALETTE.G2 },
  { value: 'G3', label: '墨黑 G3', color: EPD_PALETTE.G3 },
  { value: 'dither_12_5', label: '12.5%點陣', cls: 'epd-dither-12-5' },
  { value: 'dither_25', label: '25%點陣', cls: 'epd-dither-25' },
  { value: 'transparent', label: '透明' },
];

const GRAY_SWATCHES: { value: GrayTone; label: string; color: string }[] = [
  { value: 'G0', label: 'G0', color: EPD_PALETTE.G0 },
  { value: 'G1', label: 'G1', color: EPD_PALETTE.G1 },
  { value: 'G2', label: 'G2', color: EPD_PALETTE.G2 },
  { value: 'G3', label: 'G3', color: EPD_PALETTE.G3 },
];

export const RightInspector: React.FC<RightInspectorProps> = ({
  store,
  onOpenSavePrefab,
  pinned = true,
  onTogglePin,
}) => {
  const replaceImgRef = useRef<HTMLInputElement>(null);
  const { activePage, selectedWidgets, lintIssues } = store;

  // 0. Real-Device Virtual Hardware Simulator Controls when in Simulation mode
  if (store.studioMode === 'preview' && store.simSource === 'firmware') {
    return (
      <VirtualHardwarePanel
        store={store}
        pinned={pinned}
        onTogglePin={onTogglePin}
      />
    );
  }

  const renderPinBtn = () =>
    onTogglePin ? (
      <button
        type="button"
        onClick={onTogglePin}
        title={pinned ? '收合右側面板' : '釘選右側面板'}
        className="h-7 w-7 rounded-md border border-slate-200 bg-white hover:bg-slate-100 text-slate-600 flex items-center justify-center shrink-0"
      >
        {pinned ? <PanelRightClose size={14} /> : <Pin size={13} />}
      </button>
    ) : null;

  // 1. Page Settings + UX Linter (Nothing Selected)
  if (selectedWidgets.length === 0) {
    return (
      <aside className="w-[300px] h-full bg-white border-l border-slate-200 flex flex-col shrink-0 overflow-y-auto studio-scroll">
        <div className="p-3.5 border-b border-slate-200 space-y-3">
          <div className="flex items-center justify-between gap-2">
            <div>
              <h2 className="text-xs font-extrabold text-slate-900 uppercase tracking-wider">
                {ZH_TW.inspector.pageSettings}
              </h2>
              <span className="text-[11px] font-mono-tabular text-slate-500">
                {activePage.width}×{activePage.height}
              </span>
            </div>
            {renderPinBtn()}
          </div>

          <div className="space-y-1">
            <label className="text-[11px] font-bold text-slate-600">
              {ZH_TW.inspector.pageName}
            </label>
            <input
              type="text"
              value={activePage.name}
              onChange={(e) => store.updatePageMeta({ name: e.target.value })}
              className="w-full h-8 px-2.5 text-xs font-semibold border border-slate-300 rounded-md focus:outline-none focus:ring-2 focus:ring-blue-600/30"
            />
          </div>

          <div className="grid grid-cols-2 gap-2">
            <div className="space-y-1">
              <label className="text-[11px] font-bold text-slate-600">
                {ZH_TW.inspector.partition}
              </label>
              <select
                value={activePage.partition}
                onChange={(e) =>
                  store.updatePageMeta({ partition: e.target.value as Partition })
                }
                className="w-full h-8 px-2 text-xs font-semibold border border-slate-300 rounded-md bg-white"
              >
                <option value="ota_0">{ZH_TW.partitions.ota_0}</option>
                <option value="ota_1">{ZH_TW.partitions.ota_1}</option>
                <option value="ota_2">{ZH_TW.partitions.ota_2}</option>
                <option value="ota_3">{ZH_TW.partitions.ota_3}</option>
                <option value="global">{ZH_TW.partitions.global}</option>
              </select>
            </div>
            <div className="space-y-1">
              <label className="text-[11px] font-bold text-slate-600">
                {ZH_TW.inspector.autoRefreshThreshold}
              </label>
              <input
                type="number"
                min={1}
                max={20}
                value={activePage.auto_full_refresh_threshold}
                onChange={(e) =>
                  store.updatePageMeta({
                    auto_full_refresh_threshold: Math.max(1, Number(e.target.value) || 5),
                  })
                }
                className="w-full h-8 px-2 text-xs font-mono-tabular font-bold border border-slate-300 rounded-md"
              />
            </div>
          </div>

          {/* Display Mode + Sync All Pages */}
          <div className="space-y-1.5">
            <label className="text-[11px] font-bold text-slate-600">
              {ZH_TW.inspector.displayMode}
            </label>
            <div className="grid grid-cols-2 gap-1.5">
              <button
                type="button"
                onClick={() => store.setPageDisplayMode('1bit_dither')}
                className={`h-8 text-xs font-bold rounded-md border ${
                  activePage.display_mode === '1bit_dither'
                    ? 'bg-slate-900 border-slate-900 text-white'
                    : 'bg-white border-slate-300 text-slate-700 hover:bg-slate-50'
                }`}
              >
                1-bit 純黑白
              </button>
              <button
                type="button"
                onClick={() => store.setPageDisplayMode('4g_grayscale')}
                className={`h-8 text-xs font-bold rounded-md border ${
                  activePage.display_mode === '4g_grayscale'
                    ? 'bg-slate-900 border-slate-900 text-white'
                    : 'bg-white border-slate-300 text-slate-700 hover:bg-slate-50'
                }`}
              >
                4 階灰階 (4G)
              </button>
            </div>

            <button
              type="button"
              onClick={store.applyDisplayModeToAllPages}
              className="w-full h-7 text-[11px] font-bold rounded border border-blue-200 bg-blue-50/70 hover:bg-blue-100 text-blue-800 flex items-center justify-center gap-1"
            >
              <Link2 size={12} />
              <span>{ZH_TW.inspector.applyAllPages}</span>
            </button>
          </div>

          {activePage.display_mode === '1bit_dither' && (
            <div className="space-y-1">
              <label className="text-[11px] font-bold text-slate-600">
                {ZH_TW.inspector.ditherPattern}
              </label>
              <select
                value={activePage.dither_pattern}
                onChange={(e) =>
                  store.setPageDitherPattern(e.target.value as DitherPattern)
                }
                className="w-full h-8 px-2 text-xs font-semibold border border-slate-300 rounded-md bg-white"
              >
                <option value="bayer_12_5">{ZH_TW.inspector.ditherBayer12}</option>
                <option value="bayer_25">{ZH_TW.inspector.ditherBayer25}</option>
                <option value="floyd_steinberg">{ZH_TW.inspector.ditherFloyd}</option>
              </select>
            </div>
          )}

          <button
            type="button"
            onClick={store.triggerFullRefresh}
            className="w-full h-8 text-xs font-bold rounded-md border border-slate-300 bg-slate-50 hover:bg-slate-100 text-slate-800 flex items-center justify-center gap-1.5"
          >
            <RefreshCw size={13} />
            <span>{ZH_TW.inspector.testFullRefresh}</span>
          </button>
        </div>

        {/* Page UX Linter */}
        <div className="p-3.5 space-y-2.5 flex-1">
          <div className="flex items-center justify-between">
            <h3 className="text-xs font-extrabold text-slate-900 uppercase tracking-wider">
              {ZH_TW.inspector.pageLinter}
            </h3>
            <span
              className={`text-[11px] font-mono-tabular font-bold px-1.5 py-0.5 rounded ${
                lintIssues.length === 0
                  ? 'bg-emerald-100 text-emerald-800'
                  : 'bg-amber-100 text-amber-900'
              }`}
            >
              {lintIssues.length} 項
            </span>
          </div>

          {lintIssues.length === 0 ? (
            <div className="p-3 rounded-lg bg-emerald-50 border border-emerald-200 text-emerald-900 text-xs font-semibold flex items-center gap-2">
              <CheckCircle2 size={15} className="shrink-0 text-emerald-600" />
              <span>{ZH_TW.inspector.noIssues}</span>
            </div>
          ) : (
            <div className="space-y-2">
              {lintIssues.map((issue) => (
                <div
                  key={issue.id}
                  className="p-2.5 rounded-lg border border-amber-200 bg-amber-50/70 space-y-1.5"
                >
                  <div className="flex items-start gap-1.5">
                    <AlertTriangle size={13} className="text-amber-700 shrink-0 mt-0.5" />
                    <div className="min-w-0 flex-1">
                      <button
                        type="button"
                        onClick={() => store.setSelectedIds([issue.widgetId])}
                        className="text-xs font-extrabold text-slate-900 hover:underline text-left block truncate w-full"
                      >
                        {issue.widgetName}
                      </button>
                      <p className="text-[11px] text-slate-700 leading-snug mt-0.5">
                        {issue.message}
                      </p>
                    </div>
                  </div>
                  {issue.fixable && (
                    <button
                      type="button"
                      onClick={() => store.fixLintIssue(issue)}
                      className="h-7 px-2.5 text-[11px] font-bold rounded bg-white border border-amber-300 hover:bg-amber-100 text-amber-950 inline-flex items-center gap-1"
                    >
                      <Wrench size={11} />
                      <span>{issue.fixLabel ?? ZH_TW.inspector.fixApply}</span>
                    </button>
                  )}
                </div>
              ))}
            </div>
          )}
        </div>
      </aside>
    );
  }

  // 2. Multi-Select / Group Panel
  if (selectedWidgets.length > 1) {
    const groupName = selectedWidgets[0]?.groupName;
    const isGrouped = selectedWidgets.some((w) => Boolean(w.groupId));
    return (
      <aside className="w-[300px] h-full bg-white border-l border-slate-200 p-3.5 space-y-4 shrink-0 overflow-y-auto studio-scroll">
        <div className="flex items-start justify-between gap-2">
          <div>
            <h2 className="text-xs font-extrabold text-slate-900 uppercase tracking-wider">
              {groupName ? `群組：${groupName}` : ZH_TW.inspector.multiSelectTitle}
            </h2>
            <p className="text-xs text-slate-500 mt-1">
              共選取 {selectedWidgets.length} 個原子零件。雙擊畫布內文字可直接改字，或點下方拆解自由微調。
            </p>
          </div>
          {renderPinBtn()}
        </div>

        <div className="grid grid-cols-1 gap-2">
          {isGrouped && (
            <button
              type="button"
              data-testid="inspector-ungroup-btn"
              onClick={store.ungroupSelected}
              className="w-full h-9 text-xs font-bold rounded-md bg-amber-50 hover:bg-amber-100 border border-amber-300 text-amber-950 flex items-center justify-center gap-1.5"
            >
              <Ungroup size={14} />
              <span>拆解群組（獨立編輯各零件）</span>
            </button>
          )}
          <button
            type="button"
            onClick={onOpenSavePrefab}
            className="w-full h-9 text-xs font-bold rounded-md bg-blue-700 hover:bg-blue-800 text-white flex items-center justify-center gap-1.5"
          >
            <PackagePlus size={14} />
            <span>存成我的自訂元件</span>
          </button>
        </div>

        <div className="space-y-2 border-t border-slate-200 pt-3">
          <div className="text-[11px] font-extrabold text-slate-700">
            {ZH_TW.inspector.batchStyle}
          </div>
          <div className="space-y-1">
            <label className="text-[11px] font-bold text-slate-500">
              {ZH_TW.inspector.fgTone}
            </label>
            <div className="grid grid-cols-4 gap-1.5">
              {GRAY_SWATCHES.map((s) => (
                <button
                  key={s.value}
                  type="button"
                  onClick={() =>
                    store.updateMultipleWidgets(store.selectedIds, (w) => ({
                      ...w,
                      style: { ...w.style, fg: s.value },
                    }))
                  }
                  className="h-8 rounded border border-slate-300 flex items-center justify-center gap-1 text-[11px] font-mono font-bold hover:border-blue-600"
                >
                  <span
                    className="w-3 h-3 rounded-xs border border-slate-400"
                    style={{ backgroundColor: s.color }}
                  />
                  <span>{s.label}</span>
                </button>
              ))}
            </div>
          </div>

          <div className="space-y-1 pt-2">
            <label className="text-[11px] font-bold text-slate-500">群組內零件快速選取</label>
            <div className="space-y-1 max-h-[220px] overflow-y-auto studio-scroll">
              {selectedWidgets.map((w) => (
                <button
                  key={w.id}
                  type="button"
                  onClick={() => store.setSelectedIds([w.id])}
                  className="w-full px-2 py-1.5 rounded border border-slate-200 hover:border-blue-400 hover:bg-blue-50/40 text-left flex items-center justify-between text-[11px]"
                >
                  <span className="font-bold text-slate-800 truncate">{w.name}</span>
                  <span className="font-mono text-slate-400 shrink-0">{w.type}</span>
                </button>
              ))}
            </div>
          </div>
        </div>
      </aside>
    );
  }

  // 3. Single Atomic Widget Inspector
  const widget = selectedWidgets[0];
  const widgetIssues = lintIssues.filter((i) => i.widgetId === widget.id);

  const patchStyle = (patch: Partial<typeof widget.style>) => {
    store.updateWidget(widget.id, (w) => ({ ...w, style: { ...w.style, ...patch } }));
  };
  const patchBinding = (patch: Partial<typeof widget.binding>) => {
    store.updateWidget(widget.id, (w) => ({ ...w, binding: { ...w.binding, ...patch } }));
  };
  const patchImage = (patch: Partial<ImageBindingData>) => {
    if (!widget.binding.image) return;
    patchBinding({ image: { ...widget.binding.image, ...patch } });
  };

  return (
    <aside className="w-[300px] h-full bg-white border-l border-slate-200 flex flex-col shrink-0 overflow-y-auto studio-scroll">
      {/* Header */}
      <div className="p-3 border-b border-slate-200 space-y-2 bg-slate-50/70">
        <div className="flex items-center justify-between gap-2">
          <input
            type="text"
            aria-label="元素名稱"
            value={widget.name}
            onChange={(e) =>
              store.updateWidget(widget.id, (w) => ({ ...w, name: e.target.value }))
            }
            className="flex-1 min-w-0 h-7 px-2 text-xs font-extrabold text-slate-900 bg-white border border-slate-300 rounded"
          />
          <span className="text-[10px] font-mono font-bold px-1.5 py-1 rounded bg-slate-200 text-slate-700 shrink-0">
            {widget.type}
          </span>
          {renderPinBtn()}
        </div>

        {widget.groupId && (
          <div className="flex items-center justify-between gap-1.5 bg-amber-50 border border-amber-200 rounded px-2 py-1">
            <span className="text-[10px] font-bold text-amber-900 truncate">
              屬於群組：{widget.groupName ?? '未命名群組'}
            </span>
            <button
              type="button"
              onClick={() => {
                const members = activePage.widgets
                  .filter((w) => w.groupId === widget.groupId)
                  .map((w) => w.id);
                store.setSelectedIds(members);
              }}
              className="text-[10px] font-extrabold text-blue-700 hover:underline shrink-0"
            >
              選取整組
            </button>
          </div>
        )}
      </div>

      {/* Inline Linter Warnings */}
      {widgetIssues.length > 0 && (
        <div className="p-3 border-b border-amber-200 bg-amber-50/70 space-y-1.5">
          {widgetIssues.map((issue) => (
            <div key={issue.id} className="space-y-1">
              <div className="flex items-start gap-1.5 text-[11px] text-amber-950 font-semibold">
                <AlertTriangle size={13} className="text-amber-700 shrink-0 mt-0.5" />
                <span>{issue.message}</span>
              </div>
              {issue.fixable && (
                <button
                  type="button"
                  onClick={() => store.fixLintIssue(issue)}
                  className="h-6 px-2 text-[11px] font-bold rounded bg-white border border-amber-300 hover:bg-amber-100 text-amber-950 inline-flex items-center gap-1"
                >
                  <Wrench size={11} />
                  <span>{issue.fixLabel ?? ZH_TW.inspector.fixApply}</span>
                </button>
              )}
            </div>
          ))}
        </div>
      )}

      {/* Geometry + Physical mm */}
      <div className="p-3 border-b border-slate-200 space-y-2">
        <div className="flex items-center justify-between">
          <span className="text-[11px] font-extrabold text-slate-700 uppercase">
            {ZH_TW.inspector.geometry}
          </span>
          <button
            type="button"
            onClick={() => store.alignWidgetTo8Px(widget.id)}
            className="text-[10px] font-bold px-1.5 py-0.5 rounded bg-slate-100 hover:bg-slate-200 text-slate-700"
          >
            {ZH_TW.inspector.align8Px}
          </button>
        </div>
        <div className="grid grid-cols-2 gap-2 font-mono-tabular">
          {(
            [
              { key: 'x', label: 'X' },
              { key: 'y', label: 'Y' },
              { key: 'w', label: 'W' },
              { key: 'h', label: 'H' },
            ] as const
          ).map((f) => (
            <label
              key={f.key}
              className="flex items-center justify-between border border-slate-300 rounded px-2 h-7 bg-white"
            >
              <span className="text-[10px] font-bold text-slate-500">{f.label}</span>
              <input
                type="number"
                value={widget[f.key]}
                onChange={(e) => {
                  const val = Math.max(f.key === 'w' || f.key === 'h' ? 4 : 0, Number(e.target.value) || 0);
                  store.updateWidget(widget.id, (w) => ({ ...w, [f.key]: val }));
                }}
                className="w-14 text-right text-xs font-bold text-slate-900 focus:outline-none"
              />
              <span className="text-[9px] text-slate-400 ml-1">{pxToMm(widget[f.key])}mm</span>
            </label>
          ))}
        </div>
      </div>

      {/* Content & Type-Specific Controls */}
      <div className="p-3 border-b border-slate-200 space-y-2.5">
        <span className="text-[11px] font-extrabold text-slate-700 uppercase block">
          {ZH_TW.inspector.dataBinding}
        </span>

        {/* Direct Text / Label Input */}
        {widget.type !== 'rect' && widget.type !== 'ellipse' && widget.type !== 'line' && (
          <div className="space-y-1">
            <label className="text-[11px] font-bold text-slate-500">
              {ZH_TW.inspector.label}
            </label>
            {widget.type === 'reader_text' ? (
              <textarea
                rows={4}
                data-testid="inspector-label-input"
                value={widget.binding.label}
                onChange={(e) => patchBinding({ label: e.target.value })}
                className="w-full p-2 text-xs font-medium border border-slate-300 rounded-md focus:outline-none focus:ring-2 focus:ring-blue-600/30"
              />
            ) : (
              <input
                type="text"
                data-testid="inspector-label-input"
                value={widget.binding.label}
                onChange={(e) => patchBinding({ label: e.target.value })}
                className="w-full h-8 px-2.5 text-xs font-semibold border border-slate-300 rounded-md focus:outline-none focus:ring-2 focus:ring-blue-600/30"
              />
            )}
          </div>
        )}

        {/* Icon Switcher */}
        {widget.type === 'icon' && (
          <div className="space-y-2">
            <label className="text-[11px] font-bold text-slate-500 block">更換圖示</label>
            <div className="grid grid-cols-6 gap-1 max-h-[124px] overflow-y-auto studio-scroll p-1 bg-slate-50 border border-slate-200 rounded">
              {ICON_CATALOG.map((ic) => (
                <button
                  key={ic.icon}
                  type="button"
                  title={ic.label}
                  onClick={() =>
                    patchBinding({ icon: ic.icon as EInkIconName, label: ic.label })
                  }
                  className={`h-8 rounded flex items-center justify-center border ${
                    widget.binding.icon === ic.icon
                      ? 'bg-blue-100 border-blue-600'
                      : 'bg-white border-slate-200 hover:bg-slate-100'
                  }`}
                >
                  {renderEInkIcon(ic.icon, 16, EPD_PALETTE.G3, 2)}
                </button>
              ))}
            </div>
            <label className="flex items-center justify-between text-[11px] font-bold text-slate-600">
              <span>線條粗細</span>
              <input
                type="range"
                min={1.2}
                max={3.5}
                step={0.2}
                value={widget.style.stroke_width ?? 2.2}
                onChange={(e) => patchStyle({ stroke_width: Number(e.target.value) })}
                className="w-28"
              />
            </label>
          </div>
        )}

        {/* Live Image Conversion Controls */}
        {widget.type === 'image' && widget.binding.image && (
          <div className="space-y-2.5 bg-slate-50 border border-slate-200 rounded-lg p-2.5">
            <div className="flex items-center justify-between">
              <span className="text-[11px] font-extrabold text-slate-800">
                {ZH_TW.inspector.imageSection}
              </span>
              <button
                type="button"
                onClick={() => replaceImgRef.current?.click()}
                className="h-6 px-2 text-[10px] font-bold rounded bg-slate-900 text-white hover:bg-slate-800 flex items-center gap-1"
              >
                <ImagePlus size={11} />
                <span>{ZH_TW.inspector.replaceImage}</span>
              </button>
              <input
                ref={replaceImgRef}
                type="file"
                accept="image/png,image/jpeg,image/webp,image/svg+xml"
                onChange={(e) => {
                  const file = e.target.files?.[0];
                  if (file) store.replaceWidgetImage(widget.id, file);
                  e.target.value = '';
                }}
                className="hidden"
              />
            </div>

            <label className="block space-y-1">
              <div className="flex justify-between text-[11px] font-bold text-slate-600">
                <span>{ZH_TW.inspector.imageThreshold}</span>
                <span className="font-mono-tabular">{widget.binding.image.threshold}</span>
              </div>
              <input
                type="range"
                min={40}
                max={220}
                value={widget.binding.image.threshold}
                onChange={(e) => patchImage({ threshold: Number(e.target.value) })}
                className="w-full"
              />
            </label>

            <label className="block space-y-1">
              <div className="flex justify-between text-[11px] font-bold text-slate-600">
                <span>{ZH_TW.inspector.imageContrast}</span>
                <span className="font-mono-tabular">{widget.binding.image.contrast}</span>
              </div>
              <input
                type="range"
                min={-60}
                max={100}
                value={widget.binding.image.contrast}
                onChange={(e) => patchImage({ contrast: Number(e.target.value) })}
                className="w-full"
              />
            </label>

            <div className="space-y-1">
              <label className="text-[11px] font-bold text-slate-600">
                {ZH_TW.inspector.imageDither}
              </label>
              <select
                value={widget.binding.image.ditherMode}
                onChange={(e) =>
                  patchImage({
                    ditherMode: e.target.value as ImageBindingData['ditherMode'],
                  })
                }
                className="w-full h-7 px-2 text-xs font-semibold border border-slate-300 rounded bg-white"
              >
                <option value="auto">自動（依頁面模式）</option>
                <option value="threshold">純黑白門檻（線稿/圖示）</option>
                <option value="bayer">Bayer 4×4 秩序點陣</option>
                <option value="floyd">Floyd-Steinberg 照片擴散</option>
              </select>
            </div>

            <label className="flex items-center gap-2 text-xs font-bold text-slate-700 cursor-pointer">
              <input
                type="checkbox"
                checked={widget.binding.image.invert}
                onChange={(e) => patchImage({ invert: e.target.checked })}
              />
              <span>{ZH_TW.inspector.imageInvert}</span>
            </label>
          </div>
        )}

        {/* Progress Bar Value */}
        {widget.type === 'progress_bar' && (
          <label className="block space-y-1">
            <div className="flex justify-between text-[11px] font-bold text-slate-600">
              <span>{ZH_TW.inspector.progressValue}</span>
              <span className="font-mono-tabular">{widget.binding.progress ?? 50}%</span>
            </div>
            <input
              type="range"
              min={0}
              max={100}
              value={widget.binding.progress ?? 50}
              onChange={(e) => {
                const v = Number(e.target.value);
                patchBinding({ progress: v, label: `${v}%` });
              }}
              className="w-full"
            />
          </label>
        )}

        {/* Toggle Switch Checked */}
        {widget.type === 'toggle_switch' && (
          <label className="flex items-center justify-between text-xs font-bold text-slate-700 cursor-pointer bg-slate-50 border border-slate-200 rounded p-2">
            <span>{ZH_TW.inspector.switchChecked}</span>
            <input
              type="checkbox"
              checked={Boolean(widget.binding.checked)}
              onChange={(e) => {
                const next = e.target.checked;
                store.updateWidget(widget.id, (w) => ({
                  ...w,
                  style: { ...w.style, bg: next ? 'G3' : 'G0', fg: next ? 'G0' : 'G3' },
                  binding: { ...w.binding, checked: next, label: next ? '開啟' : '關閉' },
                }));
              }}
            />
          </label>
        )}

        {/* Sparkline Data Points */}
        {widget.type === 'sparkline' && (
          <div className="space-y-1.5">
            <label className="text-[11px] font-bold text-slate-500">
              {ZH_TW.inspector.sparklinePoints}
            </label>
            <input
              type="text"
              value={(widget.binding.sparkline?.points ?? []).join(', ')}
              onChange={(e) => {
                const nums = e.target.value
                  .split(',')
                  .map((s) => Number(s.trim()))
                  .filter((n) => Number.isFinite(n));
                if (nums.length >= 2) {
                  patchBinding({
                    sparkline: {
                      points: nums,
                      strokeWidth: widget.binding.sparkline?.strokeWidth ?? 2.5,
                      showArea: widget.binding.sparkline?.showArea ?? true,
                    },
                  });
                }
              }}
              className="w-full h-8 px-2 text-xs font-mono border border-slate-300 rounded"
            />
          </div>
        )}

        {/* Reader Text Vertical Mode */}
        {widget.type === 'reader_text' && (
          <label className="flex items-center justify-between text-xs font-bold text-slate-700 cursor-pointer">
            <span>{ZH_TW.inspector.verticalText}</span>
            <input
              type="checkbox"
              checked={Boolean(widget.binding.readerText?.verticalMode)}
              onChange={(e) =>
                patchBinding({
                  readerText: {
                    verticalMode: e.target.checked,
                    lineHeight: widget.binding.readerText?.lineHeight ?? 1.7,
                  },
                })
              }
            />
          </label>
        )}

        {/* Calendar Grid Options */}
        {widget.type === 'calendar_grid' && (
          <label className="flex items-center justify-between text-xs font-bold text-slate-700 cursor-pointer">
            <span>{ZH_TW.inspector.weekendBand}</span>
            <input
              type="checkbox"
              checked={Boolean(widget.binding.calendar?.highlightWeekend)}
              onChange={(e) =>
                patchBinding({
                  calendar: {
                    year: widget.binding.calendar?.year ?? 2026,
                    month: widget.binding.calendar?.month ?? 11,
                    today: widget.binding.calendar?.today ?? 28,
                    highlightWeekend: e.target.checked,
                  },
                })
              }
            />
          </label>
        )}

        {/* Entity ID & Interactive Toggle */}
        <div className="space-y-1">
          <label className="text-[11px] font-bold text-slate-500">
            {ZH_TW.inspector.entityId}
          </label>
          <input
            type="text"
            value={widget.binding.entity_id}
            onChange={(e) => patchBinding({ entity_id: e.target.value })}
            className="w-full h-7 px-2 text-[11px] font-mono border border-slate-300 rounded"
          />
        </div>

        <label className="flex items-center justify-between text-xs font-bold text-slate-700 cursor-pointer pt-1">
          <span>{ZH_TW.inspector.interactive}</span>
          <input
            type="checkbox"
            checked={Boolean(widget.binding.interactive)}
            onChange={(e) => patchBinding({ interactive: e.target.checked })}
          />
        </label>
      </div>

      {/* Visual E-Paper Style */}
      <div className="p-3 border-b border-slate-200 space-y-2.5">
        <span className="text-[11px] font-extrabold text-slate-700 uppercase block">
          {ZH_TW.inspector.visualStyle}
        </span>

        {/* Background Swatches */}
        <div className="space-y-1">
          <label className="text-[11px] font-bold text-slate-500">
            {ZH_TW.inspector.bgTone}
          </label>
          <div className="grid grid-cols-4 gap-1">
            {BG_SWATCHES.map((s) => (
              <button
                key={s.value}
                type="button"
                onClick={() => patchStyle({ bg: s.value })}
                className={`h-7 px-1 rounded border text-[10px] font-bold flex items-center justify-center gap-1 ${
                  widget.style.bg === s.value
                    ? 'border-blue-600 ring-1 ring-blue-600 bg-blue-50/40'
                    : 'border-slate-300 hover:bg-slate-50'
                }`}
              >
                {s.value !== 'transparent' && (
                  <span
                    className={`w-3 h-3 rounded-xs border border-slate-400 shrink-0 ${s.cls ?? ''}`}
                    style={s.color ? { backgroundColor: s.color } : undefined}
                  />
                )}
                <span className="truncate">{s.label.replace('紙白 ', '').replace('淺灰 ', '').replace('深灰 ', '').replace('墨黑 ', '')}</span>
              </button>
            ))}
          </div>
        </div>

        {/* Foreground Tone */}
        <div className="space-y-1">
          <label className="text-[11px] font-bold text-slate-500">
            {ZH_TW.inspector.fgTone}
          </label>
          <div className="grid grid-cols-4 gap-1">
            {GRAY_SWATCHES.map((s) => (
              <button
                key={s.value}
                type="button"
                onClick={() => patchStyle({ fg: s.value })}
                className={`h-7 rounded border text-[11px] font-mono font-bold flex items-center justify-center gap-1 ${
                  widget.style.fg === s.value
                    ? 'border-blue-600 ring-1 ring-blue-600'
                    : 'border-slate-300 hover:bg-slate-50'
                }`}
              >
                <span
                  className="w-3 h-3 rounded-xs border border-slate-400"
                  style={{ backgroundColor: s.color }}
                />
                <span>{s.label}</span>
              </button>
            ))}
          </div>
        </div>

        {/* Border & Radius */}
        <div className="grid grid-cols-3 gap-1.5">
          <div className="space-y-1">
            <label className="text-[10px] font-bold text-slate-500">
              {ZH_TW.inspector.borderColor}
            </label>
            <select
              value={widget.style.border_color}
              onChange={(e) =>
                patchStyle({ border_color: e.target.value as GrayTone | 'transparent' })
              }
              className="w-full h-7 px-1 text-[11px] font-bold border border-slate-300 rounded bg-white"
            >
              <option value="G3">墨黑 G3</option>
              <option value="G2">深灰 G2</option>
              <option value="G1">淺灰 G1</option>
              <option value="G0">紙白 G0</option>
              <option value="transparent">無框線</option>
            </select>
          </div>
          <div className="space-y-1">
            <label className="text-[10px] font-bold text-slate-500">
              {ZH_TW.inspector.borderWidth}
            </label>
            <input
              type="number"
              min={0}
              max={8}
              value={widget.style.border_width}
              onChange={(e) => patchStyle({ border_width: Math.max(0, Number(e.target.value) || 0) })}
              className="w-full h-7 px-2 text-xs font-mono-tabular font-bold border border-slate-300 rounded"
            />
          </div>
          <div className="space-y-1">
            <label className="text-[10px] font-bold text-slate-500">
              {ZH_TW.inspector.radius}
            </label>
            <input
              type="number"
              min={0}
              max={100}
              value={widget.style.radius}
              onChange={(e) => patchStyle({ radius: Math.max(0, Number(e.target.value) || 0) })}
              className="w-full h-7 px-2 text-xs font-mono-tabular font-bold border border-slate-300 rounded"
            />
          </div>
        </div>

        {/* Typography */}
        <div className="grid grid-cols-3 gap-1.5">
          <div className="space-y-1">
            <label className="text-[10px] font-bold text-slate-500">
              {ZH_TW.inspector.fontSize}
            </label>
            <input
              type="number"
              min={12}
              max={140}
              value={widget.style.font_size}
              onChange={(e) => patchStyle({ font_size: Math.max(12, Number(e.target.value) || 18) })}
              className="w-full h-7 px-2 text-xs font-mono-tabular font-bold border border-slate-300 rounded"
            />
          </div>
          <div className="space-y-1">
            <label className="text-[10px] font-bold text-slate-500">
              {ZH_TW.inspector.fontWeight}
            </label>
            <select
              value={widget.style.font_weight}
              onChange={(e) =>
                patchStyle({
                  font_weight: Number(e.target.value) as 400 | 500 | 600 | 700 | 800 | 900,
                })
              }
              className="w-full h-7 px-1 text-[11px] font-bold border border-slate-300 rounded bg-white"
            >
              <option value={400}>400 常規</option>
              <option value={600}>600 中粗</option>
              <option value={700}>700 粗體</option>
              <option value={800}>800 特粗</option>
              <option value={900}>900 極黑</option>
            </select>
          </div>
          <div className="space-y-1">
            <label className="text-[10px] font-bold text-slate-500">
              {ZH_TW.inspector.textAlign}
            </label>
            <select
              value={widget.style.text_align ?? 'left'}
              onChange={(e) =>
                patchStyle({ text_align: e.target.value as 'left' | 'center' | 'right' })
              }
              className="w-full h-7 px-1 text-[11px] font-bold border border-slate-300 rounded bg-white"
            >
              <option value="left">靠左</option>
              <option value="center">置中</option>
              <option value="right">靠右</option>
            </select>
          </div>
        </div>

        <div className="flex items-center gap-3 pt-1">
          <label className="inline-flex items-center gap-1.5 text-[11px] font-bold text-slate-700 cursor-pointer">
            <input
              type="checkbox"
              checked={Boolean(widget.style.shadow_hard)}
              onChange={(e) => patchStyle({ shadow_hard: e.target.checked })}
            />
            <span>{ZH_TW.inspector.hardShadow}</span>
          </label>
          <label className="inline-flex items-center gap-1.5 text-[11px] font-bold text-slate-700 cursor-pointer">
            <input
              type="checkbox"
              checked={Boolean(widget.style.font_mono)}
              onChange={(e) => patchStyle({ font_mono: e.target.checked })}
            />
            <span>{ZH_TW.inspector.monoFont}</span>
          </label>
        </div>
      </div>

      {/* Refresh Strategy */}
      <div className="p-3 space-y-2">
        <span className="text-[11px] font-extrabold text-slate-700 uppercase block">
          {ZH_TW.inspector.refreshSection}
        </span>
        <label className="flex items-center justify-between text-xs font-bold text-slate-800 cursor-pointer">
          <span>{ZH_TW.inspector.partialRefresh}</span>
          <input
            type="checkbox"
            checked={widget.refresh.partial_enabled}
            onChange={(e) =>
              store.updateWidget(widget.id, (w) => ({
                ...w,
                refresh: { ...w.refresh, partial_enabled: e.target.checked },
              }))
            }
          />
        </label>
        <button
          type="button"
          onClick={() => store.triggerPartialRefresh([widget.id])}
          className="w-full h-8 text-xs font-bold rounded-md border border-slate-300 bg-slate-50 hover:bg-slate-100 text-slate-800 flex items-center justify-center gap-1.5"
        >
          <Zap size={13} />
          <span>{ZH_TW.inspector.testPartial}</span>
        </button>
      </div>
    </aside>
  );
};
