import React, { useRef, useState } from 'react';
import {
  Activity,
  ArrowDown,
  ArrowUp,
  BookOpen,
  Box,
  CalendarDays,
  Circle,
  Clock,
  Cpu,
  Eye,
  EyeOff,
  FileText,
  Hash,
  Home,
  ImagePlus,
  Layers,
  LayoutGrid,
  Lock,
  Menu,
  Mic,
  Minus,
  Monitor,
  Moon,
  MousePointerClick,
  Package,
  Settings,
  SlidersHorizontal,
  Sparkles,
  Square,
  StickyNote,
  Tag,
  ToggleRight,
  Trash2,
  TrendingUp,
  Type,
  Unlock,
  Wifi,
} from 'lucide-react';
import { BASIC_PALETTE, ICON_CATALOG, SCENE_KITS } from '../data/templates';
import { ZH_TW } from '../i18n/zhTw';
import { StudioStore } from '../store/useStudioStore';
import { EInkIconName, EPD_PALETTE, WidgetType } from '../types/studio';
import { renderEInkIcon } from './WidgetRenderer';

interface LeftSidebarProps {
  store: StudioStore;
}

type SidebarTab = 'basic' | 'icons' | 'kits' | 'layers';

function paletteIcon(type: WidgetType): React.ReactNode {
  const cls = 'text-slate-700 shrink-0';
  switch (type) {
    case 'rect':
      return <Square size={14} className={cls} />;
    case 'ellipse':
      return <Circle size={14} className={cls} />;
    case 'line':
      return <Minus size={14} className={cls} />;
    case 'text':
      return <Type size={14} className={cls} />;
    case 'hero_number':
      return <Hash size={14} className={cls} />;
    case 'reader_text':
      return <FileText size={14} className={cls} />;
    case 'button':
      return <MousePointerClick size={14} className={cls} />;
    case 'pill_badge':
      return <Tag size={14} className={cls} />;
    case 'toggle_switch':
      return <ToggleRight size={14} className={cls} />;
    case 'progress_bar':
      return <SlidersHorizontal size={14} className={cls} />;
    case 'sparkline':
      return <Activity size={14} className={cls} />;
    case 'calendar_grid':
      return <CalendarDays size={14} className={cls} />;
    default:
      return <Box size={14} className={cls} />;
  }
}

