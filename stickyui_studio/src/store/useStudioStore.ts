import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { BASIC_PALETTE, createDefaultProject, ICON_CATALOG, SCENE_KITS } from '../data/templates';
import {
  CustomPrefab,
  DisplayMode,
  DitherPattern,
  DrawingTool,
  EInkIconName,
  GridSnap,
  HARDWARE_SPEC,
  InteractionMacro,
  LintIssue,
  MacroStep,
  Orientation,
  Page,
  Partition,
  PhysicalKeyTrigger,
  ProjectIR,
  StudioMode,
  Widget,
  ZoomPreset,
} from '../types/studio';
import {
  createInitialFirmwareState,
  FirmwareAction,
  firmwareReducer,
  FirmwareSimState,
  FirmwareSlot,
  loadNvsFromStorage,
  saveNvsToStorage,
} from '../utils/firmwareCore';
import { AlignCommand, alignTo8Px, alignWidgets, transformPageOrientation } from '../utils/geometry';
import { loadUploadedImageFile } from '../utils/imageProcessor';
import { applyLintFix, lintPage } from '../utils/linter';

const STORAGE_KEY = 'stickyui_studio_project_v3';
const MAX_HISTORY = 45;

function uid(prefix: string): string {
  return `${prefix}_${Math.random().toString(36).slice(2, 8)}`;
}

function loadSavedProject(): ProjectIR {
  try {
    const raw = window.localStorage.getItem(STORAGE_KEY);
    if (!raw) return createDefaultProject();
    const parsed = JSON.parse(raw) as ProjectIR;
    if (parsed && parsed.schema_version === '2.0' && Array.isArray(parsed.pages) && parsed.pages.length > 0) {
      return parsed;
    }
  } catch {
    // Fallback to clean default project
  }
  return createDefaultProject();
}

