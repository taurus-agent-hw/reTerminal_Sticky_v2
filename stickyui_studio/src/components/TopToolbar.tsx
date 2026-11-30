import React, { useEffect, useRef, useState } from 'react';
import {
  ChevronDown,
  Code2,
  Coffee,
  CopyPlus,
  Cpu,
  Film,
  Fingerprint,
  Grid2x2,
  Link2,
  Play,
  Plus,
  Redo2,
  RotateCcw,
  ScanEye,
  Smartphone,
  SquarePen,
  Tablet,
  Trash2,
  Undo2,
  Upload,
} from 'lucide-react';
import { ZH_TW } from '../i18n/zhTw';
import { StudioStore } from '../store/useStudioStore';
import { GridSnap, ZoomPreset } from '../types/studio';

interface TopToolbarProps {
  store: StudioStore;
  onOpenExport: () => void;
}

export const TopToolbar: React.FC<TopToolbarProps> = ({ store, onOpenExport }) => {
  const fileInputRef = useRef<HTMLInputElement>(null);
  const [viewMenuOpen, setViewMenuOpen] = useState(false);
  const viewMenuRef = useRef<HTMLDivElement>(null);
  useEffect(() => {
    if (!viewMenuOpen) return;
    const onDocDown = (e: MouseEvent) => {
      if (viewMenuRef.current && !viewMenuRef.current.contains(e.target as Node)) setViewMenuOpen(false);
    };
    document.addEventListener('mousedown', onDocDown);
    return () => document.removeEventListener('mousedown', onDocDown);
  }, [viewMenuOpen]);
  const activeHelperCount = (store.gridSnap > 0 ? 1 : 0) + (store.showThumbGuard ? 1 : 0) + (store.showHardwareShell ? 1 : 0) + (store.pixelPreviewOverlay ? 1 : 0);
  const { activePage } = store;

  const handleImportClick = () => {
    fileInputRef.current?.click();
  };

  const handleFileChange = (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (!file) return;
    const reader = new FileReader();
    reader.onload = () => {
      if (typeof reader.result === 'string') {
        store.importProjectJson(reader.result);
      }
    };
    reader.readAsText(file);
    e.target.value = '';
  };

  return (
    <header className="h-12 bg-white border-b border-slate-200 px-2 flex items-center justify-between gap-1 select-none shrink-0 z-30">
      {/* Left: Brand + Page Switcher */}
      <div className="flex items-center gap-1 min-w-0 shrink-0">
        <div className="flex items-center gap-1.5 pr-1.5 border-r border-slate-200 shrink-0">
          <div className="w-6 h-6 rounded-md bg-slate-900 text-white flex items-center justify-center font-mono text-[11px] font-extrabold">
            S
          </div>
          <div className="leading-none">
            <div className="text-[11px] font-extrabold tracking-tight text-slate-900">
              {ZH_TW.app.brand}
            </div>
            <div className="text-[9px] font-mono-tabular text-slate-500 mt-0.5">
              {ZH_TW.app.copyright}
            </div>
          </div>
        </div>

        {/* Page Selector */}
        <div className="relative flex items-center shrink-0">
          <select
            aria-label={ZH_TW.toolbar.pages}
            data-testid="page-selector"
            value={activePage.id}
            onChange={(e) => store.selectPage(e.target.value)}
            className="appearance-none bg-slate-50 hover:bg-slate-100 border border-slate-300 rounded-md h-7 pl-2 pr-5 text-[11px] font-bold text-slate-800 cursor-pointer focus:outline-none focus:ring-2 focus:ring-blue-600/30 max-w-[144px] truncate"
          >
            {store.project.pages.map((p) => (
              <option key={p.id} value={p.id}>
                [{p.partition}] {p.name}
              </option>
            ))}
          </select>
          <ChevronDown
            size={11}
            className="text-slate-500 pointer-events-none absolute right-1.5"
          />
        </div>

        <div className="flex items-center gap-0.5 shrink-0">
          <button
            type="button"
            title={ZH_TW.toolbar.newPage}
            onClick={() => store.addNewPage(activePage.partition)}
            className="h-7 w-6 flex items-center justify-center rounded border border-slate-200 hover:bg-slate-100 text-slate-700"
          >
            <Plus size={12} />
          </button>
          <button
            type="button"
            title={ZH_TW.toolbar.duplicatePage}
            onClick={store.duplicateActivePage}
            className="h-7 w-6 flex items-center justify-center rounded border border-slate-200 hover:bg-slate-100 text-slate-700"
          >
            <CopyPlus size={12} />
          </button>
          <button
            type="button"
            title={ZH_TW.toolbar.deletePage}
            onClick={store.deleteActivePage}
            className="h-7 w-6 flex items-center justify-center rounded border border-slate-200 hover:bg-red-50 hover:text-red-600 text-slate-600"
          >
            <Trash2 size={12} />
          </button>
        </div>
      </div>

      {/* Center: Mode (Design / Simulate), Orientation, Instant 1-bit / 4G + Global Sync, Zoom & Helpers */}
      <div className="flex items-center gap-1 shrink-0">
        {/* Edit vs Simulation Mode */}
        <div className="inline-flex bg-slate-100 p-0.5 rounded-md border border-slate-200">
          <button
            type="button"
            data-testid="mode-edit-btn"
            onClick={() => store.setStudioMode('edit')}
            className={`h-6 px-1.5 text-[11px] font-bold rounded flex items-center gap-1 transition-colors whitespace-nowrap ${
              store.studioMode === 'edit'
                ? 'bg-white text-slate-900 shadow-xs'
                : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            <SquarePen size={11} />
            <span>{ZH_TW.toolbar.modeEdit}</span>
          </button>
          <button
            type="button"
            data-testid="mode-preview-btn"
            onClick={() => store.enterSimulationMode()}
            className={`h-6 px-1.5 text-[11px] font-bold rounded flex items-center gap-1 transition-colors whitespace-nowrap ${
              store.studioMode === 'preview'
                ? 'bg-blue-700 text-white shadow-xs'
                : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            <Play size={11} />
            <span>{ZH_TW.toolbar.modePreview}</span>
          </button>
        </div>

        {/* Orientation Toggle */}
        <div className="inline-flex bg-slate-100 p-0.5 rounded-md border border-slate-200">
          <button
            type="button"
            title="直式 480×800"
            data-testid="orient-portrait-btn"
            onClick={() => store.setPageOrientation('portrait')}
            className={`h-6 px-1.5 text-[11px] font-bold rounded flex items-center gap-0.5 whitespace-nowrap ${
              activePage.orientation === 'portrait'
                ? 'bg-white text-slate-900 shadow-xs'
                : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            <Smartphone size={11} />
            <span>{ZH_TW.toolbar.portrait}</span>
          </button>
          <button
            type="button"
            title="橫式 800×480（逆時針 90°）"
            data-testid="orient-landscape-btn"
            onClick={() => store.setPageOrientation('landscape')}
            className={`h-6 px-1.5 text-[11px] font-bold rounded flex items-center gap-0.5 whitespace-nowrap ${
              activePage.orientation === 'landscape'
                ? 'bg-white text-slate-900 shadow-xs'
                : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            <Tablet size={11} className="rotate-90" />
            <span>{ZH_TW.toolbar.landscape}</span>
          </button>
        </div>

        {/* Instant 1-bit vs 4G Grayscale Switcher + Global Sync Toggle */}
        <div className="inline-flex items-center bg-slate-100 p-0.5 rounded-md border border-slate-200">
          <button
            type="button"
            data-testid="display-1bit-btn"
            onClick={() => store.setPageDisplayMode('1bit_dither')}
            className={`h-6 px-1.5 text-[11px] font-bold rounded whitespace-nowrap transition-colors ${
              activePage.display_mode === '1bit_dither'
                ? 'bg-slate-900 text-white shadow-xs'
                : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            {ZH_TW.toolbar.mode1Bit}
          </button>
          <button
            type="button"
            data-testid="display-4g-btn"
            onClick={() => store.setPageDisplayMode('4g_grayscale')}
            className={`h-6 px-1.5 text-[11px] font-bold rounded whitespace-nowrap transition-colors ${
              activePage.display_mode === '4g_grayscale'
                ? 'bg-slate-900 text-white shadow-xs'
                : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            {ZH_TW.toolbar.mode4G}
          </button>
          <button
            type="button"
            data-testid="sync-all-pages-toggle"
            title={
              store.globalModeSync
                ? '全頁同步已開啟：切換 1-bit / 4灰階將即時套用至所有頁面'
                : '僅套用目前頁面（點擊可開啟全頁同步）'
            }
            onClick={() => {
              const next = !store.globalModeSync;
              store.setGlobalModeSync(next);
              if (next) {
                store.applyDisplayModeToAllPages();
              } else {
                store.showToast('已改為單頁獨立顯示模式');
              }
            }}
            className={`h-6 px-1.5 ml-0.5 text-[10px] font-bold rounded flex items-center gap-0.5 whitespace-nowrap ${
              store.globalModeSync
                ? 'bg-blue-100 text-blue-800 border border-blue-200'
                : 'text-slate-500 hover:text-slate-900'
            }`}
          >
            <Link2 size={10} />
            <span>全頁</span>
          </button>
        </div>

        {/* Zoom + Grid Snap */}
        <select
          aria-label="檢視比例"
          data-testid="zoom-preset-select"
          value={store.zoomPreset}
          onChange={(e) => store.setZoomPreset(e.target.value as ZoomPreset)}
          className="h-7 bg-slate-50 border border-slate-200 rounded px-1 text-[11px] font-bold text-slate-700 cursor-pointer"
        >
          <option value="fit">{ZH_TW.toolbar.zoomFit}</option>
          <option value="physical_1_1">{ZH_TW.toolbar.zoomPhysical}</option>
          <option value="native_100">{ZH_TW.toolbar.zoomNative}</option>
        </select>

        {/* Consolidated View Helpers Popover */}
        <div ref={viewMenuRef} className="relative">
          <button
            type="button"
            data-testid="view-helpers-btn"
            onClick={() => setViewMenuOpen((v) => !v)}
            className={`h-7 px-2 text-[11px] font-bold rounded border flex items-center gap-1 whitespace-nowrap ${
              viewMenuOpen
                ? 'bg-slate-900 border-slate-900 text-white'
                : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
            }`}
          >
            <Grid2x2 size={12} />
            <span>檢視輔助</span>
            {activeHelperCount > 0 && (
              <span className={`text-[10px] px-1 rounded ${viewMenuOpen ? 'bg-white/20 text-white' : 'bg-slate-200 text-slate-800'}`}>
                {activeHelperCount}
              </span>
            )}
            <ChevronDown size={11} />
          </button>

          {viewMenuOpen && (
            <div className="absolute right-0 mt-1.5 w-56 bg-white border border-slate-200 rounded-lg shadow-xl p-2.5 z-50 space-y-2">
              <div className="flex items-center justify-between gap-2 pb-2 border-b border-slate-100">
                <span className="text-[11px] font-bold text-slate-700 flex items-center gap-1">
                  <Grid2x2 size={12} /> 網格吸附
                </span>
                <select
                  aria-label="網格吸附"
                  value={store.gridSnap}
                  onChange={(e) => store.setGridSnap(Number(e.target.value) as GridSnap)}
                  className="h-6 bg-slate-50 border border-slate-200 rounded px-1.5 text-[11px] font-bold text-slate-800 cursor-pointer"
                >
                  <option value={0}>{ZH_TW.toolbar.gridOff}</option>
                  <option value={4}>{ZH_TW.toolbar.grid4}</option>
                  <option value={8}>{ZH_TW.toolbar.grid8}</option>
                </select>
              </div>

              <button
                type="button"
                data-testid="thumb-guard-btn"
                onClick={() => store.setShowThumbGuard(!store.showThumbGuard)}
                className={`w-full h-7 px-2 text-[11px] font-bold rounded border flex items-center justify-between ${
                  store.showThumbGuard
                    ? 'bg-amber-50 border-amber-400 text-amber-900'
                    : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
                }`}
              >
                <span className="flex items-center gap-1.5"><Fingerprint size={12} /> 9mm 拇指熱區</span>
                <span>{store.showThumbGuard ? '開' : '關'}</span>
              </button>

              <button
                type="button"
                data-testid="shell-toggle-btn"
                onClick={() => store.setShowHardwareShell(!store.showHardwareShell)}
                className={`w-full h-7 px-2 text-[11px] font-bold rounded border flex items-center justify-between ${
                  store.showHardwareShell
                    ? 'bg-slate-900 border-slate-900 text-white'
                    : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
                }`}
              >
                <span className="flex items-center gap-1.5"><Cpu size={12} /> 實體機身外殼</span>
                <span>{store.showHardwareShell ? '開' : '關'}</span>
              </button>

              <button
                type="button"
                data-testid="pixel-preview-btn"
                onClick={() => store.setPixelPreviewOverlay(!store.pixelPreviewOverlay)}
                className={`w-full h-7 px-2 text-[11px] font-bold rounded border flex items-center justify-between ${
                  store.pixelPreviewOverlay
                    ? 'bg-indigo-700 border-indigo-700 text-white'
                    : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
                }`}
              >
                <span className="flex items-center gap-1.5"><ScanEye size={12} /> 真實像素預覽</span>
                <span>{store.pixelPreviewOverlay ? '開' : '關'}</span>
              </button>
            </div>
          )}
        </div>
      </div>

      {/* Right: Undo/Redo, Macro, Import, Reset, Export */}
      <div className="flex items-center gap-1 shrink-0">
        <button
          type="button"
          title="復原 (Ctrl+Z)"
          disabled={!store.canUndo}
          onClick={store.undo}
          className="h-7 w-6 flex items-center justify-center rounded border border-slate-200 text-slate-700 hover:bg-slate-100 disabled:opacity-35"
        >
          <Undo2 size={12} />
        </button>
        <button
          type="button"
          title="重做 (Ctrl+Shift+Z)"
          disabled={!store.canRedo}
          onClick={store.redo}
          className="h-7 w-6 flex items-center justify-center rounded border border-slate-200 text-slate-700 hover:bg-slate-100 disabled:opacity-35"
        >
          <Redo2 size={12} />
        </button>

        <button
          type="button"
          data-testid="macro-panel-btn"
          title={ZH_TW.toolbar.recordFlow}
          onClick={() => store.setMacroPanelOpen(!store.macroPanelOpen)}
          className={`h-7 px-1.5 text-[11px] font-bold rounded border flex items-center gap-0.5 whitespace-nowrap ${
            store.macroPanelOpen
              ? 'bg-rose-50 border-rose-400 text-rose-800'
              : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
          }`}
        >
          <Film size={12} />
          <span>錄製</span>
        </button>

        <button
          type="button"
          title={ZH_TW.toolbar.importJson}
          onClick={handleImportClick}
          className="h-7 w-6 flex items-center justify-center rounded border border-slate-200 text-slate-700 hover:bg-slate-100"
        >
          <Upload size={12} />
        </button>
        <input
          ref={fileInputRef}
          type="file"
          accept=".json,.stickyui.json"
          onChange={handleFileChange}
          className="hidden"
        />

        <button
          type="button"
          title={ZH_TW.toolbar.resetDemo}
          onClick={store.resetToDefaults}
          className="h-7 w-6 flex items-center justify-center rounded border border-slate-200 text-slate-600 hover:bg-slate-100"
        >
          <RotateCcw size={12} />
        </button>

        <a
          href="https://buymeacoffee.com/taurus.lhw"
          target="_blank"
          rel="noopener noreferrer"
          title="贊助作者 Taurus x LHW (Buy Me a Coffee)"
          className="h-7 px-2 text-[11px] font-bold rounded bg-[#FFDD00] hover:bg-[#f2d000] text-slate-900 border border-amber-400 flex items-center gap-1 whitespace-nowrap shadow-xs"
        >
          <Coffee size={12} />
          <span className="hidden xl:inline">贊助</span>
        </a>

        <button
          type="button"
          data-testid="open-export-btn"
          onClick={onOpenExport}
          className="h-7 px-2.5 text-[11px] font-bold rounded bg-blue-700 hover:bg-blue-800 text-white flex items-center gap-1 whitespace-nowrap shadow-xs"
        >
          <Code2 size={12} />
          <span>{ZH_TW.toolbar.exportCode}</span>
        </button>
      </div>
    </header>
  );
};
