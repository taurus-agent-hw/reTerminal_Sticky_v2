import React, { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  AlignCenterHorizontal,
  AlignCenterVertical,
  AlignEndHorizontal,
  AlignEndVertical,
  AlignHorizontalSpaceAround,
  AlignStartHorizontal,
  AlignStartVertical,
  AlignVerticalSpaceAround,
  Circle,
  Copy,
  Group,
  ImagePlus,
  Minus,
  MousePointer2,
  PackagePlus,
  Square,
  Trash2,
  Type,
  Ungroup,
} from 'lucide-react';
import { ZH_TW } from '../i18n/zhTw';
import { StudioStore } from '../store/useStudioStore';
import {
  DrawingTool,
  EInkIconName,
  EPD_PALETTE,
  HARDWARE_SPEC,
  Page,
  PhysicalKeyTrigger,
  SmartGuide,
  Widget,
} from '../types/studio';
import { computeSmartGuides, snapValue } from '../utils/geometry';
import { rasterizePageToCanvas } from '../utils/rasterizer';
import { FirmwareSimulatorScreen } from './FirmwareSimulatorScreen';
import { isTextEditableWidget, WidgetRenderer } from './WidgetRenderer';

interface CanvasStageProps {
  store: StudioStore;
  onOpenSavePrefab: () => void;
}

type ResizeHandle = 'nw' | 'n' | 'ne' | 'e' | 'se' | 's' | 'sw' | 'w';

interface DragState {
  mode: 'move' | 'resize' | 'marquee' | 'draw';
  startClientX: number;
  startClientY: number;
  startCanvasX: number;
  startCanvasY: number;
  beforePage: Page;
  initialPositions: Record<string, { x: number; y: number; w: number; h: number }>;
  handle?: ResizeHandle;
  drawTool?: Exclude<DrawingTool, 'select'>;
}

const HANDLES: { id: ResizeHandle; cls: string; cursor: string }[] = [
  { id: 'nw', cls: '-top-1.5 -left-1.5', cursor: 'nwse-resize' },
  { id: 'n', cls: '-top-1.5 left-1/2 -translate-x-1/2', cursor: 'ns-resize' },
  { id: 'ne', cls: '-top-1.5 -right-1.5', cursor: 'nesw-resize' },
  { id: 'e', cls: 'top-1/2 -right-1.5 -translate-y-1/2', cursor: 'ew-resize' },
  { id: 'se', cls: '-bottom-1.5 -right-1.5', cursor: 'nwse-resize' },
  { id: 's', cls: '-bottom-1.5 left-1/2 -translate-x-1/2', cursor: 'ns-resize' },
  { id: 'sw', cls: '-bottom-1.5 -left-1.5', cursor: 'nesw-resize' },
  { id: 'w', cls: 'top-1/2 -left-1.5 -translate-y-1/2', cursor: 'ew-resize' },
];

