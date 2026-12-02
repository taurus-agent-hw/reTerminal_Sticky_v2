import React, { useEffect, useRef, useState } from 'react';
import {
  ChevronDown,
  Code2,
  CopyPlus,
  Cpu,
  Eye,
  Film,
  Fingerprint,
  Grid2x2,
  Link2,
  Maximize2,
  MoreHorizontal,
  PanelLeft,
  PanelRight,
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
  autoHideSidebars: boolean;
  leftDocked: boolean;
  rightDocked: boolean;
  onToggleAutoHide: () => void;
  onToggleLeftSidebar: () => void;
  onToggleRightSidebar: () => void;
}

export const TopToolbar: React.FC<TopToolbarProps> = ({
  store,
  onOpenExport,
  autoHideSidebars,
  leftDocked,
  rightDocked,
  onToggleAutoHide,
  onToggleLeftSidebar,
  onToggleRightSidebar,
}) => {
  const fileInputRef = useRef<HTMLInputElement>(null);
  const popoverRef = useRef<HTMLDivElement>(null);
  const [openMenu, setOpenMenu] = useState<'view' | 'more' | null>(null);
  const { activePage } = store;

  useEffect(() => {
    if (!openMenu) return;
    const onPointerDown = (e: MouseEvent) => {
      if (popoverRef.current && !popoverRef.current.contains(e.target as Node)) {
        setOpenMenu(null);
      }
    };
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape') setOpenMenu(null);
    };
    document.addEventListener('mousedown', onPointerDown);
    document.addEventListener('keydown', onKey);
    return () => {
      document.removeEventListener('mousedown', onPointerDown);
      document.removeEventListener('keydown', onKey);
    };
  }, [openMenu]);

  const handleImportClick = () => {
    setOpenMenu(null);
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
    <header
      ref={popoverRef}
      className="h-12 bg-white border-b border-slate-200 px-3 flex items-center justify-between gap-3 select-none shrink-0 z-40"
    >
      {/* Left Zone: Brand + Left Panel Toggle + Page Switcher */}
      <div className="flex items-center gap-2 min-w-0 shrink-0">
        <div className="flex items-center gap-2 pr-2 border-r border-slate-200 shrink-0">
          <img
            src="./logo.png"
            alt="Taurus Logo"
            className="w-7 h-7 rounded-lg object-contain bg-[#f6f5f0] border border-slate-200 p-0.5"
          />
          <div className="leading-none hidden sm:block">
            <div className="text-xs font-extrabold tracking-tight text-slate-900">
              {ZH_TW.app.brand}
            </div>
            <div className="text-[10px] font-mono-tabular text-slate-400 mt-0.5">
              v2.9 · {ZH_TW.app.copyright}
            </div>
          </div>
        </div>

        <button
          type="button"
          data-testid="toggle-left-sidebar-btn"
          title={leftDocked ? '收合左側欄 ( [ )' : '固定顯示左側欄 ( [ )'}
          onClick={onToggleLeftSidebar}
          className={`h-8 w-8 rounded-md border flex items-center justify-center transition-colors ${
            leftDocked
              ? 'bg-slate-100 border-slate-300 text-slate-900'
              : 'bg-white border-slate-200 text-slate-500 hover:text-slate-900 hover:bg-slate-50'
          }`}
        >
          <PanelLeft size={15} />
        </button>

        <div className="relative flex items-center shrink-0">
          <select
            aria-label={ZH_TW.toolbar.pages}
            data-testid="page-selector"
            value={activePage.id}
            onChange={(e) => store.selectPage(e.target.value)}
            className="appearance-none bg-slate-50 hover:bg-slate-100 border border-slate-200 rounded-md h-8 pl-2.5 pr-7 text-xs font-bold text-slate-800 cursor-pointer focus:outline-none focus:ring-2 focus:ring-blue-600/25 max-w-[184px] truncate"
          >
            {store.project.pages.map((p) => (
              <option key={p.id} value={p.id}>
                [{p.partition}] {p.name}
              </option>
            ))}
          </select>
          <ChevronDown
            size={13}
            className="text-slate-500 pointer-events-none absolute right-2"
          />
        </div>
      </div>

      {/* Center Zone: Core Studio Switches (Mode / Orientation / 1-bit vs 4G / View Popover) */}
      <div className="flex items-center gap-2 shrink-0">
        {/* Design vs Simulation Mode */}
        <div className="inline-flex bg-slate-100 p-0.5 rounded-lg border border-slate-200">
          <button
            type="button"
            data-testid="mode-edit-btn"
            onClick={() => store.setStudioMode('edit')}
            className={`h-7 px-2.5 text-xs font-bold rounded-md flex items-center gap-1.5 transition-colors whitespace-nowrap ${
              store.studioMode === 'edit'
                ? 'bg-white text-slate-900 shadow-xs'
                : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            <SquarePen size={12} />
            <span>{ZH_TW.toolbar.modeEdit}</span>
          </button>
          <button
            type="button"
            data-testid="mode-preview-btn"
            onClick={() => store.enterSimulationMode()}
            className={`h-7 px-2.5 text-xs font-bold rounded-md flex items-center gap-1.5 transition-colors whitespace-nowrap ${
              store.studioMode === 'preview'
                ? 'bg-blue-700 text-white shadow-xs'
                : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            <Play size={12} />
            <span>{ZH_TW.toolbar.modePreview}</span>
          </button>
        </div>

        {/* Orientation Toggle */}
        <div className="inline-flex bg-slate-100 p-0.5 rounded-lg border border-slate-200">
          <button
            type="button"
            title="直式 480×800"
            data-testid="orient-portrait-btn"
            onClick={() => store.setPageOrientation('portrait')}
            className={`h-7 px-2 text-xs font-bold rounded-md flex items-center gap-1 whitespace-nowrap ${
              activePage.orientation === 'portrait'
                ? 'bg-white text-slate-900 shadow-xs'
                : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            <Smartphone size={12} />
            <span>{ZH_TW.toolbar.portrait}</span>
          </button>
          <button
            type="button"
            title="橫式 800×480"
            data-testid="orient-landscape-btn"
            onClick={() => store.setPageOrientation('landscape')}
            className={`h-7 px-2 text-xs font-bold rounded-md flex items-center gap-1 whitespace-nowrap ${
              activePage.orientation === 'landscape'
                ? 'bg-white text-slate-900 shadow-xs'
                : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            <Tablet size={12} className="rotate-90" />
            <span>{ZH_TW.toolbar.landscape}</span>
          </button>
        </div>

        {/* 1-bit vs 4G Grayscale */}
        <div className="inline-flex items-center bg-slate-100 p-0.5 rounded-lg border border-slate-200">
          <button
            type="button"
            data-testid="display-1bit-btn"
            onClick={() => store.setPageDisplayMode('1bit_dither')}
            className={`h-7 px-2 text-xs font-bold rounded-md whitespace-nowrap transition-colors ${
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
            className={`h-7 px-2 text-xs font-bold rounded-md whitespace-nowrap transition-colors ${
              activePage.display_mode === '4g_grayscale'
                ? 'bg-slate-900 text-white shadow-xs'
                : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            {ZH_TW.toolbar.mode4G}
          </button>
        </div>

        {/* Consolidated View & Page Options Popover */}
        <div className="relative">
          <button
            type="button"
            data-testid="toolbar-view-menu-btn"
            onClick={() => setOpenMenu((m) => (m === 'view' ? null : 'view'))}
            className={`h-8 px-2.5 text-xs font-bold rounded-md border flex items-center gap-1.5 transition-colors whitespace-nowrap ${
              openMenu === 'view'
                ? 'bg-slate-900 border-slate-900 text-white'
                : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
            }`}
          >
            <Eye size={13} />
            <span>檢視</span>
            <ChevronDown size={11} />
          </button>

          {openMenu === 'view' && (
            <div
              data-testid="toolbar-view-popover"
              className="absolute right-0 mt-1.5 w-64 bg-white rounded-xl border border-slate-200 shadow-xl p-3 space-y-3 z-50"
            >
              {/* Zoom & Grid */}
              <div className="space-y-2">
                <div className="flex items-center justify-between text-xs">
                  <span className="font-bold text-slate-600">縮放比例</span>
                  <select
                    aria-label="檢視比例"
                    data-testid="zoom-preset-select"
                    value={store.zoomPreset}
                    onChange={(e) => store.setZoomPreset(e.target.value as ZoomPreset)}
                    className="h-7 bg-slate-50 border border-slate-200 rounded px-2 text-xs font-bold text-slate-800"
                  >
                    <option value="fit">{ZH_TW.toolbar.zoomFit}</option>
                    <option value="physical_1_1">{ZH_TW.toolbar.zoomPhysical}</option>
                    <option value="native_100">{ZH_TW.toolbar.zoomNative}</option>
                  </select>
                </div>

                <div className="flex items-center justify-between text-xs">
                  <span className="font-bold text-slate-600 flex items-center gap-1">
                    <Grid2x2 size={12} />
                    <span>網格吸附</span>
                  </span>
                  <select
                    aria-label="網格吸附"
                    value={store.gridSnap}
                    onChange={(e) => store.setGridSnap(Number(e.target.value) as GridSnap)}
                    className="h-7 bg-slate-50 border border-slate-200 rounded px-2 text-xs font-bold text-slate-800"
                  >
                    <option value={0}>{ZH_TW.toolbar.gridOff}</option>
                    <option value={4}>{ZH_TW.toolbar.grid4}</option>
                    <option value={8}>{ZH_TW.toolbar.grid8}</option>
                  </select>
                </div>
              </div>

              {/* Toggles */}
              <div className="border-t border-slate-100 pt-2.5 space-y-1">
                <button
                  type="button"
                  data-testid="sync-all-pages-toggle"
                  onClick={() => {
                    const next = !store.globalModeSync;
                    store.setGlobalModeSync(next);
                    if (next) {
                      store.applyDisplayModeToAllPages();
                    } else {
                      store.showToast('已改為單頁獨立顯示模式');
                    }
                  }}
                  className="w-full px-2 py-1.5 rounded-md hover:bg-slate-50 flex items-center justify-between text-xs font-bold text-slate-700"
                >
                  <span className="flex items-center gap-2">
                    <Link2 size={13} />
                    <span>全頁同步 1-bit / 4G</span>
                  </span>
                  <span className={`text-[10px] px-1.5 py-0.5 rounded ${store.globalModeSync ? 'bg-blue-100 text-blue-800' : 'bg-slate-100 text-slate-500'}`}>
                    {store.globalModeSync ? '開' : '關'}
                  </span>
                </button>

                <button
                  type="button"
                  data-testid="shell-toggle-btn"
                  onClick={() => store.setShowHardwareShell(!store.showHardwareShell)}
                  className="w-full px-2 py-1.5 rounded-md hover:bg-slate-50 flex items-center justify-between text-xs font-bold text-slate-700"
                >
                  <span className="flex items-center gap-2">
                    <Cpu size={13} />
                    <span>實體機身外殼</span>
                  </span>
                  <span className={`text-[10px] px-1.5 py-0.5 rounded ${store.showHardwareShell ? 'bg-slate-900 text-white' : 'bg-slate-100 text-slate-500'}`}>
                    {store.showHardwareShell ? '顯示' : '隱藏'}
                  </span>
                </button>

                <button
                  type="button"
                  data-testid="thumb-guard-btn"
                  onClick={() => store.setShowThumbGuard(!store.showThumbGuard)}
                  className="w-full px-2 py-1.5 rounded-md hover:bg-slate-50 flex items-center justify-between text-xs font-bold text-slate-700"
                >
                  <span className="flex items-center gap-2">
                    <Fingerprint size={13} />
                    <span>9mm 指腹熱區環</span>
                  </span>
                  <span className={`text-[10px] px-1.5 py-0.5 rounded ${store.showThumbGuard ? 'bg-amber-100 text-amber-900' : 'bg-slate-100 text-slate-500'}`}>
                    {store.showThumbGuard ? '開' : '關'}
                  </span>
                </button>

                <button
                  type="button"
                  data-testid="pixel-preview-btn"
                  onClick={() => store.setPixelPreviewOverlay(!store.pixelPreviewOverlay)}
                  className="w-full px-2 py-1.5 rounded-md hover:bg-slate-50 flex items-center justify-between text-xs font-bold text-slate-700"
                >
                  <span className="flex items-center gap-2">
                    <ScanEye size={13} />
                    <span>光柵化像素預覽</span>
                  </span>
                  <span className={`text-[10px] px-1.5 py-0.5 rounded ${store.pixelPreviewOverlay ? 'bg-indigo-100 text-indigo-800' : 'bg-slate-100 text-slate-500'}`}>
                    {store.pixelPreviewOverlay ? '開' : '關'}
                  </span>
                </button>
              </div>

              {/* Page Management */}
              <div className="border-t border-slate-100 pt-2.5 grid grid-cols-3 gap-1.5">
                <button
                  type="button"
                  onClick={() => {
                    store.addNewPage(activePage.partition);
                    setOpenMenu(null);
                  }}
                  className="h-8 rounded-md border border-slate-200 hover:bg-slate-50 text-[11px] font-bold text-slate-700 flex items-center justify-center gap-1"
                >
                  <Plus size={12} />
                  <span>新增頁</span>
                </button>
                <button
                  type="button"
                  onClick={() => {
                    store.duplicateActivePage();
                    setOpenMenu(null);
                  }}
                  className="h-8 rounded-md border border-slate-200 hover:bg-slate-50 text-[11px] font-bold text-slate-700 flex items-center justify-center gap-1"
                >
                  <CopyPlus size={12} />
                  <span>複製頁</span>
                </button>
                <button
                  type="button"
                  onClick={() => {
                    store.deleteActivePage();
                    setOpenMenu(null);
                  }}
                  className="h-8 rounded-md border border-slate-200 hover:bg-red-50 hover:text-red-600 text-[11px] font-bold text-slate-600 flex items-center justify-center gap-1"
                >
                  <Trash2 size={12} />
                  <span>刪除頁</span>
                </button>
              </div>
            </div>
          )}
        </div>
      </div>

      {/* Right Zone: Auto-Hide Sidebars + Undo/Redo + Export + More Popover + Right Panel Toggle */}
      <div className="flex items-center gap-1.5 shrink-0">
        <button
          type="button"
          data-testid="toggle-autohide-btn"
          title="開啟後自動隱藏左右側欄，滑鼠移至畫面邊緣自動展開（快捷鍵 \）"
          onClick={onToggleAutoHide}
          className={`h-8 px-2.5 text-xs font-bold rounded-md border flex items-center gap-1.5 transition-colors whitespace-nowrap ${
            autoHideSidebars
              ? 'bg-slate-900 border-slate-900 text-white shadow-xs'
              : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
          }`}
        >
          <Maximize2 size={12} />
          <span>自動隱藏</span>
        </button>

        <div className="hidden md:flex items-center gap-1">
          <button
            type="button"
            title="復原 (Ctrl+Z)"
            disabled={!store.canUndo}
            onClick={store.undo}
            className="h-8 w-8 flex items-center justify-center rounded-md border border-slate-200 text-slate-700 hover:bg-slate-50 disabled:opacity-30"
          >
            <Undo2 size={13} />
          </button>
          <button
            type="button"
            title="重做 (Ctrl+Shift+Z)"
            disabled={!store.canRedo}
            onClick={store.redo}
            className="h-8 w-8 flex items-center justify-center rounded-md border border-slate-200 text-slate-700 hover:bg-slate-50 disabled:opacity-30"
          >
            <Redo2 size={13} />
          </button>
        </div>

        <button
          type="button"
          data-testid="open-export-btn"
          onClick={onOpenExport}
          className="h-8 px-3 text-xs font-bold rounded-md bg-blue-700 hover:bg-blue-800 text-white flex items-center gap-1.5 whitespace-nowrap shadow-xs"
        >
          <Code2 size={13} />
          <span>{ZH_TW.toolbar.exportCode}</span>
        </button>

        {/* More Actions Popover */}
        <div className="relative">
          <button
            type="button"
            data-testid="toolbar-more-menu-btn"
            title="更多工具"
            onClick={() => setOpenMenu((m) => (m === 'more' ? null : 'more'))}
            className={`h-8 w-8 rounded-md border flex items-center justify-center transition-colors ${
              openMenu === 'more'
                ? 'bg-slate-900 border-slate-900 text-white'
                : 'bg-white border-slate-200 text-slate-700 hover:bg-slate-50'
            }`}
          >
            <MoreHorizontal size={15} />
          </button>

          {openMenu === 'more' && (
            <div
              data-testid="toolbar-more-popover"
              className="absolute right-0 mt-1.5 w-48 bg-white rounded-xl border border-slate-200 shadow-xl p-1.5 space-y-1 z-50"
            >
              <button
                type="button"
                data-testid="macro-panel-btn"
                onClick={() => {
                  store.setMacroPanelOpen(!store.macroPanelOpen);
                  setOpenMenu(null);
                }}
                className="w-full px-2.5 py-2 rounded-lg hover:bg-slate-50 text-xs font-bold text-slate-700 flex items-center justify-between"
              >
                <span className="flex items-center gap-2">
                  <Film size={13} />
                  <span>互動流程錄製</span>
                </span>
                {store.macroPanelOpen && (
                  <span className="w-2 h-2 rounded-full bg-rose-500" />
                )}
              </button>
              <button
                type="button"
                onClick={handleImportClick}
                className="w-full px-2.5 py-2 rounded-lg hover:bg-slate-50 text-xs font-bold text-slate-700 flex items-center gap-2"
              >
                <Upload size={13} />
                <span>{ZH_TW.toolbar.importJson}</span>
              </button>
              <div className="my-1 border-t border-slate-100" />
              <a
                href="./flash/"
                onClick={() => setOpenMenu(null)}
                className="w-full px-2.5 py-2 rounded-lg hover:bg-emerald-50 text-xs font-bold text-emerald-700 flex items-center gap-2"
              >
                <span>⚡ Web USB 線上刷機</span>
              </a>
              <a
                href="./flash/sync.html"
                onClick={() => setOpenMenu(null)}
                className="w-full px-2.5 py-2 rounded-lg hover:bg-slate-100 text-xs font-bold text-slate-700 flex items-center gap-2"
              >
                <span>📱 藍芽 / USB 控制中心</span>
              </a>
              <a
                href="https://buymeacoffee.com/taurus.lhw"
                target="_blank"
                rel="noopener noreferrer"
                onClick={() => setOpenMenu(null)}
                className="w-full px-2.5 py-2 rounded-lg hover:bg-amber-50 text-xs font-bold text-amber-800 flex items-center gap-2"
              >
                <span>☕ 請作者喝杯咖啡</span>
              </a>
              <div className="my-1 border-t border-slate-100" />
              <button
                type="button"
                onClick={() => {
                  store.resetToDefaults();
                  setOpenMenu(null);
                }}
                className="w-full px-2.5 py-2 rounded-lg hover:bg-red-50 hover:text-red-700 text-xs font-bold text-slate-600 flex items-center gap-2"
              >
                <RotateCcw size={13} />
                <span>{ZH_TW.toolbar.resetDemo}</span>
              </button>
            </div>
          )}
        </div>

        <input
          ref={fileInputRef}
          type="file"
          accept=".json,.stickyui.json"
          onChange={handleFileChange}
          className="hidden"
        />

        <a
          href="./flash/"
          title="Web USB 線上刷機中心"
          className="hidden lg:inline-flex items-center gap-1 h-8 px-2.5 rounded-md border border-emerald-200 bg-emerald-50 hover:bg-emerald-100 text-emerald-800 text-xs font-bold transition-colors"
        >
          <span>⚡ 刷機</span>
        </a>
        <a
          href="./flash/sync.html"
          title="藍芽 / USB 隨身控制中心"
          className="hidden lg:inline-flex items-center gap-1 h-8 px-2.5 rounded-md border border-slate-200 bg-white hover:bg-slate-50 text-slate-700 text-xs font-bold transition-colors"
        >
          <span>📱 同步</span>
        </a>
        <a
          href="https://buymeacoffee.com/taurus.lhw"
          target="_blank"
          rel="noopener noreferrer"
          title="請作者喝杯咖啡 (Buy Me a Coffee)"
          className="hidden xl:inline-flex items-center gap-1 h-8 px-2.5 rounded-md border border-amber-300 bg-[#FFDD00] hover:bg-[#f2d200] text-slate-900 text-xs font-bold transition-colors"
        >
          <span>☕</span>
        </a>

        <button
          type="button"
          data-testid="toggle-right-sidebar-btn"
          title={rightDocked ? '收合右側欄 ( ] )' : '固定顯示右側欄 ( ] )'}
          onClick={onToggleRightSidebar}
          className={`h-8 w-8 rounded-md border flex items-center justify-center transition-colors ${
            rightDocked
              ? 'bg-slate-100 border-slate-300 text-slate-900'
              : 'bg-white border-slate-200 text-slate-500 hover:text-slate-900 hover:bg-slate-50'
          }`}
        >
          <PanelRight size={15} />
        </button>
      </div>
    </header>
  );
};