export function playBuzzerBeep(): void {
  try {
    const AudioCtx =
      window.AudioContext ||
      (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
    if (!AudioCtx) return;
    const ctx = new AudioCtx();
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    osc.type = 'square';
    osc.frequency.value = 2600;
    gain.gain.value = 0.04;
    osc.connect(gain);
    gain.connect(ctx.destination);
    osc.start();
    osc.stop(ctx.currentTime + 0.065);
    osc.onended = () => {
      ctx.close().catch(() => undefined);
    };
  } catch {
    // Ignore audio context restriction
  }
}

export function useStudioStore() {
  const [project, setProject] = useState<ProjectIR>(() => loadSavedProject());
  const [activePageId, setActivePageId] = useState<string>(() => project.pages[0]?.id ?? 'p_clock_weather');
  const [selectedIds, setSelectedIds] = useState<string[]>([]);
  const [editingWidgetId, setEditingWidgetId] = useState<string | null>(null);
  const [studioMode, setStudioMode] = useState<StudioMode>('edit');
  const [drawingTool, setDrawingTool] = useState<DrawingTool>('select');
  const [globalModeSync, setGlobalModeSync] = useState<boolean>(true);
  const [zoomPreset, setZoomPreset] = useState<ZoomPreset>('fit');
  const [customZoom, setCustomZoom] = useState<number>(0.85);
  const [gridSnap, setGridSnap] = useState<GridSnap>(4);
  const [showThumbGuard, setShowThumbGuard] = useState<boolean>(false);
  const [showHardwareShell, setShowHardwareShell] = useState<boolean>(true);
  const [pixelPreviewOverlay, setPixelPreviewOverlay] = useState<boolean>(false);
  const [macroPanelOpen, setMacroPanelOpen] = useState<boolean>(false);
  const [clipboard, setClipboard] = useState<Widget[]>([]);
  const [toastMessage, setToastMessage] = useState<string | null>(null);

  // Simulation-only refresh animation states (NEVER auto-triggered in Edit mode)
  const [fullRefreshSeq, setFullRefreshSeq] = useState<number>(0);
  const [partialFlashIds, setPartialFlashIds] = useState<Record<string, number>>({});
  const [partialRefreshCount, setPartialRefreshCount] = useState<number>(0);

  // 100% Real-Device reTerminal_Sticky_v2 Firmware Simulator state (used in Preview mode)
  const [simSource, setSimSource] = useState<'firmware' | 'custom_page'>('firmware');
  const [firmwareSim, setFirmwareSim] = useState<FirmwareSimState>(() =>
    createInitialFirmwareState('ota_0', loadNvsFromStorage())
  );

  // Undo / Redo history stacks
  const [past, setPast] = useState<ProjectIR[]>([]);
  const [future, setFuture] = useState<ProjectIR[]>([]);
  const toastTimerRef = useRef<number | null>(null);
  const rebootTimerRef = useRef<number | null>(null);

  const showToast = useCallback((msg: string) => {
    setToastMessage(msg);
    if (toastTimerRef.current !== null) {
      window.clearTimeout(toastTimerRef.current);
    }
    toastTimerRef.current = window.setTimeout(() => {
      setToastMessage(null);
    }, 2600);
  }, []);

  useEffect(() => {
    try {
      window.localStorage.setItem(STORAGE_KEY, JSON.stringify(project));
    } catch {
      // Ignore quota errors
    }
  }, [project]);

  useEffect(() => {
    saveNvsToStorage(firmwareSim.nvs);
  }, [firmwareSim.nvs]);

  useEffect(() => {
    if (!firmwareSim.rebootTarget) return;
    if (rebootTimerRef.current !== null) window.clearTimeout(rebootTimerRef.current);
    rebootTimerRef.current = window.setTimeout(() => {
      setFirmwareSim((prev) => firmwareReducer(prev, { type: 'COMPLETE_REBOOT' }));
      setFullRefreshSeq((s) => s + 1);
    }, 850);
    return () => {
      if (rebootTimerRef.current !== null) window.clearTimeout(rebootTimerRef.current);
    };
  }, [firmwareSim.rebootTarget]);

  const activePage: Page = useMemo(
    () => project.pages.find((p) => p.id === activePageId) ?? project.pages[0],
    [project.pages, activePageId]
  );

  const selectedWidgets: Widget[] = useMemo(
    () => activePage.widgets.filter((w) => selectedIds.includes(w.id)),
    [activePage.widgets, selectedIds]
  );

  const lintIssues: LintIssue[] = useMemo(() => lintPage(activePage), [activePage]);

  const commitProject = useCallback((updater: (prev: ProjectIR) => ProjectIR, recordHistory = true) => {
    setProject((prev) => {
      const next = updater(prev);
      if (recordHistory) {
        setPast((p) => [...p.slice(-(MAX_HISTORY - 1)), prev]);
        setFuture([]);
      }
      return next;
    });
  }, []);

  const updateActivePage = useCallback(
    (updater: (page: Page) => Page, recordHistory = true) => {
      commitProject(
        (prev) => ({
          ...prev,
          pages: prev.pages.map((p) => (p.id === activePage.id ? updater(p) : p)),
        }),
        recordHistory
      );
    },
    [activePage.id, commitProject]
  );

  const undo = useCallback(() => {
    setPast((prevPast) => {
      if (prevPast.length === 0) return prevPast;
      const previous = prevPast[prevPast.length - 1];
      setFuture((f) => [project, ...f.slice(0, MAX_HISTORY - 1)]);
      setProject(previous);
      setEditingWidgetId(null);
      showToast('已復原上一步');
      return prevPast.slice(0, -1);
    });
  }, [project, showToast]);

  const redo = useCallback(() => {
    setFuture((prevFuture) => {
      if (prevFuture.length === 0) return prevFuture;
      const next = prevFuture[0];
      setPast((p) => [...p.slice(-(MAX_HISTORY - 1)), project]);
      setProject(next);
      setEditingWidgetId(null);
      showToast('已重做操作');
      return prevFuture.slice(1);
    });
  }, [project, showToast]);

  // Explicit E-Ink Refresh Triggers (only used in Preview mode or manual test buttons)
  const triggerFullRefresh = useCallback(() => {
    setFullRefreshSeq((s) => s + 1);
    setPartialRefreshCount(0);
  }, []);

  const triggerPartialRefresh = useCallback(
    (widgetIds: string[]) => {
      const now = Date.now();
      setPartialFlashIds((prev) => {
        const next = { ...prev };
        widgetIds.forEach((id) => {
          next[id] = now;
        });
        return next;
      });
      setPartialRefreshCount((prev) => {
        const nextCount = prev + 1;
        if (nextCount >= activePage.auto_full_refresh_threshold) {
          window.setTimeout(() => {
            setFullRefreshSeq((s) => s + 1);
            setPartialRefreshCount(0);
            showToast(`已達 ${activePage.auto_full_refresh_threshold} 次局刷門檻，自動執行 4G 洗屏`);
          }, 300);
        }
        return nextCount;
      });
    },
    [activePage.auto_full_refresh_threshold, showToast]
  );

  // Page management
  const selectPage = useCallback((pageId: string) => {
    setActivePageId(pageId);
    setSelectedIds([]);
    setEditingWidgetId(null);
    setPartialRefreshCount(0);
  }, []);

  const addNewPage = useCallback(
    (partition: Partition = 'ota_0') => {
      const newId = uid('page');
      const index = project.pages.length + 1;
      const newPage: Page = {
        id: newId,
        name: `${index}. 自訂空白頁`,
        partition,
        orientation: 'portrait',
        width: HARDWARE_SPEC.PORTRAIT_W,
        height: HARDWARE_SPEC.PORTRAIT_H,
        display_mode: activePage.display_mode,
        dither_pattern: activePage.dither_pattern,
        auto_full_refresh_threshold: 5,
        widgets: [
          {
            id: uid('title'),
            type: 'text',
            name: '頁面標題',
            x: 24,
            y: 24,
            w: 320,
            h: 40,
            z: 1,
            style: {
              bg: 'transparent',
              fg: 'G3',
              border_color: 'transparent',
              border_width: 0,
              radius: 0,
              font_size: 26,
              font_weight: 800,
            },
            refresh: { partial_enabled: false, byte_aligned_8px: false },
            binding: { entity_id: `page.${newId}.title`, label: '雙擊開始編輯標題' },
          },
        ],
      };
      commitProject((prev) => ({ ...prev, pages: [...prev.pages, newPage] }));
      setActivePageId(newId);
      setSelectedIds([]);
      setEditingWidgetId(null);
      showToast(`已建立頁面：${newPage.name}`);
    },
    [activePage.display_mode, activePage.dither_pattern, commitProject, project.pages.length, showToast]
  );

  const duplicateActivePage = useCallback(() => {
    const cloneId = uid('page');
    const cloned: Page = {
      ...JSON.parse(JSON.stringify(activePage)),
      id: cloneId,
      name: `${activePage.name} (副本)`,
    };
    commitProject((prev) => ({ ...prev, pages: [...prev.pages, cloned] }));
    setActivePageId(cloneId);
    setSelectedIds([]);
    setEditingWidgetId(null);
    showToast('已複製目前頁面');
  }, [activePage, commitProject, showToast]);

  const deleteActivePage = useCallback(() => {
    if (project.pages.length <= 1) {
      showToast('至少須保留一個頁面');
      return;
    }
    const remaining = project.pages.filter((p) => p.id !== activePage.id);
    commitProject((prev) => ({ ...prev, pages: prev.pages.filter((p) => p.id !== activePage.id) }));
    setActivePageId(remaining[0].id);
    setSelectedIds([]);
    setEditingWidgetId(null);
    showToast('已刪除頁面');
  }, [activePage.id, commitProject, project.pages, showToast]);

  const setPageOrientation = useCallback(
    (orientation: Orientation) => {
      if (activePage.orientation === orientation) return;
      updateActivePage((p) => transformPageOrientation(p, orientation));
      showToast(orientation === 'landscape' ? '已旋轉為橫式 800×480（實體鍵朝正上方）' : '已切換為直式 480×800');
    },
    [activePage.orientation, showToast, updateActivePage]
  );

  /**
   * Instant Display Mode switch:
   * - ZERO screen flashing in Edit mode!
   * - When globalModeSync is ON, syncs all pages simultaneously so page switching never reverts unexpectedly.
   * - In Preview mode, triggers authentic 4G/1-bit flash feedback.
   */
  const setPageDisplayMode = useCallback(
    (mode: DisplayMode) => {
      if (globalModeSync) {
        commitProject((prev) => ({
          ...prev,
          pages: prev.pages.map((p) => ({ ...p, display_mode: mode })),
        }));
      } else {
        updateActivePage((p) => ({ ...p, display_mode: mode }));
      }
      if (studioMode === 'preview') {
        triggerFullRefresh();
      }
      showToast(
        mode === '1bit_dither'
          ? `已即時切換：1-bit 純黑白點陣${globalModeSync ? '（全頁同步）' : ''}`
          : `已即時切換：4 階灰階（全頁${globalModeSync ? '同步' : '單頁'}）`
      );
    },
    [commitProject, globalModeSync, showToast, studioMode, triggerFullRefresh, updateActivePage]
  );

  const applyDisplayModeToAllPages = useCallback(() => {
    const mode = activePage.display_mode;
    const dither = activePage.dither_pattern;
    commitProject((prev) => ({
      ...prev,
      pages: prev.pages.map((p) => ({
        ...p,
        display_mode: mode,
        dither_pattern: dither,
      })),
    }));
    showToast(`已將「${mode === '1bit_dither' ? '1-bit 點陣' : '4 灰階'}」套用至全部 ${project.pages.length} 個頁面`);
  }, [activePage.display_mode, activePage.dither_pattern, commitProject, project.pages.length, showToast]);

  const setPageDitherPattern = useCallback(
    (dither_pattern: DitherPattern) => {
      if (globalModeSync) {
        commitProject((prev) => ({
          ...prev,
          pages: prev.pages.map((p) => ({ ...p, dither_pattern })),
        }));
      } else {
        updateActivePage((p) => ({ ...p, dither_pattern }));
      }
    },
    [commitProject, globalModeSync, updateActivePage]
  );

  const updatePageMeta = useCallback(
    (patch: Partial<Pick<Page, 'name' | 'partition' | 'auto_full_refresh_threshold'>>) => {
      updateActivePage((p) => ({ ...p, ...patch }));
    },
    [updateActivePage]
  );

  // Widget creation: L1 Basic Atom
  const addBasicWidget = useCallback(
    (paletteId: string, x?: number, y?: number) => {
      const item = BASIC_PALETTE.find((b) => b.id === paletteId);
      if (!item) return;
      const newId = uid('w');
      const baseX = x ?? Math.max(16, Math.round((activePage.width - 200) / 2));
      const baseY = y ?? Math.max(64, Math.round((activePage.height - 120) / 2));
      const created = item.factory(baseX, baseY, newId);
      created.x = Math.max(0, Math.min(activePage.width - created.w, created.x));
      created.y = Math.max(0, Math.min(activePage.height - created.h, created.y));
      const maxZ = activePage.widgets.reduce((m, w) => Math.max(m, w.z), 0);
      created.z = maxZ + 1;
      updateActivePage((p) => ({ ...p, widgets: [...p.widgets, created] }));
      setSelectedIds([created.id]);
      setDrawingTool('select');
      showToast(`已加入：${item.label}`);
    },
    [activePage.height, activePage.widgets, activePage.width, showToast, updateActivePage]
  );

  // Widget creation: L2 Standalone Icon
  const addIconWidget = useCallback(
    (icon: EInkIconName, x?: number, y?: number) => {
      const meta = ICON_CATALOG.find((ic) => ic.icon === icon);
      const newId = uid('ico');
      const size = 48;
      const px = x ?? Math.round((activePage.width - size) / 2);
      const py = y ?? Math.round((activePage.height - size) / 2);
      const maxZ = activePage.widgets.reduce((m, w) => Math.max(m, w.z), 0);
      const created: Widget = {
        id: newId,
        type: 'icon',
        name: `${meta?.label ?? icon} 圖示`,
        x: Math.max(0, Math.min(activePage.width - size, px)),
        y: Math.max(0, Math.min(activePage.height - size, py)),
        w: size,
        h: size,
        z: maxZ + 1,
        style: {
          bg: 'transparent',
          fg: 'G3',
          border_color: 'transparent',
          border_width: 0,
          radius: 0,
          font_size: 20,
          font_weight: 700,
          stroke_width: 2.2,
        },
        refresh: { partial_enabled: false, byte_aligned_8px: false },
        binding: {
          entity_id: meta?.defaultEntity ?? `icon.${icon}`,
          label: meta?.label ?? icon,
          icon,
          interactive: false,
        },
      };
      updateActivePage((p) => ({ ...p, widgets: [...p.widgets, created] }));
      setSelectedIds([created.id]);
      setDrawingTool('select');
      showToast(`已加入獨立圖示：${meta?.label ?? icon}`);
    },
    [activePage.height, activePage.widgets, activePage.width, showToast, updateActivePage]
  );

  // Widget creation: L3 Decomposable Scene Kit
  const addSceneKit = useCallback(
    (kitId: string, x?: number, y?: number) => {
      const kit = SCENE_KITS.find((k) => k.id === kitId);
      if (!kit) return;
      const originX = Math.max(
        8,
        Math.min(activePage.width - kit.width, x ?? Math.round((activePage.width - kit.width) / 2))
      );
      const originY = Math.max(
        8,
        Math.min(activePage.height - kit.height, y ?? Math.round((activePage.height - kit.height) / 2))
      );
      const maxZ = activePage.widgets.reduce((m, w) => Math.max(m, w.z), 0);
      const prefix = uid('kit');
      const items = kit.build(originX, originY, prefix).map((w, idx) => ({
        ...w,
        z: maxZ + idx + 1,
      }));
      updateActivePage((p) => ({ ...p, widgets: [...p.widgets, ...items] }));
      setSelectedIds(items.map((i) => i.id));
      setDrawingTool('select');
      showToast(`已加入「${kit.label}」（${items.length} 個可拆解零件）`);
    },
    [activePage.height, activePage.widgets, activePage.width, showToast, updateActivePage]
  );

  // Widget creation: Custom Image Upload with Live 1-bit / 4G conversion
  const addImageFromFile = useCallback(
    async (file: File, x?: number, y?: number) => {
      try {
        const loaded = await loadUploadedImageFile(file, 360);
        const maxW = Math.min(260, activePage.width - 32);
        const scale = Math.min(1, maxW / loaded.width);
        const w = Math.max(48, Math.round(loaded.width * scale));
        const h = Math.max(48, Math.round(loaded.height * scale));
        const px = x ?? Math.round((activePage.width - w) / 2);
        const py = y ?? Math.round((activePage.height - h) / 2);
        const maxZ = activePage.widgets.reduce((m, item) => Math.max(m, item.z), 0);
        const cleanName = file.name.replace(/\.[^.]+$/, '') || '匯入圖案';
        const newWidget: Widget = {
          id: uid('img'),
          type: 'image',
          name: cleanName,
          x: Math.max(0, Math.min(activePage.width - w, px)),
          y: Math.max(0, Math.min(activePage.height - h, py)),
          w,
          h,
          z: maxZ + 1,
          style: {
            bg: 'transparent',
            fg: 'G3',
            border_color: 'transparent',
            border_width: 0,
            radius: 0,
            font_size: 18,
            font_weight: 600,
          },
          refresh: { partial_enabled: false, byte_aligned_8px: false },
          binding: {
            entity_id: `image.${cleanName.toLowerCase().replace(/[^a-z0-9]/g, '_') || 'custom'}`,
            label: cleanName,
            image: {
              src: loaded.src,
              threshold: 138,
              contrast: 15,
              invert: false,
              ditherMode: 'auto',
              naturalWidth: loaded.width,
              naturalHeight: loaded.height,
            },
          },
        };
        updateActivePage((p) => ({ ...p, widgets: [...p.widgets, newWidget] }));
        setSelectedIds([newWidget.id]);
        setDrawingTool('select');
        showToast(`已匯入並轉換電子紙圖案：${cleanName}`);
      } catch (err) {
        showToast(err instanceof Error ? err.message : '圖片匯入失敗');
      }
    },
    [activePage.height, activePage.widgets, activePage.width, showToast, updateActivePage]
  );

  const replaceWidgetImage = useCallback(
    async (widgetId: string, file: File) => {
      try {
        const loaded = await loadUploadedImageFile(file, 360);
        updateActivePage((p) => ({
          ...p,
          widgets: p.widgets.map((w) =>
            w.id === widgetId && w.binding.image
              ? {
                  ...w,
                  binding: {
                    ...w.binding,
                    image: {
                      ...w.binding.image,
                      src: loaded.src,
                      naturalWidth: loaded.width,
                      naturalHeight: loaded.height,
                    },
                  },
                }
              : w
          ),
        }));
        showToast('已更新圖案並即時重新轉換');
      } catch (err) {
        showToast(err instanceof Error ? err.message : '更換圖案失敗');
      }
    },
    [showToast, updateActivePage]
  );

  // MS-Paint Style Direct Canvas Draw creation
  const createDrawnWidget = useCallback(
    (tool: Exclude<DrawingTool, 'select'>, rect: { x: number; y: number; w: number; h: number }) => {
      const id = uid(tool);
      const maxZ = activePage.widgets.reduce((m, w) => Math.max(m, w.z), 0);
      let created: Widget;

      if (tool === 'rect') {
        created = {
          id,
          type: 'rect',
          name: '自繪矩形',
          x: rect.x,
          y: rect.y,
          w: Math.max(24, rect.w),
          h: Math.max(24, rect.h),
          z: maxZ + 1,
          style: { bg: 'G1', fg: 'G3', border_color: 'G3', border_width: 2, radius: 10, font_size: 18, font_weight: 600 },
          refresh: { partial_enabled: false, byte_aligned_8px: false },
          binding: { entity_id: `shape.${id}`, label: '' },
        };
      } else if (tool === 'ellipse') {
        created = {
          id,
          type: 'ellipse',
          name: '自繪圓形',
          x: rect.x,
          y: rect.y,
          w: Math.max(24, rect.w),
          h: Math.max(24, rect.h),
          z: maxZ + 1,
          style: { bg: 'G1', fg: 'G3', border_color: 'G3', border_width: 2, radius: 999, font_size: 18, font_weight: 600 },
          refresh: { partial_enabled: false, byte_aligned_8px: false },
          binding: { entity_id: `shape.${id}`, label: '' },
        };
      } else if (tool === 'line') {
        const isHorizontal = rect.w >= rect.h;
        created = {
          id,
          type: 'line',
          name: isHorizontal ? '自繪水平線' : '自繪垂直線',
          x: rect.x,
          y: rect.y,
          w: isHorizontal ? Math.max(24, rect.w) : Math.max(3, Math.min(8, rect.w || 4)),
          h: isHorizontal ? Math.max(3, Math.min(8, rect.h || 4)) : Math.max(24, rect.h),
          z: maxZ + 1,
          style: { bg: 'G3', fg: 'G3', border_color: 'transparent', border_width: 0, radius: 0, font_size: 18, font_weight: 600 },
          refresh: { partial_enabled: false, byte_aligned_8px: false },
          binding: { entity_id: `line.${id}`, label: '' },
        };
      } else {
        created = {
          id,
          type: 'text',
          name: '自繪文字',
          x: rect.x,
          y: rect.y,
          w: Math.max(140, rect.w),
          h: Math.max(40, rect.h),
          z: maxZ + 1,
          style: { bg: 'transparent', fg: 'G3', border_color: 'transparent', border_width: 0, radius: 0, font_size: 24, font_weight: 700 },
          refresh: { partial_enabled: false, byte_aligned_8px: false },
          binding: { entity_id: `text.${id}`, label: '請輸入文字' },
        };
      }

      updateActivePage((p) => ({ ...p, widgets: [...p.widgets, created] }));
      setSelectedIds([created.id]);
      setDrawingTool('select');
      if (tool === 'text') {
        setEditingWidgetId(created.id);
      }
    },
    [activePage.widgets, updateActivePage]
  );

  // Prefab insertion (remains a decomposable atomic group!)
  const instantiatePrefab = useCallback(
    (prefabId: string, x?: number, y?: number) => {
      const prefab = project.prefabs.find((pf) => pf.id === prefabId);
      if (!prefab) return;
      const baseX = x ?? Math.max(16, Math.round((activePage.width - prefab.width) / 2));
      const baseY = y ?? Math.max(64, Math.round((activePage.height - prefab.height) / 2));
      const maxZ = activePage.widgets.reduce((m, w) => Math.max(m, w.z), 0);
      const groupId = uid('grp');
      const created: Widget[] = prefab.widgets.map((tpl, idx) => ({
        ...JSON.parse(JSON.stringify(tpl)),
        id: uid('pf'),
        x: Math.max(0, Math.min(activePage.width - tpl.w, baseX + tpl.x)),
        y: Math.max(0, Math.min(activePage.height - tpl.h, baseY + tpl.y)),
        z: maxZ + idx + 1,
        groupId,
        groupName: prefab.name,
      }));
      updateActivePage((p) => ({ ...p, widgets: [...p.widgets, ...created] }));
      setSelectedIds(created.map((w) => w.id));
      showToast(`已置入自訂元件：${prefab.name}`);
    },
    [activePage.height, activePage.widgets, activePage.width, project.prefabs, showToast, updateActivePage]
  );

  const saveSelectionAsPrefab = useCallback(
    (name: string) => {
      const trimmed = name.trim();
      if (!trimmed || selectedWidgets.length === 0) return;
      const minX = Math.min(...selectedWidgets.map((w) => w.x));
      const minY = Math.min(...selectedWidgets.map((w) => w.y));
      const maxX = Math.max(...selectedWidgets.map((w) => w.x + w.w));
      const maxY = Math.max(...selectedWidgets.map((w) => w.y + w.h));
      const normalized = selectedWidgets.map(({ id: _id, z: _z, ...rest }) => ({
        ...JSON.parse(JSON.stringify(rest)),
        x: rest.x - minX,
        y: rest.y - minY,
      }));
      const prefab: CustomPrefab = {
        id: uid('prefab'),
        name: trimmed,
        category: '我的自訂',
        width: maxX - minX,
        height: maxY - minY,
        createdAt: new Date().toISOString().slice(0, 10),
        widgets: normalized,
      };
      commitProject((prev) => ({ ...prev, prefabs: [prefab, ...prev.prefabs] }));
      showToast(`已封裝至我的自訂元件：${trimmed}`);
    },
    [commitProject, selectedWidgets, showToast]
  );

  const deletePrefab = useCallback(
    (prefabId: string) => {
      commitProject((prev) => ({ ...prev, prefabs: prev.prefabs.filter((pf) => pf.id !== prefabId) }));
      showToast('已刪除自訂元件');
    },
    [commitProject, showToast]
  );

  // Widget edits
  const updateWidget = useCallback(
    (widgetId: string, updater: (w: Widget) => Widget, recordHistory = true) => {
      updateActivePage(
        (p) => ({
          ...p,
          widgets: p.widgets.map((w) => (w.id === widgetId ? updater(w) : w)),
        }),
        recordHistory
      );
    },
    [updateActivePage]
  );

  const updateMultipleWidgets = useCallback(
    (widgetIds: string[], updater: (w: Widget) => Widget, recordHistory = true) => {
      const set = new Set(widgetIds);
      updateActivePage(
        (p) => ({
          ...p,
          widgets: p.widgets.map((w) => (set.has(w.id) ? updater(w) : w)),
        }),
        recordHistory
      );
    },
    [updateActivePage]
  );

  const commitDragSnapshot = useCallback(
    (beforePage: Page) => {
      setPast((p) => [
        ...p.slice(-(MAX_HISTORY - 1)),
        {
          ...project,
          pages: project.pages.map((pg) => (pg.id === beforePage.id ? beforePage : pg)),
        },
      ]);
      setFuture([]);
    },
    [project]
  );

  const deleteSelected = useCallback(() => {
    if (selectedIds.length === 0) return;
    const set = new Set(selectedIds);
    updateActivePage((p) => ({
      ...p,
      widgets: p.widgets.filter((w) => !set.has(w.id)),
    }));
    setSelectedIds([]);
    setEditingWidgetId(null);
    showToast(`已刪除 ${set.size} 個元素`);
  }, [selectedIds, showToast, updateActivePage]);

  const copySelected = useCallback(() => {
    if (selectedWidgets.length === 0) return;
    setClipboard(JSON.parse(JSON.stringify(selectedWidgets)));
    showToast(`已複製 ${selectedWidgets.length} 個元素`);
  }, [selectedWidgets, showToast]);

  const pasteClipboard = useCallback(() => {
    if (clipboard.length === 0) return;
    const maxZ = activePage.widgets.reduce((m, w) => Math.max(m, w.z), 0);
    const groupMap = new Map<string, string>();
    const pasted: Widget[] = clipboard.map((w, idx) => {
      let nextGroup = w.groupId;
      if (w.groupId) {
        if (!groupMap.has(w.groupId)) groupMap.set(w.groupId, uid('grp'));
        nextGroup = groupMap.get(w.groupId);
      }
      return {
        ...JSON.parse(JSON.stringify(w)),
        id: uid('w'),
        groupId: nextGroup,
        x: Math.min(activePage.width - w.w, w.x + 16),
        y: Math.min(activePage.height - w.h, w.y + 16),
        z: maxZ + idx + 1,
      };
    });
    updateActivePage((p) => ({ ...p, widgets: [...p.widgets, ...pasted] }));
    setSelectedIds(pasted.map((w) => w.id));
    showToast(`已貼上 ${pasted.length} 個元素`);
  }, [activePage.height, activePage.widgets, activePage.width, clipboard, showToast, updateActivePage]);

  const duplicateSelected = useCallback(() => {
    if (selectedWidgets.length === 0) return;
    const maxZ = activePage.widgets.reduce((m, w) => Math.max(m, w.z), 0);
    const groupMap = new Map<string, string>();
    const duped: Widget[] = selectedWidgets.map((w, idx) => {
      let nextGroup = w.groupId;
      if (w.groupId) {
        if (!groupMap.has(w.groupId)) groupMap.set(w.groupId, uid('grp'));
        nextGroup = groupMap.get(w.groupId);
      }
      return {
        ...JSON.parse(JSON.stringify(w)),
        id: uid('w'),
        groupId: nextGroup,
        x: Math.min(activePage.width - w.w, w.x + 16),
        y: Math.min(activePage.height - w.h, w.y + 16),
        z: maxZ + idx + 1,
      };
    });
    updateActivePage((p) => ({ ...p, widgets: [...p.widgets, ...duped] }));
    setSelectedIds(duped.map((w) => w.id));
    showToast(`已重製 ${duped.length} 個元素`);
  }, [activePage.height, activePage.widgets, activePage.width, selectedWidgets, showToast, updateActivePage]);

  const nudgeSelected = useCallback(
    (dx: number, dy: number) => {
      if (selectedIds.length === 0) return;
      updateMultipleWidgets(selectedIds, (w) => {
        if (w.locked) return w;
        const nx = Math.max(0, Math.min(activePage.width - w.w, w.x + dx));
        const ny = Math.max(0, Math.min(activePage.height - w.h, w.y + dy));
        return { ...w, x: nx, y: ny };
      });
    },
    [activePage.height, activePage.width, selectedIds, updateMultipleWidgets]
  );

  const alignSelected = useCallback(
    (op: AlignCommand) => {
      if (selectedIds.length < 1) return;
      updateActivePage((p) => ({
        ...p,
        widgets: alignWidgets(p.widgets, selectedIds, op, p.width, p.height),
      }));
    },
    [selectedIds, updateActivePage]
  );

  const groupSelected = useCallback(() => {
    if (selectedIds.length < 2) return;
    const gid = uid('grp');
    updateMultipleWidgets(selectedIds, (w) => ({ ...w, groupId: gid, groupName: w.groupName || '自訂群組' }));
    showToast(`已將 ${selectedIds.length} 個元素組成群組`);
  }, [selectedIds, showToast, updateMultipleWidgets]);

  const ungroupSelected = useCallback(() => {
    if (selectedIds.length === 0) return;
    updateMultipleWidgets(selectedIds, (w) => ({ ...w, groupId: undefined, groupName: undefined }));
    showToast('已拆解群組，現在可自由編輯每個單獨零件');
  }, [selectedIds, showToast, updateMultipleWidgets]);

  const reorderLayer = useCallback(
    (widgetId: string, dir: 'top' | 'bottom' | 'up' | 'down') => {
      updateActivePage((p) => {
        const sorted = [...p.widgets].sort((a, b) => a.z - b.z);
        const idx = sorted.findIndex((w) => w.id === widgetId);
        if (idx === -1) return p;
        const [item] = sorted.splice(idx, 1);
        if (dir === 'top') sorted.push(item);
        else if (dir === 'bottom') sorted.unshift(item);
        else if (dir === 'up') sorted.splice(Math.min(sorted.length, idx + 1), 0, item);
        else sorted.splice(Math.max(0, idx - 1), 0, item);
        return {
          ...p,
          widgets: sorted.map((w, i) => ({ ...w, z: i + 1 })),
        };
      });
    },
    [updateActivePage]
  );

  const alignWidgetTo8Px = useCallback(
    (widgetId: string) => {
      updateWidget(widgetId, (w) => ({
        ...w,
        x: alignTo8Px(w.x),
        w: Math.max(8, alignTo8Px(w.w)),
        refresh: { ...w.refresh, byte_aligned_8px: true },
      }));
      showToast('已對齊 X 座標與寬度至 8px 倍數');
    },
    [showToast, updateWidget]
  );

  const fixLintIssue = useCallback(
    (issue: LintIssue) => {
      updateWidget(issue.widgetId, (w) => applyLintFix(w, issue));
      showToast(`已修正：${issue.fixLabel ?? issue.widgetName}`);
    },
    [showToast, updateWidget]
  );

  // Macro Recorder & Preview Playback (ONLY runs refresh animations in Preview or explicit playback)
  const addMacro = useCallback(
    (macro: InteractionMacro) => {
      commitProject((prev) => ({ ...prev, macros: [macro, ...prev.macros] }));
      showToast(`已新增互動劇本：${macro.name}`);
    },
    [commitProject, showToast]
  );

  const updateMacro = useCallback(
    (macroId: string, updater: (m: InteractionMacro) => InteractionMacro) => {
      commitProject((prev) => ({
        ...prev,
        macros: prev.macros.map((m) => (m.id === macroId ? updater(m) : m)),
      }));
    },
    [commitProject]
  );

  const deleteMacro = useCallback(
    (macroId: string) => {
      commitProject((prev) => ({
        ...prev,
        macros: prev.macros.filter((m) => m.id !== macroId),
      }));
      showToast('已刪除互動劇本');
    },
    [commitProject, showToast]
  );

  const executeMacroStep = useCallback(
    (step: MacroStep) => {
      if (step.buzzerBeep) playBuzzerBeep();
      if (step.patches.length > 0) {
        updateActivePage(
          (p) => ({
            ...p,
            widgets: p.widgets.map((w) => {
              const patch = step.patches.find((pt) => pt.widgetId === w.id);
              if (!patch) return w;
              return {
                ...w,
                style: {
                  ...w.style,
                  ...(patch.bg !== undefined ? { bg: patch.bg } : {}),
                  ...(patch.fg !== undefined ? { fg: patch.fg } : {}),
                  ...(patch.border_width !== undefined ? { border_width: patch.border_width } : {}),
                },
                binding: {
                  ...w.binding,
                  ...(patch.label !== undefined ? { label: patch.label } : {}),
                  ...(patch.checked !== undefined ? { checked: patch.checked } : {}),
                  ...(patch.progress !== undefined ? { progress: patch.progress } : {}),
                },
              };
            }),
          }),
          false
        );
      }
      if (step.refreshType === 'full_4g') {
        triggerFullRefresh();
      } else {
        const ids = step.patches.map((pt) => pt.widgetId);
        if (ids.length > 0) triggerPartialRefresh(ids);
      }
    },
    [triggerFullRefresh, triggerPartialRefresh, updateActivePage]
  );

  const playMacro = useCallback(
    (macro: InteractionMacro) => {
      if (macro.trigger.pageId !== activePage.id) {
        setActivePageId(macro.trigger.pageId);
      }
      let elapsed = 0;
      macro.steps.forEach((step) => {
        elapsed += Math.max(80, step.delayMs);
        window.setTimeout(() => {
          executeMacroStep(step);
        }, elapsed);
      });
      showToast(`正在模擬回放：${macro.name}`);
    },
    [activePage.id, executeMacroStep, showToast]
  );

  const handlePreviewWidgetTap = useCallback(
    (widget: Widget) => {
      const matched = project.macros.find(
        (m) =>
          m.trigger.kind === 'widget_tap' &&
          m.trigger.pageId === activePage.id &&
          m.trigger.widgetId === widget.id
      );
      if (matched) {
        playMacro(matched);
        return;
      }

      // Direct interactive behavior in Simulation mode
      if (widget.type === 'toggle_switch') {
        playBuzzerBeep();
        const nextChecked = !widget.binding.checked;
        updateWidget(
          widget.id,
          (w) => ({
            ...w,
            style: {
              ...w.style,
              bg: nextChecked ? 'G3' : 'G0',
              fg: nextChecked ? 'G0' : 'G3',
            },
            binding: {
              ...w.binding,
              checked: nextChecked,
              label: nextChecked ? '開啟' : '關閉',
            },
          }),
          false
        );
        triggerPartialRefresh([widget.id]);
        showToast(`${widget.name}：${nextChecked ? '開啟' : '關閉'}（1-bit 局刷）`);
        return;
      }

      if (widget.binding.touch_action?.startsWith('open_page:')) {
        const targetId = widget.binding.touch_action.replace('open_page:', '');
        if (project.pages.some((p) => p.id === targetId)) {
          playBuzzerBeep();
          setActivePageId(targetId);
          triggerFullRefresh();
          return;
        }
      }

      if (widget.binding.touch_action === 'epd:full_refresh') {
        playBuzzerBeep();
        triggerFullRefresh();
        showToast('已執行 4G 全刷洗屏');
        return;
      }

      if (widget.binding.interactive || widget.type === 'button') {
        playBuzzerBeep();
        if (widget.refresh.partial_enabled) {
          triggerPartialRefresh([widget.id]);
        } else {
          triggerFullRefresh();
        }
        showToast(`觸發：${widget.binding.label || widget.name}`);
      }
    },
    [activePage.id, playMacro, project.macros, project.pages, showToast, triggerFullRefresh, triggerPartialRefresh, updateWidget]
  );

  const dispatchFirmware = useCallback(
    (action: FirmwareAction) => {
      setFirmwareSim((prev) => {
        const next = firmwareReducer(prev, action);
        if (next.lastRefreshSeq !== prev.lastRefreshSeq) {
          if (next.nvs.buzzerEnabled) {
            playBuzzerBeep();
          }
          if (next.lastRefreshType === 'full_4g') {
            setFullRefreshSeq((s) => s + 1);
            setPartialRefreshCount(0);
          } else if (next.lastRefreshType === 'partial_1bit') {
            setPartialRefreshCount((c) => c + 1);
          }
          if (next.lastToast) {
            showToast(next.lastToast);
          }
        }
        return next;
      });
    },
    [showToast]
  );

  const openMatchingDesignPageFromSim = useCallback(() => {
    let targetId = 'p_clock_weather';
    if (firmwareSim.menuOpen) {
      targetId = 'p_floating_menu';
    } else if (firmwareSim.sleeping) {
      targetId = 'p_calendar';
    } else if (firmwareSim.slot === 'ota_0') {
      if (firmwareSim.ota0SubView === 'settings') targetId = 'p_local_settings';
      else if (firmwareSim.ota0SubView === 'web_studio') targetId = 'p_web_studio';
      else if (firmwareSim.ota0SubView === 'usb_display') targetId = 'p_usb_subdisplay';
      else if (firmwareSim.ota0Page > 0) targetId = 'p_stock_board';
      else targetId = 'p_clock_weather';
    } else if (firmwareSim.slot === 'ota_1') {
      if (firmwareSim.ota1Page === 0) targetId = 'p_ai_voice';
      else if (firmwareSim.ota1Page === 1) targetId = 'p_ha_control';
      else targetId = 'p_device_status';
    } else if (firmwareSim.slot === 'ota_2') {
      targetId = firmwareSim.ota2View === 'reader' ? 'p_reader_full' : 'p_bookshelf';
    }
    const found = project.pages.find((p) => p.id === targetId);
    if (found) setActivePageId(found.id);
    setStudioMode('edit');
    setSelectedIds([]);
    showToast(`已切回設計模式：${found?.name ?? targetId}`);
  }, [firmwareSim, project.pages, showToast]);

  const enterSimulationMode = useCallback(() => {
    const slotMap: Record<Partition, FirmwareSlot> = {
      ota_0: 'ota_0',
      ota_1: 'ota_1',
      ota_2: 'ota_2',
      global: firmwareSim.slot,
    };
    const nextSlot = slotMap[activePage.partition] ?? 'ota_0';
    setFirmwareSim((prev) => {
      let next = firmwareReducer(prev, { type: 'BOOT_SLOT', slot: nextSlot, instant: true });
      if (activePage.id === 'p_floating_menu') {
        next = firmwareReducer(next, { type: 'TOGGLE_MENU', open: true });
      } else if (activePage.id === 'p_calendar') {
        next = firmwareReducer(next, { type: 'ENTER_SLEEP', style: 'calendar' });
      } else if (activePage.id === 'p_usb_subdisplay') {
        next = firmwareReducer(next, { type: 'OTA0_OPEN_USB_DISPLAY' });
      } else if (activePage.id === 'p_stock_board') {
        next = firmwareReducer(next, { type: 'SET_OTA0_PAGE', page: 1 });
      } else if (activePage.id === 'p_local_settings') {
        next = firmwareReducer(next, { type: 'MENU_OPEN_SETTINGS' });
      } else if (activePage.id === 'p_web_studio') {
        next = firmwareReducer(next, { type: 'MENU_OPEN_WEB_STUDIO' });
      } else if (activePage.id === 'p_ai_voice') {
        next = firmwareReducer(next, { type: 'SET_OTA1_PAGE', page: 0 });
      } else if (activePage.id === 'p_ha_control') {
        next = firmwareReducer(next, { type: 'SET_OTA1_PAGE', page: 1 });
      } else if (activePage.id === 'p_device_status') {
        next = firmwareReducer(next, { type: 'SET_OTA1_PAGE', page: 2 });
      } else if (activePage.id === 'p_reader_full') {
        next = firmwareReducer(next, { type: 'READER_OPEN_BOOK', bookId: prev.activeBookId });
      }
      return next;
    });
    setSimSource('firmware');
    setStudioMode('preview');
    setSelectedIds([]);
    setEditingWidgetId(null);
  }, [activePage.id, activePage.partition, firmwareSim.slot]);

  // Physical side keys: Top -> Bottom = OK -> UP -> DOWN (supports short / medium / long hold!)
  const handlePhysicalKeyPress = useCallback(
    (key: PhysicalKeyTrigger, hold: 'short' | 'medium' | 'long' = 'short') => {
      if (studioMode === 'preview' && simSource === 'firmware') {
        dispatchFirmware({ type: 'PRESS_KEY', key, hold });
        return;
      }

      const matched = project.macros.find(
        (m) => m.trigger.kind === 'physical_key' && m.trigger.pageId === activePage.id && m.trigger.key === key
      );
      if (matched) {
        playMacro(matched);
        return;
      }

      if (studioMode === 'preview') {
        playBuzzerBeep();
      }

      const idx = project.pages.findIndex((p) => p.id === activePage.id);
      if (key === 'KEY_UP') {
        const prevIdx = (idx - 1 + project.pages.length) % project.pages.length;
        setActivePageId(project.pages[prevIdx].id);
        setSelectedIds([]);
        setEditingWidgetId(null);
        if (studioMode === 'preview') triggerFullRefresh();
        showToast(`UP 鍵：切換至 ${project.pages[prevIdx].name}`);
      } else if (key === 'KEY_DOWN') {
        const nextIdx = (idx + 1) % project.pages.length;
        setActivePageId(project.pages[nextIdx].id);
        setSelectedIds([]);
        setEditingWidgetId(null);
        if (studioMode === 'preview') triggerFullRefresh();
        showToast(`DOWN 鍵：切換至 ${project.pages[nextIdx].name}`);
      } else if (key === 'KEY_OK') {
        if (studioMode === 'preview') {
          triggerFullRefresh();
          showToast('OK 鍵：確認 / 觸發 4G 洗屏');
        } else {
          showToast('OK 鍵（設計模式不閃屏，切換「模擬」即可實測實機系統）');
        }
      }
    },
    [activePage.id, dispatchFirmware, playMacro, project.macros, project.pages, showToast, simSource, studioMode, triggerFullRefresh]
  );

  const importProjectJson = useCallback(
    (jsonText: string) => {
      try {
        const parsed = JSON.parse(jsonText) as ProjectIR;
        if (!parsed || !Array.isArray(parsed.pages) || parsed.pages.length === 0) {
          throw new Error('無效的 Layout JSON 格式');
        }
        commitProject(() => parsed);
        setActivePageId(parsed.pages[0].id);
        setSelectedIds([]);
        setEditingWidgetId(null);
        showToast(`已成功匯入專案（共 ${parsed.pages.length} 頁）`);
      } catch (err) {
        showToast(`匯入失敗：${err instanceof Error ? err.message : 'JSON 解析錯誤'}`);
      }
    },
    [commitProject, showToast]
  );

  const resetToDefaults = useCallback(() => {
    const fresh = createDefaultProject();
    commitProject(() => fresh);
    setActivePageId(fresh.pages[0].id);
    setSelectedIds([]);
    setEditingWidgetId(null);
    showToast('已還原 11 頁原子化預設範本');
  }, [commitProject, showToast]);

  return {
    project,
    activePage,
    activePageId,
    selectedIds,
    selectedWidgets,
    editingWidgetId,
    studioMode,
    drawingTool,
    globalModeSync,
    zoomPreset,
    customZoom,
    gridSnap,
    showThumbGuard,
    showHardwareShell,
    pixelPreviewOverlay,
    macroPanelOpen,
    lintIssues,
    toastMessage,
    fullRefreshSeq,
    partialFlashIds,
    partialRefreshCount,
    simSource,
    firmwareSim,
    canUndo: past.length > 0,
    canRedo: future.length > 0,
    setSelectedIds,
    setEditingWidgetId,
    setStudioMode,
    setSimSource,
    enterSimulationMode,
    dispatchFirmware,
    openMatchingDesignPageFromSim,
    setDrawingTool,
    setGlobalModeSync,
    setZoomPreset,
    setCustomZoom,
    setGridSnap,
    setShowThumbGuard,
    setShowHardwareShell,
    setPixelPreviewOverlay,
    setMacroPanelOpen,
    showToast,
    selectPage,
    addNewPage,
    duplicateActivePage,
    deleteActivePage,
    setPageOrientation,
    setPageDisplayMode,
    applyDisplayModeToAllPages,
    setPageDitherPattern,
    updatePageMeta,
    addBasicWidget,
    addIconWidget,
    addSceneKit,
    addImageFromFile,
    replaceWidgetImage,
    createDrawnWidget,
    instantiatePrefab,
    saveSelectionAsPrefab,
    deletePrefab,
    updateWidget,
    updateMultipleWidgets,
    commitDragSnapshot,
    deleteSelected,
    copySelected,
    pasteClipboard,
    duplicateSelected,
    nudgeSelected,
    alignSelected,
    groupSelected,
    ungroupSelected,
    reorderLayer,
    alignWidgetTo8Px,
    fixLintIssue,
    triggerFullRefresh,
    triggerPartialRefresh,
    addMacro,
    updateMacro,
    deleteMacro,
    playMacro,
    handlePreviewWidgetTap,
    handlePhysicalKeyPress,
    importProjectJson,
    resetToDefaults,
    undo,
    redo,
  };
}

export type StudioStore = ReturnType<typeof useStudioStore>;
