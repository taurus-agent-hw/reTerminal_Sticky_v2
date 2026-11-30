import { useEffect, useState } from 'react';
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

  // Global Figma-grade keyboard shortcuts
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
  }, [store]);

  return (
    <div className="h-screen w-screen flex flex-col overflow-hidden bg-slate-100 text-slate-900">
      <TopToolbar store={store} onOpenExport={() => setExportOpen(true)} />

      <div className="flex-1 min-h-0 flex overflow-hidden">
        <LeftSidebar store={store} />

        <div className="flex-1 min-w-0 flex flex-col overflow-hidden">
          <CanvasStage store={store} onOpenSavePrefab={() => setSavePrefabOpen(true)} />
          <MacroRecorderPanel store={store} />
        </div>

        <RightInspector store={store} onOpenSavePrefab={() => setSavePrefabOpen(true)} />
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
