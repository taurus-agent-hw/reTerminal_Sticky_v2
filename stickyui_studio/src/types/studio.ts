export type Partition = 'ota_0' | 'ota_1' | 'ota_2' | 'ota_3' | 'global';

export type Orientation = 'portrait' | 'landscape';

export type DisplayMode = '1bit_dither' | '4g_grayscale';

export type DitherPattern = 'bayer_12_5' | 'bayer_25' | 'floyd_steinberg';

export type GrayTone = 'G0' | 'G1' | 'G2' | 'G3';

export type BackgroundTone = GrayTone | 'dither_12_5' | 'dither_25' | 'transparent';

export type StudioMode = 'edit' | 'preview';

export type DrawingTool = 'select' | 'rect' | 'ellipse' | 'line' | 'text';

export type ZoomPreset = 'fit' | 'physical_1_1' | 'native_100' | 'custom';

export type GridSnap = 0 | 4 | 8;

export type ExportTarget =
  | 'json_ir'
  | 'esp_idf'
  | 'esphome'
  | 'lvgl'
  | 'adafruit_gfx'
  | 'agent_bundle';

/**
 * 100% Atomic Primitive Widget Types.
 * Domain cards (Smart Device, Stock, Weather, Note, Bookshelf, Menu) are composed from these
 * atomic primitives inside editable/ungroupable Groups rather than rigid black-box components.
 */
export type WidgetType =
  | 'rect'
  | 'ellipse'
  | 'line'
  | 'text'
  | 'hero_number'
  | 'button'
  | 'pill_badge'
  | 'progress_bar'
  | 'toggle_switch'
  | 'icon'
  | 'image'
  | 'sparkline'
  | 'calendar_grid'
  | 'reader_text';

export type EInkIconName =
  | 'battery'
  | 'wifi'
  | 'usb'
  | 'settings'
  | 'pin'
  | 'power'
  | 'radio'
  | 'more_horizontal'
  | 'lightbulb'
  | 'fan'
  | 'thermometer'
  | 'droplets'
  | 'speaker'
  | 'mic'
  | 'sliders'
  | 'sun'
  | 'cloud'
  | 'cloud_rain'
  | 'moon'
  | 'clock'
  | 'book'
  | 'note'
  | 'folder'
  | 'check_square'
  | 'sparkles'
  | 'chevron_right'
  | 'sky_arch'
  | 'nordic_house'
  | 'pine_tree'
  | 'battery_minimal'
  | 'hamburger'
  | 'qr_ap'
  | 'umbrella'
  | 'refresh_cw';

export interface WidgetStyle {
  bg: BackgroundTone;
  fg: GrayTone;
  border_color: GrayTone | 'transparent';
  border_width: number;
  border_dashed?: boolean;
  radius: number;
  font_size: number;
  font_weight: 400 | 500 | 600 | 700 | 800 | 900;
  font_mono?: boolean;
  text_align?: 'left' | 'center' | 'right';
  shadow_hard?: boolean;
  stroke_width?: number;
}

export interface WidgetRefresh {
  partial_enabled: boolean;
  byte_aligned_8px: boolean;
}

export interface ImageBindingData {
  src: string;
  threshold: number;
  contrast: number;
  invert: boolean;
  ditherMode: 'auto' | 'threshold' | 'bayer' | 'floyd';
  naturalWidth: number;
  naturalHeight: number;
}

export interface SparklineData {
  points: number[];
  strokeWidth: number;
  showArea?: boolean;
}

export interface CalendarData {
  year: number;
  month: number;
  today: number;
  highlightWeekend: boolean;
}

export interface ReaderTextData {
  verticalMode: boolean;
  lineHeight: number;
}

export interface WidgetBinding {
  entity_id: string;
  label: string;
  touch_action?: string;
  interactive?: boolean;
  icon?: EInkIconName;
  progress?: number;
  checked?: boolean;
  image?: ImageBindingData;
  sparkline?: SparklineData;
  calendar?: CalendarData;
  readerText?: ReaderTextData;
}