export const CanvasStage: React.FC<CanvasStageProps> = ({ store, onOpenSavePrefab }) => {
  const stageRef = useRef<HTMLDivElement>(null);
  const screenRef = useRef<HTMLDivElement>(null);
  const pixelCanvasRef = useRef<HTMLCanvasElement>(null);
  const quickImgRef = useRef<HTMLInputElement>(null);

  const [stageSize, setStageSize] = useState<{ w: number; h: number }>({ w: 900, h: 760 });
  const [guides, setGuides] = useState<SmartGuide[]>([]);
  const [marquee, setMarquee] = useState<{ x: number; y: number; w: number; h: number } | null>(
    null
  );
  const [drawBox, setDrawBox] = useState<{ x: number; y: number; w: number; h: number } | null>(
    null
  );
  const [thumbPos, setThumbPos] = useState<{ x: number; y: number } | null>(null);
  const dragRef = useRef<DragState | null>(null);
  const keyHoldTimerRef = useRef<number | null>(null);
  const keyHeldLongRef = useRef<boolean>(false);

  const { activePage } = store;
  const isLandscape = activePage.orientation === 'landscape';
  const isFirmwareSimActive = store.studioMode === 'preview' && store.simSource === 'firmware';

  const handlePhysPointerDown = (e: React.PointerEvent, key: PhysicalKeyTrigger) => {
    e.stopPropagation();
    keyHeldLongRef.current = false;
    if (key === 'KEY_OK' && isFirmwareSimActive) {
      if (keyHoldTimerRef.current !== null) window.clearTimeout(keyHoldTimerRef.current);
      keyHoldTimerRef.current = window.setTimeout(() => {
        keyHeldLongRef.current = true;
        store.handlePhysicalKeyPress('KEY_OK', 'medium');
      }, 520);
    }
  };

  const handlePhysPointerUp = (e: React.PointerEvent, key: PhysicalKeyTrigger) => {
    e.stopPropagation();
    if (keyHoldTimerRef.current !== null) {
      window.clearTimeout(keyHoldTimerRef.current);
      keyHoldTimerRef.current = null;
    }
    if (!keyHeldLongRef.current) {
      store.handlePhysicalKeyPress(key, 'short');
    }
    keyHeldLongRef.current = false;
  };

  useEffect(() => {
    const el = stageRef.current;
    if (!el) return;
    const ro = new ResizeObserver((entries) => {
      const rect = entries[0]?.contentRect;
      if (rect) setStageSize({ w: rect.width, h: rect.height });
    });
    ro.observe(el);
    return () => ro.disconnect();
  }, []);

  useEffect(() => {
    if (!store.pixelPreviewOverlay || !pixelCanvasRef.current) return;
    rasterizePageToCanvas(activePage, pixelCanvasRef.current);
  }, [store.pixelPreviewOverlay, activePage]);

  // Shell dimensions matched to hardware photo proportions (65.5x106mm body vs 51.88x86.47mm screen)
  // Portrait: thin equal left/right/top bezel, slightly taller bottom chin with engraved "Taurus x LHW"
  const shellPad = useMemo(() => {
    if (!store.showHardwareShell) {
      return { top: 0, right: 0, bottom: 0, left: 0 };
    }
    return isLandscape
      ? { top: 52, right: 98, bottom: 52, left: 48 }
      : { top: 48, right: 52, bottom: 98, left: 52 };
  }, [isLandscape, store.showHardwareShell]);

  const totalOuterW = activePage.width + shellPad.left + shellPad.right;
  const totalOuterH = activePage.height + shellPad.top + shellPad.bottom;

  const scale = useMemo(() => {
    if (store.zoomPreset === 'native_100') return 1;
    if (store.zoomPreset === 'physical_1_1') {
      return 96 / HARDWARE_SPEC.PPI;
    }
    if (store.zoomPreset === 'custom') return store.customZoom;
    const padX = 72;
    const padY = 128;
    const availW = Math.max(240, stageSize.w - padX);
    const availH = Math.max(240, stageSize.h - padY);
    return Math.min(1.05, availW / totalOuterW, availH / totalOuterH);
  }, [store.zoomPreset, store.customZoom, stageSize, totalOuterW, totalOuterH]);

  const clientToCanvas = useCallback(
    (clientX: number, clientY: number) => {
      const rect = screenRef.current?.getBoundingClientRect();
      if (!rect) return { x: 0, y: 0 };
      return {
        x: Math.round((clientX - rect.left) / scale),
        y: Math.round((clientY - rect.top) / scale),
      };
    },
    [scale]
  );

  // Drop handler from LeftSidebar (Basic, Icon, Scene Kit, Prefab)
  const handleDrop = (e: React.DragEvent) => {
    e.preventDefault();
    if (store.studioMode !== 'edit') return;
    const raw = e.dataTransfer.getData('application/stickyui-drop');
    if (!raw) return;
    try {
      const data = JSON.parse(raw) as {
        kind: 'basic' | 'icon' | 'kit' | 'prefab';
        paletteId?: string;
        icon?: EInkIconName;
        kitId?: string;
        prefabId?: string;
      };
      const pt = clientToCanvas(e.clientX, e.clientY);
      if (data.kind === 'basic' && data.paletteId) {
        store.addBasicWidget(data.paletteId, pt.x - 80, pt.y - 40);
      } else if (data.kind === 'icon' && data.icon) {
        store.addIconWidget(data.icon, pt.x - 24, pt.y - 24);
      } else if (data.kind === 'kit' && data.kitId) {
        store.addSceneKit(data.kitId, pt.x - 100, pt.y - 60);
      } else if (data.kind === 'prefab' && data.prefabId) {
        store.instantiatePrefab(data.prefabId, pt.x - 80, pt.y - 40);
      }
    } catch {
      // Ignore malformed drop payload
    }
  };

  // Start Move on Widget PointerDown
  const handleWidgetPointerDown = (e: React.PointerEvent, widget: Widget) => {
    if (store.studioMode === 'preview') {
      e.stopPropagation();
      store.handlePreviewWidgetTap(widget);
      return;
    }

    // If user is currently using a drawing tool, let the screen pointerDown draw over background
    if (store.drawingTool !== 'select') {
      return;
    }

    // If currently inline editing this widget, let native text input handle clicks
    if (store.editingWidgetId === widget.id) {
      e.stopPropagation();
      return;
    }

    e.stopPropagation();
    store.setEditingWidgetId(null);

    let nextSelected: string[];
    if (e.shiftKey) {
      nextSelected = store.selectedIds.includes(widget.id)
        ? store.selectedIds.filter((id) => id !== widget.id)
        : [...store.selectedIds, widget.id];
    } else if (store.selectedIds.includes(widget.id)) {
      nextSelected = store.selectedIds;
    } else if (widget.groupId) {
      nextSelected = activePage.widgets
        .filter((w) => w.groupId === widget.groupId)
        .map((w) => w.id);
    } else {
      nextSelected = [widget.id];
    }
    store.setSelectedIds(nextSelected);

    if (widget.locked) return;

    const initialPositions: DragState['initialPositions'] = {};
    activePage.widgets.forEach((w) => {
      if (nextSelected.includes(w.id)) {
        initialPositions[w.id] = { x: w.x, y: w.y, w: w.w, h: w.h };
      }
    });

    dragRef.current = {
      mode: 'move',
      startClientX: e.clientX,
      startClientY: e.clientY,
      startCanvasX: 0,
      startCanvasY: 0,
      beforePage: JSON.parse(JSON.stringify(activePage)),
      initialPositions,
    };
  };

  // Double-click any text widget -> instant inline editing; double-click non-text in group -> drill down!
  const handleWidgetDoubleClick = (e: React.MouseEvent, widget: Widget) => {
    if (store.studioMode !== 'edit') return;
    e.stopPropagation();
    store.setDrawingTool('select');
    store.setSelectedIds([widget.id]);
    if (isTextEditableWidget(widget.type)) {
      store.setEditingWidgetId(widget.id);
    } else if (widget.groupId) {
      store.showToast(`已單獨選取群組內零件：${widget.name}`);
    }
  };

  const handleResizePointerDown = (
    e: React.PointerEvent,
    widget: Widget,
    handle: ResizeHandle
  ) => {
    if (store.studioMode !== 'edit' || widget.locked) return;
    e.stopPropagation();
    store.setEditingWidgetId(null);
    dragRef.current = {
      mode: 'resize',
      startClientX: e.clientX,
      startClientY: e.clientY,
      startCanvasX: 0,
      startCanvasY: 0,
      beforePage: JSON.parse(JSON.stringify(activePage)),
      initialPositions: {
        [widget.id]: { x: widget.x, y: widget.y, w: widget.w, h: widget.h },
      },
      handle,
    };
  };

  const handleScreenPointerDown = (e: React.PointerEvent) => {
    if (store.studioMode !== 'edit') return;
    if (e.button !== 0) return;

    store.setEditingWidgetId(null);
    const pt = clientToCanvas(e.clientX, e.clientY);

    if (store.drawingTool !== 'select') {
      dragRef.current = {
        mode: 'draw',
        startClientX: e.clientX,
        startClientY: e.clientY,
        startCanvasX: pt.x,
        startCanvasY: pt.y,
        beforePage: JSON.parse(JSON.stringify(activePage)),
        initialPositions: {},
        drawTool: store.drawingTool,
      };
      setDrawBox({ x: pt.x, y: pt.y, w: 0, h: 0 });
      return;
    }

    store.setSelectedIds([]);
    dragRef.current = {
      mode: 'marquee',
      startClientX: e.clientX,
      startClientY: e.clientY,
      startCanvasX: pt.x,
      startCanvasY: pt.y,
      beforePage: JSON.parse(JSON.stringify(activePage)),
      initialPositions: {},
    };
    setMarquee({ x: pt.x, y: pt.y, w: 0, h: 0 });
  };

  // Global pointer move / up for smooth drag, resize, marquee, and MS-Paint shape drawing
  useEffect(() => {
    const onPointerMove = (e: PointerEvent) => {
      const drag = dragRef.current;
      if (!drag) return;
      const dx = Math.round((e.clientX - drag.startClientX) / scale);
      const dy = Math.round((e.clientY - drag.startClientY) / scale);

      if (drag.mode === 'move') {
        const ids = Object.keys(drag.initialPositions);
        if (ids.length === 1) {
          const id = ids[0];
          const init = drag.initialPositions[id];
          const others = activePage.widgets.filter((w) => w.id !== id && !w.hidden);
          const rawX = snapValue(init.x + dx, store.gridSnap);
          const rawY = snapValue(init.y + dy, store.gridSnap);
          const snap = computeSmartGuides(
            { x: rawX, y: rawY, w: init.w, h: init.h },
            others,
            activePage.width,
            activePage.height
          );
          const clampedX = Math.max(0, Math.min(activePage.width - init.w, snap.snappedX));
          const clampedY = Math.max(0, Math.min(activePage.height - init.h, snap.snappedY));
          setGuides(snap.guides);
          store.updateWidget(id, (w) => ({ ...w, x: clampedX, y: clampedY }), false);
        } else if (ids.length > 1) {
          setGuides([]);
          const snapStep = store.gridSnap > 0 ? store.gridSnap : 1;
          const sdx = Math.round(dx / snapStep) * snapStep;
          const sdy = Math.round(dy / snapStep) * snapStep;
          store.updateMultipleWidgets(
            ids,
            (w) => {
              const init = drag.initialPositions[w.id];
              if (!init || w.locked) return w;
              return {
                ...w,
                x: Math.max(0, Math.min(activePage.width - init.w, init.x + sdx)),
                y: Math.max(0, Math.min(activePage.height - init.h, init.y + sdy)),
              };
            },
            false
          );
        }
      } else if (drag.mode === 'resize' && drag.handle) {
        const id = Object.keys(drag.initialPositions)[0];
        const init = drag.initialPositions[id];
        if (!init) return;
        const step = store.gridSnap > 0 ? store.gridSnap : 1;
        const snapV = (v: number) => Math.round(v / step) * step;

        let nx = init.x;
        let ny = init.y;
        let nw = init.w;
        let nh = init.h;
        const minSize = 12;

        if (drag.handle.includes('e')) nw = Math.max(minSize, snapV(init.w + dx));
        if (drag.handle.includes('s')) nh = Math.max(minSize, snapV(init.h + dy));
        if (drag.handle.includes('w')) {
          const nextX = snapV(init.x + dx);
          const maxLeft = init.x + init.w - minSize;
          nx = Math.max(0, Math.min(maxLeft, nextX));
          nw = init.x + init.w - nx;
        }
        if (drag.handle.includes('n')) {
          const nextY = snapV(init.y + dy);
          const maxTop = init.y + init.h - minSize;
          ny = Math.max(0, Math.min(maxTop, nextY));
          nh = init.y + init.h - ny;
        }

        nw = Math.min(activePage.width - nx, nw);
        nh = Math.min(activePage.height - ny, nh);
        store.updateWidget(id, (w) => ({ ...w, x: nx, y: ny, w: nw, h: nh }), false);
      } else if (drag.mode === 'marquee') {
        const pt = clientToCanvas(e.clientX, e.clientY);
        const x = Math.min(drag.startCanvasX, pt.x);
        const y = Math.min(drag.startCanvasY, pt.y);
        const w = Math.abs(pt.x - drag.startCanvasX);
        const h = Math.abs(pt.y - drag.startCanvasY);
        setMarquee({ x, y, w, h });
      } else if (drag.mode === 'draw') {
        const pt = clientToCanvas(e.clientX, e.clientY);
        const x = Math.max(0, Math.min(drag.startCanvasX, pt.x));
        const y = Math.max(0, Math.min(drag.startCanvasY, pt.y));
        const w = Math.min(activePage.width - x, Math.abs(pt.x - drag.startCanvasX));
        const h = Math.min(activePage.height - y, Math.abs(pt.y - drag.startCanvasY));
        setDrawBox({ x, y, w, h });
      }
    };

    const onPointerUp = () => {
      const drag = dragRef.current;
      if (!drag) return;
      if (drag.mode === 'move' || drag.mode === 'resize') {
        store.commitDragSnapshot(drag.beforePage);
      } else if (drag.mode === 'marquee' && marquee) {
        if (marquee.w > 4 || marquee.h > 4) {
          const hitIds = activePage.widgets
            .filter((w) => {
              if (w.hidden) return false;
              return !(
                w.x + w.w < marquee.x ||
                w.x > marquee.x + marquee.w ||
                w.y + w.h < marquee.y ||
                w.y > marquee.y + marquee.h
              );
            })
            .map((w) => w.id);
          store.setSelectedIds(hitIds);
        }
      } else if (drag.mode === 'draw' && drag.drawTool && drawBox) {
        const isClickOnly = drawBox.w < 12 && drawBox.h < 12;
        const finalRect = isClickOnly
          ? {
              x: Math.max(0, Math.min(activePage.width - 140, drag.startCanvasX)),
              y: Math.max(0, Math.min(activePage.height - 60, drag.startCanvasY)),
              w: drag.drawTool === 'line' ? 180 : drag.drawTool === 'text' ? 180 : 120,
              h: drag.drawTool === 'line' ? 4 : drag.drawTool === 'text' ? 42 : 90,
            }
          : drawBox;
        store.createDrawnWidget(drag.drawTool, finalRect);
      }
      dragRef.current = null;
      setGuides([]);
      setMarquee(null);
      setDrawBox(null);
    };

    window.addEventListener('pointermove', onPointerMove);
    window.addEventListener('pointerup', onPointerUp);
    return () => {
      window.removeEventListener('pointermove', onPointerMove);
      window.removeEventListener('pointerup', onPointerUp);
    };
  }, [activePage, clientToCanvas, drawBox, marquee, scale, store]);

  const selectionBounds = useMemo(() => {
    if (store.selectedWidgets.length === 0) return null;
    const minX = Math.min(...store.selectedWidgets.map((w) => w.x));
    const minY = Math.min(...store.selectedWidgets.map((w) => w.y));
    const maxX = Math.max(...store.selectedWidgets.map((w) => w.x + w.w));
    const maxY = Math.max(...store.selectedWidgets.map((w) => w.y + w.h));
    return { x: minX, y: minY, w: maxX - minX, h: maxY - minY };
  }, [store.selectedWidgets]);

  const visibleWidgets = useMemo(
    () => [...activePage.widgets].filter((w) => !w.hidden).sort((a, b) => a.z - b.z),
    [activePage.widgets]
  );

  const hasGroupedSelection = store.selectedWidgets.some((w) => Boolean(w.groupId));

  // Physical side buttons matching hardware photo:
  // Portrait right edge (Top -> Bottom): OK (top gray button) -> UP (middle white) -> DOWN (bottom white)
  // Landscape CCW 90° top edge (Left -> Right): OK (gray) -> UP (white) -> DOWN (white)
  const physicalButtons: { key: PhysicalKeyTrigger; label: string; isOk: boolean }[] = [
    { key: 'KEY_OK', label: 'OK', isOk: true },
    { key: 'KEY_UP', label: 'UP', isOk: false },
    { key: 'KEY_DOWN', label: 'DN', isOk: false },
  ];

  const drawToolItems: { id: DrawingTool; label: string; icon: React.ReactNode }[] = [
    { id: 'select', label: ZH_TW.drawTools.select, icon: <MousePointer2 size={13} /> },
    { id: 'rect', label: ZH_TW.drawTools.rect, icon: <Square size={13} /> },
    { id: 'ellipse', label: ZH_TW.drawTools.ellipse, icon: <Circle size={13} /> },
    { id: 'line', label: ZH_TW.drawTools.line, icon: <Minus size={13} /> },
    { id: 'text', label: ZH_TW.drawTools.text, icon: <Type size={13} /> },
  ];

  const handleQuickImageFile = (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (file) store.addImageFromFile(file);
    e.target.value = '';
  };

  return (
    <main
      ref={stageRef}
      className="flex-1 min-w-0 relative studio-stage-backdrop overflow-auto flex flex-col items-center justify-center p-6 select-none"
      onClick={(e) => {
        if (e.target === stageRef.current && store.studioMode === 'edit') {
          store.setSelectedIds([]);
          store.setEditingWidgetId(null);
        }
      }}
    >
      {/* Top Floating Strip: MS-Paint Drawing Tools (Edit mode) OR Simulation Banner (Preview mode) */}
      {store.studioMode === 'preview' ? (
        <div
          data-testid="preview-mode-banner"
          className="absolute top-3 left-1/2 -translate-x-1/2 z-20 bg-slate-900 text-white text-xs font-bold px-2.5 py-1 rounded-lg shadow-md flex items-center gap-2 whitespace-nowrap"
        >
          <div className="inline-flex bg-slate-800 p-0.5 rounded">
            <button
              type="button"
              data-testid="sim-source-firmware"
              onClick={() => store.setSimSource('firmware')}
              className={`px-2 py-0.5 text-[11px] font-bold rounded ${
                store.simSource === 'firmware' ? 'bg-blue-600 text-white' : 'text-slate-300 hover:text-white'
              }`}
            >
              實機韌體 v2
            </button>
            <button
              type="button"
              data-testid="sim-source-custom"
              onClick={() => store.setSimSource('custom_page')}
              className={`px-2 py-0.5 text-[11px] font-bold rounded ${
                store.simSource === 'custom_page' ? 'bg-blue-600 text-white' : 'text-slate-300 hover:text-white'
              }`}
            >
              自訂畫布預覽
            </button>
          </div>
          <span className="text-[11px] text-slate-200">
            {isFirmwareSimActive
              ? '點擊螢幕或右側 OK(長按開選單) / UP / DOWN 實體鍵'
              : ZH_TW.macro.previewHint}
          </span>
          <span className="font-mono-tabular bg-slate-800 px-1.5 py-0.5 rounded text-[10px]">
            局刷 {store.partialRefreshCount}/{activePage.auto_full_refresh_threshold}
          </span>
        </div>
      ) : (
        <div
          data-testid="drawing-tool-strip"
          className="absolute top-3 left-1/2 -translate-x-1/2 z-20 bg-white/95 backdrop-blur border border-slate-300 shadow-sm rounded-lg p-1 flex items-center gap-0.5"
        >
          {drawToolItems.map((tool) => (
            <button
              key={tool.id}
              type="button"
              data-testid={`draw-tool-${tool.id}`}
              onClick={() => {
                store.setDrawingTool(tool.id);
                if (tool.id !== 'select') {
                  store.setSelectedIds([]);
                  store.setEditingWidgetId(null);
                }
              }}
              className={`h-7 px-2.5 text-[11px] font-bold rounded flex items-center gap-1 transition-colors whitespace-nowrap ${
                store.drawingTool === tool.id
                  ? 'bg-slate-900 text-white'
                  : 'text-slate-700 hover:bg-slate-100'
              }`}
            >
              {tool.icon}
              <span>{tool.label}</span>
            </button>
          ))}
          <div className="w-px h-4 bg-slate-200 mx-0.5" />
          <button
            type="button"
            data-testid="draw-tool-upload"
            onClick={() => quickImgRef.current?.click()}
            className="h-7 px-2.5 text-[11px] font-bold rounded text-slate-700 hover:bg-blue-50 hover:text-blue-800 flex items-center gap-1 whitespace-nowrap"
          >
            <ImagePlus size={13} />
            <span>{ZH_TW.drawTools.uploadImage}</span>
          </button>
          <input
            ref={quickImgRef}
            type="file"
            accept="image/png,image/jpeg,image/webp,image/svg+xml"
            onChange={handleQuickImageFile}
            className="hidden"
          />
        </div>
      )}

      {/* Floating Context Action Bar (Align / Group / Ungroup / Save Prefab) */}
      {store.studioMode === 'edit' && store.selectedIds.length > 0 && !store.editingWidgetId && (
        <div
          data-testid="floating-action-bar"
          className="absolute bottom-4 left-1/2 -translate-x-1/2 z-20 bg-white/95 backdrop-blur border border-slate-300 shadow-lg rounded-lg px-2 py-1 flex items-center gap-1 whitespace-nowrap"
        >
          {store.selectedIds.length >= 2 && (
            <>
              <button
                type="button"
                title={ZH_TW.align.left}
                onClick={() => store.alignSelected('left')}
                className="p-1.5 rounded hover:bg-slate-100 text-slate-700 shrink-0"
              >
                <AlignStartVertical size={14} />
              </button>
              <button
                type="button"
                title={ZH_TW.align.centerH}
                onClick={() => store.alignSelected('centerH')}
                className="p-1.5 rounded hover:bg-slate-100 text-slate-700 shrink-0"
              >
                <AlignCenterVertical size={14} />
              </button>
              <button
                type="button"
                title={ZH_TW.align.right}
                onClick={() => store.alignSelected('right')}
                className="p-1.5 rounded hover:bg-slate-100 text-slate-700 shrink-0"
              >
                <AlignEndVertical size={14} />
              </button>
              <button
                type="button"
                title={ZH_TW.align.top}
                onClick={() => store.alignSelected('top')}
                className="p-1.5 rounded hover:bg-slate-100 text-slate-700 shrink-0"
              >
                <AlignStartHorizontal size={14} />
              </button>
              <button
                type="button"
                title={ZH_TW.align.centerV}
                onClick={() => store.alignSelected('centerV')}
                className="p-1.5 rounded hover:bg-slate-100 text-slate-700 shrink-0"
              >
                <AlignCenterHorizontal size={14} />
              </button>
              <button
                type="button"
                title={ZH_TW.align.bottom}
                onClick={() => store.alignSelected('bottom')}
                className="p-1.5 rounded hover:bg-slate-100 text-slate-700 shrink-0"
              >
                <AlignEndHorizontal size={14} />
              </button>
              {store.selectedIds.length >= 3 && (
                <>
                  <button
                    type="button"
                    title={ZH_TW.align.distH}
                    onClick={() => store.alignSelected('distH')}
                    className="p-1.5 rounded hover:bg-slate-100 text-slate-700 shrink-0"
                  >
                    <AlignHorizontalSpaceAround size={14} />
                  </button>
                  <button
                    type="button"
                    title={ZH_TW.align.distV}
                    onClick={() => store.alignSelected('distV')}
                    className="p-1.5 rounded hover:bg-slate-100 text-slate-700 shrink-0"
                  >
                    <AlignVerticalSpaceAround size={14} />
                  </button>
                </>
              )}
              <div className="w-px h-4 bg-slate-200 mx-0.5 shrink-0" />
              <button
                type="button"
                title={`${ZH_TW.align.group} (Ctrl+G)`}
                onClick={store.groupSelected}
                className="h-7 px-2 text-xs font-bold rounded hover:bg-slate-100 text-slate-700 flex items-center gap-1 whitespace-nowrap shrink-0"
              >
                <Group size={13} />
                <span>{ZH_TW.align.group}</span>
              </button>
            </>
          )}

          {hasGroupedSelection && (
            <button
              type="button"
              data-testid="ungroup-btn"
              title={`${ZH_TW.align.ungroup} (Ctrl+Shift+G)`}
              onClick={store.ungroupSelected}
              className="h-7 px-2 text-xs font-bold rounded bg-amber-50 hover:bg-amber-100 border border-amber-300 text-amber-900 flex items-center gap-1 whitespace-nowrap shrink-0"
            >
              <Ungroup size={13} />
              <span>拆解</span>
            </button>
          )}

          <button
            type="button"
            data-testid="save-prefab-btn"
            onClick={onOpenSavePrefab}
            className="h-7 px-2 text-xs font-bold rounded bg-blue-50 hover:bg-blue-100 text-blue-800 flex items-center gap-1 whitespace-nowrap shrink-0"
          >
            <PackagePlus size={13} />
            <span>存元件</span>
          </button>

          <button
            type="button"
            title={`${ZH_TW.align.duplicate} (Ctrl+D)`}
            onClick={store.duplicateSelected}
            className="p-1.5 rounded hover:bg-slate-100 text-slate-700 shrink-0"
          >
            <Copy size={13} />
          </button>
          <button
            type="button"
            title={`${ZH_TW.align.delete} (Del)`}
            onClick={store.deleteSelected}
            className="p-1.5 rounded hover:bg-red-50 text-red-600 shrink-0"
          >
            <Trash2 size={13} />
          </button>
        </div>
      )}

      {/* Scaled Viewport Wrapper */}
      <div
        className="relative flex items-center justify-center shrink-0 mt-6"
        style={{
          width: `${Math.round(totalOuterW * scale)}px`,
          height: `${Math.round(totalOuterH * scale)}px`,
        }}
      >
        {/* Outer Hardware Chassis — matched to pure white body + cool light-gray front bezel photo */}
        <div
          data-testid="hardware-shell"
          style={{
            width: `${totalOuterW}px`,
            height: `${totalOuterH}px`,
            transform: `scale(${scale})`,
            transformOrigin: 'top left',
            paddingTop: `${shellPad.top}px`,
            paddingRight: `${shellPad.right}px`,
            paddingBottom: `${shellPad.bottom}px`,
            paddingLeft: `${shellPad.left}px`,
            backgroundColor: store.showHardwareShell ? 'var(--shell-faceplate)' : 'transparent',
            borderRadius: store.showHardwareShell ? '24px' : '0px',
            border: store.showHardwareShell ? '6px solid var(--shell-body)' : 'none',
            boxShadow: store.showHardwareShell
              ? '0 24px 48px -12px rgba(15, 23, 42, 0.24), 0 0 0 1px rgba(148, 163, 184, 0.45), inset 0 1px 0 rgba(255,255,255,0.8)'
              : '0 14px 36px rgba(15, 23, 42, 0.16)',
          }}
          className="absolute top-0 left-0 box-border transition-[border-radius,background-color] duration-200"
        >
          {/* 3 Physical Side Keys:
              Portrait Right Edge (Top -> Bottom): OK (gray) -> UP (white) -> DOWN (white)
              Landscape Top Edge (Left -> Right): OK (gray) -> UP (white) -> DOWN (white) */}
          {store.showHardwareShell && !isLandscape && (
            <div
              data-testid="physical-keys-portrait"
              className="absolute flex flex-col gap-5"
              style={{ right: '-22px', top: '96px' }}
            >
              {physicalButtons.map((btn) => (
                <button
                  key={btn.key}
                  type="button"
                  data-testid={`hw-btn-${btn.key}`}
                  title={`${ZH_TW.macro.keyLabels[btn.key]}${btn.isOk ? '（長按開啟系統選單）' : ''}`}
                  onPointerDown={(e) => handlePhysPointerDown(e, btn.key)}
                  onPointerUp={(e) => handlePhysPointerUp(e, btn.key)}
                  style={{
                    backgroundColor: btn.isOk ? 'var(--shell-key-ok)' : 'var(--shell-key-nav)',
                    color: btn.isOk ? '#ffffff' : '#475569',
                  }}
                  className="w-[16px] h-[54px] rounded-r-lg border border-l-0 border-slate-400/70 shadow-sm hover:brightness-95 active:translate-x-[-1px] flex items-center justify-center transition-all"
                >
                  <span
                    className="text-[9px] font-mono font-extrabold tracking-tighter"
                    style={{ writingMode: 'vertical-rl' }}
                  >
                    {btn.label}
                  </span>
                </button>
              ))}
            </div>
          )}

          {store.showHardwareShell && isLandscape && (
            <div
              data-testid="physical-keys-landscape"
              className="absolute flex items-center gap-5"
              style={{ top: '-22px', left: '96px' }}
            >
              {physicalButtons.map((btn) => (
                <button
                  key={btn.key}
                  type="button"
                  data-testid={`hw-btn-${btn.key}`}
                  title={`${ZH_TW.macro.keyLabels[btn.key]}${btn.isOk ? '（長按開啟系統選單）' : ''}`}
                  onPointerDown={(e) => handlePhysPointerDown(e, btn.key)}
                  onPointerUp={(e) => handlePhysPointerUp(e, btn.key)}
                  style={{
                    backgroundColor: btn.isOk ? 'var(--shell-key-ok)' : 'var(--shell-key-nav)',
                    color: btn.isOk ? '#ffffff' : '#475569',
                  }}
                  className="h-[16px] w-[54px] rounded-t-lg border border-b-0 border-slate-400/70 shadow-sm hover:brightness-95 active:translate-y-[1px] flex items-center justify-center transition-all"
                >
                  <span className="text-[9px] font-mono font-extrabold">{btn.label}</span>
                </button>
              ))}
            </div>
          )}

          {/* Engraved Copyright on Bottom Chin (Portrait) / Right Chin (Landscape) */}
          {store.showHardwareShell && !isLandscape && (
            <div
              data-testid="shell-copyright"
              className="absolute bottom-7 left-0 right-0 flex flex-col items-center justify-center gap-1 pointer-events-none"
            >
              <span className="text-[13px] font-bold tracking-[0.22em] text-slate-600/80 uppercase">
                {HARDWARE_SPEC.COPYRIGHT}
              </span>
              <span className="text-[10px] font-mono tracking-widest text-slate-500/70">
                reTerminal Sticky · 3.97&quot; E-Paper
              </span>
            </div>
          )}

          {store.showHardwareShell && isLandscape && (
            <div
              data-testid="shell-copyright"
              className="absolute right-6 top-0 bottom-0 flex items-center justify-center pointer-events-none"
            >
              <span
                className="text-[13px] font-bold tracking-[0.22em] text-slate-600/80 uppercase"
                style={{ writingMode: 'vertical-rl' }}
              >
                {HARDWARE_SPEC.COPYRIGHT}
              </span>
            </div>
          )}

          {/* Authentic Cool-White E-Paper Active Display Surface (480x800 or 800x480) */}
          <div
            ref={screenRef}
            data-testid="epaper-canvas"
            data-display-mode={activePage.display_mode}
            onPointerDown={handleScreenPointerDown}
            onDragOver={(e) => e.preventDefault()}
            onDrop={handleDrop}
            onPointerMove={(e) => {
              if (store.showThumbGuard) {
                setThumbPos(clientToCanvas(e.clientX, e.clientY));
              }
            }}
            onPointerLeave={() => setThumbPos(null)}
            key={store.fullRefreshSeq > 0 ? `screen_ref_${store.fullRefreshSeq}` : 'screen_static'}
            className={`relative overflow-hidden ${
              activePage.display_mode === '1bit_dither' ? 'epd-mode-1bit' : 'epd-mode-4g'
            } ${store.fullRefreshSeq > 0 ? 'animate-epd-full' : ''}`}
            style={{
              width: `${activePage.width}px`,
              height: `${activePage.height}px`,
              backgroundColor: EPD_PALETTE.G0,
              boxShadow: 'inset 0 0 0 1px var(--shell-screen-edge)',
              cursor:
                store.studioMode === 'edit' && store.drawingTool !== 'select'
                  ? 'crosshair'
                  : 'default',
            }}
          >
            {/* Optional subtle 8px alignment grid in Edit mode */}
            {store.studioMode === 'edit' && store.gridSnap === 8 && (
              <div
                className="absolute inset-0 pointer-events-none opacity-25"
                style={{
                  backgroundImage:
                    'linear-gradient(to right, rgba(100,116,139,0.22) 1px, transparent 1px), linear-gradient(to bottom, rgba(100,116,139,0.22) 1px, transparent 1px)',
                  backgroundSize: '8px 8px',
                }}
              />
            )}

            {/* 100% Real-Device Firmware Simulator OR Atomic Design Canvas */}
            {isFirmwareSimActive ? (
              <FirmwareSimulatorScreen
                sim={store.firmwareSim}
                dispatch={store.dispatchFirmware}
                displayMode={activePage.display_mode}
                orientation={activePage.orientation}
              />
            ) : (
              <>
            {/* Render all Atomic Widgets */}
            {visibleWidgets.map((widget) => {
              const isSelected =
                store.studioMode === 'edit' && store.selectedIds.includes(widget.id);
              const isSingleSelected = isSelected && store.selectedIds.length === 1;
              const isEditing =
                store.studioMode === 'edit' && store.editingWidgetId === widget.id;
              const flashStamp = store.partialFlashIds[widget.id];
              const isFlashing = Boolean(flashStamp && Date.now() - flashStamp < 600);

              return (
                <div
                  key={`${widget.id}_${flashStamp ?? 0}`}
                  data-testid={`canvas-widget-${widget.id}`}
                  data-widget-type={widget.type}
                  onPointerDown={(e) => handleWidgetPointerDown(e, widget)}
                  onDoubleClick={(e) => handleWidgetDoubleClick(e, widget)}
                  className={`absolute ${isFlashing ? 'animate-epd-partial' : ''}`}
                  style={{
                    left: `${widget.x}px`,
                    top: `${widget.y}px`,
                    width: `${widget.w}px`,
                    height: `${widget.h}px`,
                    zIndex: widget.z,
                    cursor:
                      store.studioMode === 'preview'
                        ? widget.binding.interactive ||
                          widget.type === 'button' ||
                          widget.type === 'toggle_switch'
                          ? 'pointer'
                          : 'default'
                        : store.drawingTool !== 'select'
                          ? 'crosshair'
                          : widget.locked
                            ? 'not-allowed'
                            : isEditing
                              ? 'text'
                              : 'move',
                  }}
                >
                  <WidgetRenderer
                    widget={widget}
                    displayMode={activePage.display_mode}
                    ditherPattern={activePage.dither_pattern}
                    isEditing={isEditing}
                    onCommitText={(nextText) => {
                      store.updateWidget(widget.id, (cur) => ({
                        ...cur,
                        binding: { ...cur.binding, label: nextText },
                      }));
                      store.setEditingWidgetId(null);
                    }}
                    onCancelEdit={() => store.setEditingWidgetId(null)}
                  />

                  {/* Selection Box & 8-Direction Resize Handles */}
                  {isSelected && !isEditing && (
                    <div
                      className="absolute inset-0 pointer-events-none"
                      style={{
                        outline: widget.refresh.partial_enabled
                          ? '2px dashed #1d4ed8'
                          : '2px solid #2563eb',
                        outlineOffset: '0px',
                      }}
                    >
                      {isSingleSelected && (
                        <>
                          <div className="absolute -top-6 left-0 bg-blue-600 text-white text-[10px] font-mono-tabular px-1.5 py-0.5 rounded-xs whitespace-nowrap shadow-xs">
                            {widget.name} · {widget.x},{widget.y} ({widget.w}×{widget.h})
                          </div>
                          {!widget.locked &&
                            HANDLES.map((h) => (
                              <div
                                key={h.id}
                                onPointerDown={(e) => handleResizePointerDown(e, widget, h.id)}
                                className={`absolute w-2.5 h-2.5 bg-white border-2 border-blue-600 rounded-[2px] pointer-events-auto ${h.cls}`}
                                style={{ cursor: h.cursor }}
                              />
                            ))}
                        </>
                      )}
                    </div>
                  )}
                </div>
              );
            })}

            {/* Multi-select / Group Bounding Box */}
            {store.studioMode === 'edit' && store.selectedIds.length > 1 && selectionBounds && (
              <div
                className="absolute pointer-events-none border-2 border-blue-600/80 bg-blue-500/5"
                style={{
                  left: `${selectionBounds.x}px`,
                  top: `${selectionBounds.y}px`,
                  width: `${selectionBounds.w}px`,
                  height: `${selectionBounds.h}px`,
                  zIndex: 9990,
                }}
              >
                <div className="absolute -top-6 left-0 bg-slate-900 text-white text-[10px] font-bold px-2 py-0.5 rounded-xs whitespace-nowrap">
                  {store.selectedWidgets[0]?.groupName
                    ? `群組：${store.selectedWidgets[0].groupName} (${store.selectedIds.length} 零件 · 雙擊可改字)`
                    : `已選取 ${store.selectedIds.length} 項`}
                </div>
              </div>
            )}

            {/* Real-Time Rasterized Pixel Preview Overlay */}
            {store.pixelPreviewOverlay && (
              <canvas
                ref={pixelCanvasRef}
                data-testid="pixel-preview-overlay"
                className="absolute inset-0 w-full h-full pointer-events-none"
                style={{ zIndex: 9992, imageRendering: 'pixelated' }}
              />
            )}
              </>
            )}

            {/* Smart Alignment Guides */}
            {guides.map((g, idx) => (
              <div
                key={idx}
                className="absolute pointer-events-none bg-rose-500"
                style={
                  g.axis === 'x'
                    ? {
                        left: `${g.position}px`,
                        top: `${g.start}px`,
                        width: '1px',
                        height: `${g.end - g.start}px`,
                        zIndex: 9995,
                      }
                    : {
                        left: `${g.start}px`,
                        top: `${g.position}px`,
                        width: `${g.end - g.start}px`,
                        height: '1px',
                        zIndex: 9995,
                      }
                }
              />
            ))}

            {/* Marquee Selection Box */}
            {marquee && (
              <div
                className="absolute pointer-events-none border border-blue-600 bg-blue-500/15"
                style={{
                  left: `${marquee.x}px`,
                  top: `${marquee.y}px`,
                  width: `${marquee.w}px`,
                  height: `${marquee.h}px`,
                  zIndex: 9996,
                }}
              />
            )}

            {/* MS-Paint Live Shape Draw Preview */}
            {drawBox && (
              <div
                className="absolute pointer-events-none border-2 border-dashed border-slate-900 bg-slate-900/10"
                style={{
                  left: `${drawBox.x}px`,
                  top: `${drawBox.y}px`,
                  width: `${drawBox.w}px`,
                  height: `${drawBox.h}px`,
                  borderRadius: store.drawingTool === 'ellipse' ? '9999px' : '4px',
                  zIndex: 9997,
                }}
              />
            )}

            {/* 9mm Thumb Guard Ring (83px diameter at 235 PPI) */}
            {store.showThumbGuard && thumbPos && (
              <div
                data-testid="thumb-guard-ring"
                className="absolute pointer-events-none rounded-full border-2 border-amber-600 bg-amber-400/15 flex items-center justify-center"
                style={{
                  left: `${thumbPos.x - HARDWARE_SPEC.THUMB_PX / 2}px`,
                  top: `${thumbPos.y - HARDWARE_SPEC.THUMB_PX / 2}px`,
                  width: `${HARDWARE_SPEC.THUMB_PX}px`,
                  height: `${HARDWARE_SPEC.THUMB_PX}px`,
                  zIndex: 9998,
                }}
              >
                <span className="text-[10px] font-mono font-extrabold text-amber-950 bg-amber-100/90 px-1 rounded">
                  9mm
                </span>
              </div>
            )}
          </div>
        </div>
      </div>

      {/* Bottom-left Compact Canvas Telemetry */}
      <div className="absolute bottom-3 left-3 z-10 bg-white/90 border border-slate-200 rounded-md px-2.5 py-1 text-[11px] font-mono-tabular text-slate-600 flex items-center gap-2 shadow-xs">
        <span className="font-bold text-slate-800">
          {activePage.width}×{activePage.height}
        </span>
        <span>·</span>
        <span>{Math.round(scale * 100)}%</span>
        <span>·</span>
        <span>
          {activePage.display_mode === '1bit_dither' ? '1-bit 黑白點陣' : '4 階灰階'}
        </span>
        <span>·</span>
        <span>235 PPI</span>
      </div>
    </main>
  );
};
