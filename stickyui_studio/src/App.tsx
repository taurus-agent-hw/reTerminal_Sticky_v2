import { useCallback, useEffect, useRef, useState } from 'react';
import { ChevronLeft, ChevronRight } from 'lucide-react';
import { CanvasStage } from './components/CanvasStage';
import { ExportModal } from './components/ExportModal';
import { LeftSidebar } from './components/LeftSidebar';
import { MacroRecorderPanel } from './components/MacroRecorderPanel';
import { RightInspector } from './components/RightInspector';
import { SavePrefabModal } from './components/SavePrefabModal';
import { TopToolbar } from './components/TopToolbar';
import { useStudioStore } from './store/useStudioStore';

export default function App() {
  const store = useStudioStore();
  const [exportOpen, setExportOpen] = useState(false);
  const [savePrefabOpen, setSavePrefabOpen] = useState(false);

  // Auto-hide & collapsible sidebars state
  const [autoHideSidebars, setAutoHideSidebars] = useState(false);
  const [leftPinned, setLeftPinned] = useState(true);
  const [rightPinned, setRightPinned] = useState(true);
  const [leftHoverOpen, setLeftHoverOpen] = useState(false);
  const [rightHoverOpen, setRightHoverOpen] = useState(false);

  const leftHideTimer = useRef<number | null>(null);
  const rightHideTimer = useRef<number | null>(null);

  const openLeftHover = useCallback(() => {
    if (leftHideTimer.current !== null) {
      window.clearTimeout(leftHideTimer.current);
      leftHideTimer.current = null;
    }
    setLeftHoverOpen(true);
  }, []);

  const scheduleLeftHide = useCallback(() => {
    if (leftHideTimer.current !== null) window.clearTimeout(leftHideTimer.current);
    leftHideTimer.current = window.setTimeout(() => {
      setLeftHoverOpen(false);
    }, 240);
  }, []);

  const openRightHover = useCallback(() => {
    if (rightHideTimer.current !== null) {
      window.clearTimeout(rightHideTimer.current);
      rightHideTimer.current = null;
    }
    setRightHoverOpen(true);
  }, []);

  const scheduleRightHide = useCallback(() => {
    if (rightHideTimer.current !== null) window.clearTimeout(rightHideTimer.current);
    rightHideTimer.current = window.setTimeout(() => {
      setRightHoverOpen(false);
    }, 240);
  }, []);

  const toggleAutoHide = useCallback(() => {
    setAutoHideSidebars((prev) => {
      const next = !prev;
      setLeftHoverOpen(false);
      setRightHoverOpen(false);
      store.showToast(next ? '已開啟自動隱藏側欄（滑至兩側邊緣展開）' : '已固定顯示左右側欄');
      return next;
    });
  }, [store]);

  const toggleLeftSidebar = useCallback(() => {
    if (autoHideSidebars) {
      setAutoHideSidebars(false);
      setLeftPinned(true);
      setLeftHoverOpen(false);
      return;
    }
    setLeftPinned((p) => !p);
    setLeftHoverOpen(false);
  }, [autoHideSidebars]);

  const toggleRightSidebar = useCallback(() => {
    if (autoHideSidebars) {
      setAutoHideSidebars(false);
      setRightPinned(true);
      setRightHoverOpen(false);
      return;
    }
    setRightPinned((p) => !p);
    setRightHoverOpen(false);
  }, [autoHideSidebars]);

  useEffect(() => {
    return () => {
      if (leftHideTimer.current !== null) window.clearTimeout(leftHideTimer.current);
      if (rightHideTimer.current !== null) window.clearTimeout(rightHideTimer.current);
    };
  }, []);

  const leftDocked = !autoHideSidebars && leftPinned;
  const rightDocked = !autoHideSidebars && rightPinned;
  const leftFloatingVisible = !leftDocked && leftHoverOpen;
  const rightFloatingVisible = !rightDocked && rightHoverOpen;

  // Global Figma-grade keyboard shortcuts + sidebar focus shortcuts ([, ], \)
  useEffect(() => {
    const onKeyDown = (e: KeyboardEvent) => {
      const target = e.target as HTMLElement | null;
      const isEditingText =
        target instanceof HTMLInputElement ||
        target instanceof HTMLTextAreaElement ||
        target instanceof HTMLSelectElement ||
        target?.isContentEditable;
      if (isEditingText) return;

      const mod = e.ctrlKey || e.metaKey;

      if (!mod && !e.altKey && e.key === '\\') {
        e.preventDefault();
        toggleAutoHide();
        return;
      }
      if (!mod && !e.altKey && e.key === '[') {
        e.preventDefault();
        toggleLeftSidebar();
        return;
      }
      if (!mod && !e.altKey && e.key === ']') {
        e.preventDefault();
        toggleRightSidebar();
        return;
      }

      if (mod && e.key.toLowerCase() === 'z' && !e.shiftKey) {
        e.preventDefault();
        store.undo();
        return;
      }
      if ((mod && e.key.toLowerCase() === 'z' && e.shiftKey) || (mod && e.key.toLowerCase() === 'y')) {
        e.preventDefault();
        store.redo();
        return;
      }
      if (store.studioMode === 'preview' && store.simSource === 'firmware') {
        if (e.key === 'ArrowUp') {
          e.preventDefault();
          store.dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_UP', hold: 'short' });
          return;
        }
        if (e.key === 'ArrowDown') {
          e.preventDefault();
          store.dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_DOWN', hold: 'short' });
          return;
        }
        if (e.key === 'Enter') {
          e.preventDefault();
          store.dispatchFirmware({ type: 'PRESS_KEY', key: 'KEY_OK', hold: 'short' });
          return;
        }
        if (!mod && !e.altKey && e.key.toLowerCase() === 'm') {
          e.preventDefault();
          store.dispatchFirmware({ type: 'TOGGLE_MENU' });
          return;
        }
        if (e.key === 'Escape') {
          e.preventDefault();
          if (store.firmwareSim.menuOpen) {
            store.dispatchFirmware({ type: 'TOGGLE_MENU', open: false });
          } else if (store.firmwareSim.slot === 'ota_0' && store.firmwareSim.ota0SubView !== 'dashboard') {
            store.dispatchFirmware({ type: 'EXIT_OTA0_SUBVIEW' });
          } else if (store.firmwareSim.slot === 'ota_1' && store.firmwareSim.haDetailDevIdx !== null) {
            store.dispatchFirmware({ type: 'HA_OPEN_DETAIL', idx: null });
          } else if (store.firmwareSim.slot === 'ota_2' && store.firmwareSim.ota2View === 'reader') {
            store.dispatchFirmware({ type: 'READER_BACK_SHELF' });
          }
          return;
        }
        return;
      }
      if (store.studioMode !== 'edit') return;

      if (e.key === 'Escape') {
        store.setEditingWidgetId(null);
        store.setDrawingTool('select');
        store.setSelectedIds([]);
        return;
      }

      if (!mod && !e.altKey) {
        const k = e.key.toLowerCase();
        if (k === 'v') {
          store.setDrawingTool('select');
          return;
        }
        if (k === 'r') {
          store.setDrawingTool('rect');
          return;
        }
        if (k === 'o') {
          store.setDrawingTool('ellipse');
          return;
        }
        if (k === 'l') {
          store.setDrawingTool('line');
          return;
        }
        if (k === 't') {
          store.setDrawingTool('text');
          return;
        }
      }

      if (mod && e.key.toLowerCase() === 'c') {
        e.preventDefault();
        store.copySelected();
        return;
      }
      if (mod && e.key.toLowerCase() === 'v') {
        e.preventDefault();
        store.pasteClipboard();
        return;
      }
      if (mod && e.key.toLowerCase() === 'd') {
        e.preventDefault();
        store.duplicateSelected();
        return;
      }
      if (mod && e.key.toLowerCase() === 'g' && !e.shiftKey) {
        e.preventDefault();
        store.groupSelected();
        return;
      }
      if (mod && e.key.toLowerCase() === 'g' && e.shiftKey) {
        e.preventDefault();
        store.ungroupSelected();
        return;
      }
      if (e.key === 'Delete' || e.key === 'Backspace') {
        if (store.selectedIds.length > 0) {
          e.preventDefault();
          store.deleteSelected();
        }
        return;
      }

      // Arrow keys: 1px micro-nudge, Shift + Arrow: 8px (or gridSnap) jump
      if (['ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight'].includes(e.key)) {
        if (store.selectedIds.length === 0) return;
        e.preventDefault();
        const step = e.shiftKey ? (store.gridSnap > 0 ? store.gridSnap : 8) : 1;
        if (e.key === 'ArrowUp') store.nudgeSelected(0, -step);
        if (e.key === 'ArrowDown') store.nudgeSelected(0, step);
        if (e.key === 'ArrowLeft') store.nudgeSelected(-step, 0);
        if (e.key === 'ArrowRight') store.nudgeSelected(step, 0);
      }
    };

    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [store, toggleAutoHide, toggleLeftSidebar, toggleRightSidebar]);

  return (
    <div className="h-screen w-screen flex flex-col overflow-hidden bg-slate-100 text-slate-900">
      <TopToolbar
        store={store}
        onOpenExport={() => setExportOpen(true)}
        autoHideSidebars={autoHideSidebars}
        leftDocked={leftDocked}
        rightDocked={rightDocked}
        onToggleAutoHide={toggleAutoHide}
        onToggleLeftSidebar={toggleLeftSidebar}
        onToggleRightSidebar={toggleRightSidebar}
      />

      <div className="relative flex-1 min-h-0 flex overflow-hidden">
        {/* Docked Left Sidebar */}
        {leftDocked && (
          <div className="h-full shrink-0 flex">
            <LeftSidebar
              store={store}
              pinned={true}
              onTogglePin={toggleLeftSidebar}
            />
          </div>
        )}

        {/* Auto-Hide / Collapsed Left Edge Trigger + Floating Drawer */}
        {!leftDocked && (
          <>
            <div
              data-testid="left-sidebar-edge-trigger"
              onMouseEnter={openLeftHover}
              onClick={openLeftHover}
              title="移入或點擊展開左側面板（[ 固定）"
              className="absolute left-0 top-0 bottom-0 w-3.5 z-30 flex items-center justify-start group cursor-pointer"
            >
              <div className="w-3.5 h-16 rounded-r-lg bg-white/90 border border-l-0 border-slate-300 shadow-xs flex items-center justify-center text-slate-500 group-hover:bg-slate-900 group-hover:text-white group-hover:border-slate-900 transition-colors">
                <ChevronRight size={12} />
              </div>
            </div>

            <div
              data-testid="left-sidebar-floating"
              onMouseEnter={openLeftHover}
              onMouseLeave={scheduleLeftHide}
              className={`absolute left-0 top-0 bottom-0 z-40 flex transition-transform duration-200 ease-out shadow-2xl ${
                leftFloatingVisible
                  ? 'translate-x-0 pointer-events-auto'
                  : '-translate-x-full pointer-events-none'
              }`}
            >
              <LeftSidebar
                store={store}
                pinned={false}
                onTogglePin={() => {
                  setAutoHideSidebars(false);
                  setLeftPinned(true);
                  setLeftHoverOpen(false);
                }}
              />
            </div>
          </>
        )}

        {/* Main Centered Canvas Stage */}
        <div className="flex-1 min-w-0 flex flex-col overflow-hidden">
          <CanvasStage store={store} onOpenSavePrefab={() => setSavePrefabOpen(true)} />
          <MacroRecorderPanel store={store} />
        </div>

        {/* Docked Right Inspector / Virtual Hardware Panel */}
        {rightDocked && (
          <div className="h-full shrink-0 flex">
            <RightInspector
              store={store}
              onOpenSavePrefab={() => setSavePrefabOpen(true)}
              pinned={true}
              onTogglePin={toggleRightSidebar}
            />
          </div>
        )}

        {/* Auto-Hide / Collapsed Right Edge Trigger + Floating Drawer */}
        {!rightDocked && (
          <>
            <div
              data-testid="right-sidebar-edge-trigger"
              onMouseEnter={openRightHover}
              onClick={openRightHover}
              title="移入或點擊展開右側面板（] 固定）"
              className="absolute right-0 top-0 bottom-0 w-3.5 z-30 flex items-center justify-end group cursor-pointer"
            >
              <div className="w-3.5 h-16 rounded-l-lg bg-white/90 border border-r-0 border-slate-300 shadow-xs flex items-center justify-center text-slate-500 group-hover:bg-slate-900 group-hover:text-white group-hover:border-slate-900 transition-colors">
                <ChevronLeft size={12} />
              </div>
            </div>

            <div
              data-testid="right-sidebar-floating"
              onMouseEnter={openRightHover}
              onMouseLeave={scheduleRightHide}
              className={`absolute right-0 top-0 bottom-0 z-40 flex transition-transform duration-200 ease-out shadow-2xl ${
                rightFloatingVisible
                  ? 'translate-x-0 pointer-events-auto'
                  : 'translate-x-full pointer-events-none'
              }`}
            >
              <RightInspector
                store={store}
                onOpenSavePrefab={() => setSavePrefabOpen(true)}
                pinned={false}
                onTogglePin={() => {
                  setAutoHideSidebars(false);
                  setRightPinned(true);
                  setRightHoverOpen(false);
                }}
              />
            </div>
          </>
        )}
      </div>

      {/* Transient Studio Toast Feedback */}
      {store.toastMessage && (
        <div
          role="status"
          aria-live="polite"
          className="fixed bottom-4 left-1/2 -translate-x-1/2 z-50 bg-slate-900 text-white text-xs font-bold px-4 py-2 rounded-lg shadow-lg pointer-events-none"
        >
          {store.toastMessage}
        </div>
      )}

      <ExportModal open={exportOpen} onClose={() => setExportOpen(false)} store={store} />
      <SavePrefabModal
        open={savePrefabOpen}
        selectedCount={store.selectedIds.length}
        onClose={() => setSavePrefabOpen(false)}
        onSave={store.saveSelectionAsPrefab}
      />
    </div>
  );
}