export const LeftSidebar: React.FC<LeftSidebarProps> = ({ store }) => {
  const [tab, setTab] = useState<SidebarTab>('basic');
  const imgInputRef = useRef<HTMLInputElement>(null);

  // When running the real v2 firmware simulator, replace design drawing palette with direct Screen Navigator
  if (store.studioMode === 'preview' && store.simSource === 'firmware') {
    const sim = store.firmwareSim;
    const isOta0Clock = !sim.sleeping && !sim.menuOpen && sim.slot === 'ota_0' && sim.ota0SubView === 'dashboard' && sim.ota0Page === 0 && sim.nvs.clockView === 0;
    const isOta0Memo = !sim.sleeping && !sim.menuOpen && sim.slot === 'ota_0' && sim.ota0SubView === 'dashboard' && sim.ota0Page === 0 && sim.nvs.clockView === 1;
    const isOta0Stock = (p: number) => !sim.sleeping && !sim.menuOpen && sim.slot === 'ota_0' && sim.ota0SubView === 'dashboard' && sim.ota0Page === p;
    const isOta0Settings = !sim.sleeping && !sim.menuOpen && sim.slot === 'ota_0' && sim.ota0SubView === 'settings';
    const isOta0Web = !sim.sleeping && !sim.menuOpen && sim.slot === 'ota_0' && sim.ota0SubView === 'web_studio';
    const isOta1Page = (p: 0 | 1 | 2) => !sim.sleeping && !sim.menuOpen && sim.slot === 'ota_1' && sim.ota1Page === p;
    const isOta2Shelf = !sim.sleeping && !sim.menuOpen && sim.slot === 'ota_2' && sim.ota2View === 'bookshelf';
    const isOta2Reader = !sim.sleeping && !sim.menuOpen && sim.slot === 'ota_2' && sim.ota2View === 'reader';
    const isOta0Usb = !sim.sleeping && !sim.menuOpen && sim.slot === 'ota_0' && sim.ota0SubView === 'usb_display';

    const jumpOta0Main = (page: number, clockView: 0 | 1 = 0) => {
      if (sim.sleeping) store.dispatchFirmware({ type: 'WAKE_FROM_SLEEP' });
      if (sim.menuOpen) store.dispatchFirmware({ type: 'TOGGLE_MENU', open: false });
      if (sim.slot !== 'ota_0') store.dispatchFirmware({ type: 'BOOT_SLOT', slot: 'ota_0', instant: true });
      store.dispatchFirmware({ type: 'EXIT_OTA0_SUBVIEW' });
      store.dispatchFirmware({ type: 'SET_OTA0_PAGE', page });
      if (page === 0 && sim.nvs.clockView !== clockView) {
        store.dispatchFirmware({ type: 'TOGGLE_CLOCK_VIEW' });
      }
    };

    const jumpOta1 = (page: 0 | 1 | 2) => {
      if (sim.sleeping) store.dispatchFirmware({ type: 'WAKE_FROM_SLEEP' });
      if (sim.menuOpen) store.dispatchFirmware({ type: 'TOGGLE_MENU', open: false });
      if (sim.slot !== 'ota_1') store.dispatchFirmware({ type: 'BOOT_SLOT', slot: 'ota_1', instant: true });
      store.dispatchFirmware({ type: 'HA_OPEN_DETAIL', idx: null });
      store.dispatchFirmware({ type: 'SET_OTA1_PAGE', page });
    };

    const jumpOta2 = (openFirstBook: boolean) => {
      if (sim.sleeping) store.dispatchFirmware({ type: 'WAKE_FROM_SLEEP' });
      if (sim.menuOpen) store.dispatchFirmware({ type: 'TOGGLE_MENU', open: false });
      if (sim.slot !== 'ota_2') store.dispatchFirmware({ type: 'BOOT_SLOT', slot: 'ota_2', instant: true });
      if (openFirstBook) {
        store.dispatchFirmware({ type: 'READER_OPEN_BOOK', bookId: sim.activeBookId || 'bk_atomic' });
      } else {
        store.dispatchFirmware({ type: 'READER_BACK_SHELF' });
      }
    };

    const navItemCls = (active: boolean) =>
      `w-full flex items-center gap-2 px-2.5 py-2 rounded-lg text-[11px] font-medium transition-colors text-left ${
        active
          ? 'bg-slate-900 text-white shadow-xs'
          : 'bg-white border border-slate-200 text-slate-700 hover:border-slate-400 hover:bg-slate-50'
      }`;

    return (
      <aside
        data-testid="firmware-screen-navigator"
        className="w-[264px] bg-white border-r border-slate-200 flex flex-col shrink-0 select-none"
      >
        <div className="px-3.5 py-3 border-b border-slate-200 bg-slate-50/80">
          <div className="text-xs font-bold text-slate-900">實機畫面快速導覽</div>
          <p className="text-[10px] text-slate-500 mt-0.5 leading-relaxed">
            一鍵直達 v2 四系統所有畫面，亦可直接點擊螢幕與右側實體三鍵互動。
          </p>
        </div>

        <div className="flex-1 overflow-y-auto p-3 space-y-3.5">
          {/* ota_0 */}
          <section>
            <div className="text-[10px] font-bold text-slate-400 uppercase tracking-wider mb-1.5">
              ota_0 · BLE 省電看板
            </div>
            <div className="space-y-1">
              <button type="button" data-testid="nav-ota0-clock" onClick={() => jumpOta0Main(0, 0)} className={navItemCls(isOta0Clock)}>
                <Clock size={13} className="shrink-0" />
                <span className="truncate">時鐘氣象與星象弧</span>
              </button>
              <button type="button" data-testid="nav-ota0-memo" onClick={() => jumpOta0Main(0, 1)} className={navItemCls(isOta0Memo)}>
                <StickyNote size={13} className="shrink-0" />
                <span className="truncate">語音備忘錄與今日行程</span>
              </button>
              <div className="grid grid-cols-3 gap-1">
                {[1, 2, 3].map((p) => (
                  <button
                    key={p}
                    type="button"
                    data-testid={`nav-ota0-stock-${p}`}
                    onClick={() => jumpOta0Main(p)}
                    className={`flex items-center justify-center gap-1 py-1.5 rounded-lg text-[10px] font-bold transition-colors ${
                      isOta0Stock(p)
                        ? 'bg-slate-900 text-white'
                        : 'bg-white border border-slate-200 text-slate-700 hover:border-slate-400'
                    }`}
                  >
                    <TrendingUp size={11} />
                    <span>股市 P{p}</span>
                  </button>
                ))}
              </div>
              <button
                type="button"
                data-testid="nav-ota0-settings"
                onClick={() => {
                  if (sim.sleeping) store.dispatchFirmware({ type: 'WAKE_FROM_SLEEP' });
                  if (sim.slot !== 'ota_0') store.dispatchFirmware({ type: 'BOOT_SLOT', slot: 'ota_0', instant: true });
                  store.dispatchFirmware({ type: 'MENU_OPEN_SETTINGS' });
                }}
                className={navItemCls(isOta0Settings)}
              >
                <Settings size={13} className="shrink-0" />
                <span className="truncate">本機快速設定 (雙頁)</span>
              </button>
              <button
                type="button"
                data-testid="nav-ota0-web"
                onClick={() => {
                  if (sim.sleeping) store.dispatchFirmware({ type: 'WAKE_FROM_SLEEP' });
                  if (sim.slot !== 'ota_0') store.dispatchFirmware({ type: 'BOOT_SLOT', slot: 'ota_0', instant: true });
                  store.dispatchFirmware({ type: 'MENU_OPEN_WEB_STUDIO' });
                }}
                className={navItemCls(isOta0Web)}
              >
                <Wifi size={13} className="shrink-0" />
                <span className="truncate">網頁配網熱點 (QR)</span>
              </button>
            </div>
          </section>

          {/* ota_1 */}
          <section>
            <div className="text-[10px] font-bold text-slate-400 uppercase tracking-wider mb-1.5">
              ota_1 · AI 語音與 HA 家電
            </div>
            <div className="space-y-1">
              <button type="button" data-testid="nav-ota1-ha" onClick={() => jumpOta1(1)} className={navItemCls(isOta1Page(1))}>
                <Home size={13} className="shrink-0" />
                <span className="truncate">HA 智慧家電 (6 設備 + 細調)</span>
              </button>
              <button type="button" data-testid="nav-ota1-voice" onClick={() => jumpOta1(0)} className={navItemCls(isOta1Page(0))}>
                <Mic size={13} className="shrink-0" />
                <span className="truncate">AI 語音對話 (Fast-PTT)</span>
              </button>
              <button type="button" data-testid="nav-ota1-status" onClick={() => jumpOta1(2)} className={navItemCls(isOta1Page(2))}>
                <Cpu size={13} className="shrink-0" />
                <span className="truncate">系統與硬體狀態</span>
              </button>
            </div>
          </section>

          {/* ota_2 & ota_3 */}
          <section>
            <div className="text-[10px] font-bold text-slate-400 uppercase tracking-wider mb-1.5">
              ota_2 閱讀器 / ota_0 副屏
            </div>
            <div className="space-y-1">
              <button type="button" data-testid="nav-ota2-shelf" onClick={() => jumpOta2(false)} className={navItemCls(isOta2Shelf)}>
                <BookOpen size={13} className="shrink-0" />
                <span className="truncate">CrossPoint 電子書櫃</span>
              </button>
              <button type="button" data-testid="nav-ota2-reader" onClick={() => jumpOta2(true)} className={navItemCls(isOta2Reader)}>
                <FileText size={13} className="shrink-0" />
                <span className="truncate">滿版閱讀與語音筆記</span>
              </button>
              <button
                type="button"
                data-testid="nav-ota3-usb"
                onClick={() => {
                  if (sim.sleeping) store.dispatchFirmware({ type: 'WAKE_FROM_SLEEP' });
                  if (sim.menuOpen) store.dispatchFirmware({ type: 'TOGGLE_MENU', open: false });
                  store.dispatchFirmware({ type: 'OTA0_OPEN_USB_DISPLAY' });
                }}
                className={navItemCls(isOta0Usb)}
              >
                <Monitor size={13} className="shrink-0" />
                <span className="truncate">USB Serial 921600 副屏</span>
              </button>
            </div>
          </section>

          {/* Global overlays */}
          <section>
            <div className="text-[10px] font-bold text-slate-400 uppercase tracking-wider mb-1.5">
              全域系統疊層
            </div>
            <div className="grid grid-cols-2 gap-1.5">
              <button
                type="button"
                data-testid="nav-global-menu"
                onClick={() => store.dispatchFirmware({ type: 'TOGGLE_MENU', open: !sim.menuOpen })}
                className={`flex items-center justify-center gap-1 py-2 rounded-lg text-[11px] font-bold transition-colors ${
                  sim.menuOpen
                    ? 'bg-slate-900 text-white'
                    : 'bg-white border border-slate-200 text-slate-700 hover:border-slate-400'
                }`}
              >
                <Menu size={12} />
                <span>浮動選單</span>
              </button>
              <button
                type="button"
                data-testid="nav-global-sleep"
                onClick={() =>
                  sim.sleeping
                    ? store.dispatchFirmware({ type: 'WAKE_FROM_SLEEP' })
                    : store.dispatchFirmware({ type: 'ENTER_SLEEP' })
                }
                className={`flex items-center justify-center gap-1 py-2 rounded-lg text-[11px] font-bold transition-colors ${
                  sim.sleeping
                    ? 'bg-blue-600 text-white'
                    : 'bg-white border border-slate-200 text-slate-700 hover:border-slate-400'
                }`}
              >
                <Moon size={12} />
                <span>{sim.sleeping ? '喚醒螢幕' : '萬年曆休眠'}</span>
              </button>
            </div>
          </section>

          {/* Keyboard cheat sheet */}
          <div className="rounded-lg bg-slate-50 border border-slate-200 p-2.5 text-[10px] text-slate-600 space-y-1">
            <div className="font-bold text-slate-800">鍵盤操作實體鍵</div>
            <div className="flex justify-between"><span>上下翻頁 / 選單移動</span><kbd className="font-mono font-bold text-slate-800">↑ / ↓</kbd></div>
            <div className="flex justify-between"><span>OK 確認鍵</span><kbd className="font-mono font-bold text-slate-800">Enter</kbd></div>
            <div className="flex justify-between"><span>開啟 / 關閉 ••• 選單</span><kbd className="font-mono font-bold text-slate-800">M</kbd></div>
          </div>
        </div>
      </aside>
    );
  }

  const shapeItems = BASIC_PALETTE.filter((i) => i.section === 'shapes');
  const textItems = BASIC_PALETTE.filter((i) => i.section === 'text_media');
  const controlItems = BASIC_PALETTE.filter((i) => i.section === 'controls');

  const iconGroups: { key: 'system' | 'home' | 'weather' | 'read_note'; title: string }[] = [
    { key: 'system', title: ZH_TW.sidebar.iconCatSystem },
    { key: 'home', title: ZH_TW.sidebar.iconCatHome },
    { key: 'weather', title: ZH_TW.sidebar.iconCatWeather },
    { key: 'read_note', title: ZH_TW.sidebar.iconCatReadNote },
  ];

  const sortedLayers = [...store.activePage.widgets].sort((a, b) => b.z - a.z);

  const handleUploadImage = (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (file) {
      store.addImageFromFile(file);
    }
    e.target.value = '';
  };

  const handleDragStartPayload = (e: React.DragEvent, payload: Record<string, string>) => {
    e.dataTransfer.setData('application/stickyui-drop', JSON.stringify(payload));
    e.dataTransfer.effectAllowed = 'copy';
  };

  const handleIconClick = (icon: EInkIconName) => {
    store.addIconWidget(icon);
  };

  return (
    <aside className="w-[264px] bg-white border-r border-slate-200 flex flex-col shrink-0 select-none">
      {/* 4 Clean Tabs: 基礎 / 圖示 / 情境 / 圖層 */}
      <div className="grid grid-cols-4 border-b border-slate-200 bg-slate-50/70 p-1 gap-1">
        {(
          [
            { id: 'basic', label: ZH_TW.sidebar.tabBasic, icon: <Square size={12} /> },
            { id: 'icons', label: ZH_TW.sidebar.tabIcons, icon: <Sparkles size={12} /> },
            { id: 'kits', label: ZH_TW.sidebar.tabKits, icon: <LayoutGrid size={12} /> },
            { id: 'layers', label: ZH_TW.sidebar.tabLayers, icon: <Layers size={12} /> },
          ] as { id: SidebarTab; label: string; icon: React.ReactNode }[]
        ).map((item) => (
          <button
            key={item.id}
            type="button"
            data-testid={`sidebar-tab-${item.id}`}
            onClick={() => setTab(item.id)}
            className={`h-8 text-[11px] font-bold rounded flex items-center justify-center gap-1 transition-colors ${
              tab === item.id
                ? 'bg-white text-slate-900 shadow-xs border border-slate-200'
                : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            {item.icon}
            <span>{item.label}</span>
          </button>
        ))}
      </div>

      {/* Tab Body */}
      <div className="flex-1 overflow-y-auto studio-scroll p-2.5 space-y-4">
        {tab === 'basic' && (
          <>
            {/* Quick Upload Custom Image -> Auto E-Ink Convert */}
            <div className="bg-slate-50 border border-slate-200 rounded-lg p-2.5 space-y-2">
              <button
                type="button"
                data-testid="sidebar-upload-image-btn"
                onClick={() => imgInputRef.current?.click()}
                className="w-full h-9 rounded-md bg-slate-900 hover:bg-slate-800 text-white text-xs font-bold flex items-center justify-center gap-1.5"
              >
                <ImagePlus size={14} />
                <span>匯入圖片轉黑白 / 灰階</span>
              </button>
              <p className="text-[10px] text-slate-500 leading-relaxed">
                支援 PNG / JPG / SVG，放上畫布後可即時微調黑白門檻、對比與點陣演算法。
              </p>
              <input
                ref={imgInputRef}
                type="file"
                accept="image/png,image/jpeg,image/webp,image/svg+xml"
                onChange={handleUploadImage}
                className="hidden"
              />
            </div>

            {/* Shapes */}
            <section>
              <h3 className="text-[11px] font-extrabold text-slate-500 uppercase tracking-wider mb-1.5">
                {ZH_TW.sidebar.sectionShapes}
              </h3>
              <div className="grid grid-cols-1 gap-1.5">
                {shapeItems.map((item) => (
                  <button
                    key={item.id}
                    type="button"
                    draggable
                    onDragStart={(e) =>
                      handleDragStartPayload(e, { kind: 'basic', paletteId: item.id })
                    }
                    onClick={() => store.addBasicWidget(item.id)}
                    className="h-9 px-2.5 rounded-md border border-slate-200 bg-white hover:border-blue-400 hover:bg-blue-50/40 text-left flex items-center gap-2 text-xs font-bold text-slate-800 transition-colors"
                  >
                    {paletteIcon(item.type)}
                    <span className="truncate">{item.label}</span>
                  </button>
                ))}
              </div>
            </section>

            {/* Text & Media */}
            <section>
              <h3 className="text-[11px] font-extrabold text-slate-500 uppercase tracking-wider mb-1.5">
                {ZH_TW.sidebar.sectionTextMedia}
              </h3>
              <div className="grid grid-cols-1 gap-1.5">
                {textItems.map((item) => (
                  <button
                    key={item.id}
                    type="button"
                    draggable
                    onDragStart={(e) =>
                      handleDragStartPayload(e, { kind: 'basic', paletteId: item.id })
                    }
                    onClick={() => store.addBasicWidget(item.id)}
                    className="h-9 px-2.5 rounded-md border border-slate-200 bg-white hover:border-blue-400 hover:bg-blue-50/40 text-left flex items-center gap-2 text-xs font-bold text-slate-800 transition-colors"
                  >
                    {paletteIcon(item.type)}
                    <span className="truncate">{item.label}</span>
                  </button>
                ))}
              </div>
            </section>

            {/* Interactive & Data Atoms */}
            <section>
              <h3 className="text-[11px] font-extrabold text-slate-500 uppercase tracking-wider mb-1.5">
                {ZH_TW.sidebar.sectionControls}
              </h3>
              <div className="grid grid-cols-2 gap-1.5">
                {controlItems.map((item) => (
                  <button
                    key={item.id}
                    type="button"
                    draggable
                    onDragStart={(e) =>
                      handleDragStartPayload(e, { kind: 'basic', paletteId: item.id })
                    }
                    onClick={() => store.addBasicWidget(item.id)}
                    className="h-10 px-2 rounded-md border border-slate-200 bg-white hover:border-blue-400 hover:bg-blue-50/40 text-left flex items-center gap-1.5 text-[11px] font-bold text-slate-800 transition-colors"
                  >
                    {paletteIcon(item.type)}
                    <span className="truncate">{item.label}</span>
                  </button>
                ))}
              </div>
            </section>
          </>
        )}

        {/* Standalone Visual Icon Grid — every icon is completely separate! */}
        {tab === 'icons' && (
          <div className="space-y-4">
            <p className="text-[11px] text-slate-500 bg-slate-50 border border-slate-200 rounded-md p-2 leading-relaxed">
              每個圖示皆為獨立元素，可自由點擊或拖曳至畫布任意位置，並可隨意調整大小、色階與群組。
            </p>
            {iconGroups.map((grp) => {
              const list = ICON_CATALOG.filter((ic) => ic.category === grp.key);
              return (
                <section key={grp.key}>
                  <h3 className="text-[11px] font-extrabold text-slate-500 uppercase tracking-wider mb-1.5">
                    {grp.title}
                  </h3>
                  <div className="grid grid-cols-3 gap-1.5">
                    {list.map((ic) => (
                      <button
                        key={ic.icon}
                        type="button"
                        data-testid={`icon-tile-${ic.icon}`}
                        draggable
                        onDragStart={(e) =>
                          handleDragStartPayload(e, { kind: 'icon', icon: ic.icon })
                        }
                        onClick={() => handleIconClick(ic.icon)}
                        title={`加入「${ic.label}」獨立圖示`}
                        className="p-2 rounded-md border border-slate-200 bg-white hover:border-blue-500 hover:bg-blue-50/40 flex flex-col items-center justify-center gap-1 transition-colors"
                      >
                        {renderEInkIcon(ic.icon, 20, EPD_PALETTE.G3, 2)}
                        <span className="text-[10px] font-bold text-slate-700 truncate w-full text-center">
                          {ic.label}
                        </span>
                      </button>
                    ))}
                  </div>
                </section>
              );
            })}
          </div>
        )}

        {/* Decomposable Scene Kits */}
        {tab === 'kits' && (
          <div className="space-y-2.5">
            <p className="text-[11px] text-blue-900 bg-blue-50/80 border border-blue-200 rounded-md p-2 leading-relaxed">
              {ZH_TW.sidebar.kitHint}
            </p>
            {SCENE_KITS.map((kit) => (
              <button
                key={kit.id}
                type="button"
                data-testid={`kit-card-${kit.id}`}
                draggable
                onDragStart={(e) =>
                  handleDragStartPayload(e, { kind: 'kit', kitId: kit.id })
                }
                onClick={() => store.addSceneKit(kit.id)}
                className="w-full p-2.5 rounded-lg border border-slate-200 bg-white hover:border-blue-500 hover:bg-blue-50/30 text-left transition-colors space-y-1"
              >
                <div className="flex items-center justify-between gap-2">
                  <span className="text-xs font-extrabold text-slate-900">{kit.label}</span>
                  <span className="text-[10px] font-bold px-1.5 py-0.5 rounded bg-slate-100 text-slate-600">
                    {kit.category}
                  </span>
                </div>
                <p className="text-[11px] text-slate-500 leading-snug">{kit.desc}</p>
                <div className="text-[10px] font-mono-tabular text-slate-400">
                  {kit.width} × {kit.height} px
                </div>
              </button>
            ))}
          </div>
        )}

        {/* My Custom Prefabs + Layers */}
        {tab === 'layers' && (
          <div className="space-y-4">
            {/* My Custom Prefabs */}
            <section>
              <div className="flex items-center justify-between mb-1.5">
                <h3 className="text-[11px] font-extrabold text-slate-500 uppercase tracking-wider flex items-center gap-1">
                  <Package size={12} />
                  <span>{ZH_TW.sidebar.sectionCustom}</span>
                </h3>
                <span className="text-[10px] font-mono-tabular text-slate-400">
                  {store.project.prefabs.length}
                </span>
              </div>
              {store.project.prefabs.length === 0 ? (
                <div className="text-[11px] text-slate-500 bg-slate-50 border border-dashed border-slate-200 rounded-md p-2.5 leading-relaxed">
                  {ZH_TW.sidebar.noPrefabs}
                </div>
              ) : (
                <div className="space-y-1.5">
                  {store.project.prefabs.map((pf) => (
                    <div
                      key={pf.id}
                      draggable
                      onDragStart={(e) =>
                        handleDragStartPayload(e, { kind: 'prefab', prefabId: pf.id })
                      }
                      className="p-2 rounded-md border border-slate-200 bg-slate-50/80 hover:border-blue-400 flex items-center justify-between gap-2"
                    >
                      <button
                        type="button"
                        onClick={() => store.instantiatePrefab(pf.id)}
                        className="flex-1 text-left min-w-0"
                      >
                        <div className="text-xs font-bold text-slate-900 truncate">{pf.name}</div>
                        <div className="text-[10px] font-mono-tabular text-slate-500">
                          {pf.widgets.length} 零件 · {pf.width}×{pf.height}
                        </div>
                      </button>
                      <button
                        type="button"
                        title="刪除此自訂元件"
                        onClick={() => store.deletePrefab(pf.id)}
                        className="p-1 text-slate-400 hover:text-red-600 rounded"
                      >
                        <Trash2 size={13} />
                      </button>
                    </div>
                  ))}
                </div>
              )}
            </section>

            {/* Z-index Layers List */}
            <section>
              <div className="flex items-center justify-between mb-1.5">
                <h3 className="text-[11px] font-extrabold text-slate-500 uppercase tracking-wider">
                  頁面圖層清單
                </h3>
                <span className="text-[10px] font-mono-tabular text-slate-400">
                  {sortedLayers.length}
                </span>
              </div>
              {sortedLayers.length === 0 ? (
                <div className="text-xs text-slate-400 text-center py-6">
                  {ZH_TW.sidebar.layersEmpty}
                </div>
              ) : (
                <div className="space-y-1">
                  {sortedLayers.map((w) => {
                    const isSelected = store.selectedIds.includes(w.id);
                    return (
                      <div
                        key={w.id}
                        onClick={(e) => {
                          if (e.shiftKey) {
                            store.setSelectedIds((prev) =>
                              prev.includes(w.id)
                                ? prev.filter((id) => id !== w.id)
                                : [...prev, w.id]
                            );
                          } else {
                            store.setSelectedIds([w.id]);
                          }
                        }}
                        className={`px-2 py-1.5 rounded-md border flex items-center gap-1.5 cursor-pointer transition-colors ${
                          isSelected
                            ? 'bg-blue-50 border-blue-400 text-blue-950'
                            : 'bg-white border-slate-200 hover:bg-slate-50 text-slate-800'
                        }`}
                      >
                        <div className="flex-1 min-w-0">
                          <div className="text-[11px] font-bold truncate flex items-center gap-1">
                            {w.groupId && (
                              <span className="px-1 py-0.2 bg-slate-200 text-slate-700 rounded text-[9px] shrink-0">
                                群
                              </span>
                            )}
                            <span className="truncate">{w.name}</span>
                          </div>
                          <div className="text-[10px] font-mono-tabular text-slate-400 truncate">
                            {w.type} · {w.x},{w.y}
                          </div>
                        </div>

                        <div
                          className="flex items-center gap-0.5 shrink-0"
                          onClick={(e) => e.stopPropagation()}
                        >
                          <button
                            type="button"
                            title={ZH_TW.sidebar.layerUp}
                            onClick={() => store.reorderLayer(w.id, 'up')}
                            className="p-0.5 rounded hover:bg-slate-200 text-slate-500"
                          >
                            <ArrowUp size={11} />
                          </button>
                          <button
                            type="button"
                            title={ZH_TW.sidebar.layerDown}
                            onClick={() => store.reorderLayer(w.id, 'down')}
                            className="p-0.5 rounded hover:bg-slate-200 text-slate-500"
                          >
                            <ArrowDown size={11} />
                          </button>
                          <button
                            type="button"
                            title={w.hidden ? ZH_TW.sidebar.layerShow : ZH_TW.sidebar.layerHide}
                            onClick={() =>
                              store.updateWidget(w.id, (cur) => ({ ...cur, hidden: !cur.hidden }))
                            }
                            className="p-0.5 rounded hover:bg-slate-200 text-slate-500"
                          >
                            {w.hidden ? <EyeOff size={11} /> : <Eye size={11} />}
                          </button>
                          <button
                            type="button"
                            title={w.locked ? ZH_TW.sidebar.layerUnlock : ZH_TW.sidebar.layerLock}
                            onClick={() =>
                              store.updateWidget(w.id, (cur) => ({ ...cur, locked: !cur.locked }))
                            }
                            className="p-0.5 rounded hover:bg-slate-200 text-slate-500"
                          >
                            {w.locked ? <Lock size={11} /> : <Unlock size={11} />}
                          </button>
                        </div>
                      </div>
                    );
                  })}
                </div>
              )}
            </section>
          </div>
        )}
      </div>
    </aside>
  );
};