export interface Widget {
  id: string;
  type: WidgetType;
  name: string;
  x: number;
  y: number;
  w: number;
  h: number;
  z: number;
  hidden?: boolean;
  locked?: boolean;
  groupId?: string;
  groupName?: string;
  style: WidgetStyle;
  refresh: WidgetRefresh;
  binding: WidgetBinding;
}

export interface Page {
  id: string;
  name: string;
  partition: Partition;
  orientation: Orientation;
  width: number;
  height: number;
  display_mode: DisplayMode;
  dither_pattern: DitherPattern;
  auto_full_refresh_threshold: number;
  widgets: Widget[];
}

export interface CustomPrefab {
  id: string;
  name: string;
  category?: string;
  width: number;
  height: number;
  createdAt: string;
  widgets: Omit<Widget, 'id' | 'z'>[];
}

/**
 * Right edge physical buttons from Top to Bottom:
 * 1. OK (top gray button)
 * 2. UP (middle white button)
 * 3. DOWN (bottom white button)
 */
export type PhysicalKeyTrigger = 'KEY_OK' | 'KEY_UP' | 'KEY_DOWN';

export type MacroTrigger =
  | { kind: 'widget_tap'; pageId: string; widgetId: string; label: string }
  | { kind: 'physical_key'; pageId: string; key: PhysicalKeyTrigger; label: string };

export interface MacroStepPatch {
  widgetId: string;
  label?: string;
  checked?: boolean;
  progress?: number;
  bg?: BackgroundTone;
  fg?: GrayTone;
  border_width?: number;
}

export interface MacroStep {
  id: string;
  delayMs: number;
  description: string;
  refreshType: 'partial_1bit' | 'full_4g';
  buzzerBeep: boolean;
  patches: MacroStepPatch[];
}

export interface InteractionMacro {
  id: string;
  name: string;
  trigger: MacroTrigger;
  steps: MacroStep[];
}

export interface DeviceSpec {
  model: 'reTerminal_Sticky';
  ppi: 235;
  touch_y_flip_portrait: boolean;
}

export interface ProjectIR {
  schema_version: '2.0';
  project_name: string;
  copyright: string;
  device: DeviceSpec;
  pages: Page[];
  prefabs: CustomPrefab[];
  macros: InteractionMacro[];
}

export type LintIssueCode =
  | 'small_font'
  | 'small_touch_target'
  | 'low_contrast'
  | 'unaligned_partial'
  | 'mode_4g_partial_conflict';

export type LintSeverity = 'warning' | 'error';

export interface LintIssue {
  id: string;
  code: LintIssueCode;
  severity: LintSeverity;
  widgetId: string;
  widgetName: string;
  message: string;
  fixable?: boolean;
  fixLabel?: string;
}

export interface SmartGuide {
  axis: 'x' | 'y';
  position: number;
  start: number;
  end: number;
}

export const EPD_PALETTE: Record<GrayTone, string> = {
  G0: '#eceeed',
  G1: '#cfd4d1',
  G2: '#666c68',
  G3: '#161817',
};

export const HARDWARE_SPEC = {
  PORTRAIT_W: 480,
  PORTRAIT_H: 800,
  LANDSCAPE_W: 800,
  LANDSCAPE_H: 480,
  PPI: 235,
  PX_PER_MM: 9.25,
  SCREEN_MM_W: 51.88,
  SCREEN_MM_H: 86.47,
  BODY_MM_W: 65.5,
  BODY_MM_H: 106.0,
  THUMB_MM: 9,
  THUMB_PX: 83,
  MIN_FONT_PX: 18,
  MIN_TOUCH_PX: 76,
  PARTIAL_ALIGN_PX: 8,
  COPYRIGHT: 'Taurus x LHW',
} as const;
