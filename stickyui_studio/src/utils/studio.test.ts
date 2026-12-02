import assert from 'node:assert/strict';
import test from 'node:test';
import { BASIC_PALETTE, createDefaultProject, ICON_CATALOG, SCENE_KITS } from '../data/templates';
import { EPD_PALETTE, HARDWARE_SPEC, Page, Widget } from '../types/studio';
import {
  exportAdafruitGfx,
  exportAgentPrompt,
  exportEspHomeYaml,
  exportEspIdfHeader,
  exportLayoutJson,
  exportLvglC,
} from './exporters';
import {
  alignTo8Px,
  alignWidgets,
  computeGt911TouchRect,
  pxToMm,
  transformPageOrientation,
} from './geometry';
import {
  computeAstro,
  createInitialFirmwareState,
  firmwareReducer,
  formatLunarEn,
  formatLunarZh,
  gregorianToLunar,
  TAIWAN_HOLIDAYS_2026,
} from './firmwareCore';
import { applyEInkQuantization } from './imageProcessor';
import { applyLintFix, lintPage } from './linter';

test('default v3 project has 13 Quad-Boot atomic pages, Taurus x LHW copyright, and zero monolithic widgets', () => {
  const project = createDefaultProject();
  assert.equal(project.schema_version, '2.0');
  assert.equal(project.copyright, 'Taurus x LHW');
  assert.equal(project.pages.length, 13);

  const partitions = new Set(project.pages.map((p) => p.partition));
  assert.ok(partitions.has('ota_0'));
  assert.ok(partitions.has('ota_1'));
  assert.ok(partitions.has('ota_2'));
  assert.ok(partitions.has('ota_3'));
  assert.ok(partitions.has('global'));

  // Page 1 clock/weather has no buttons at bottom
  const clockPage = project.pages[0];
  assert.equal(clockPage.id, 'p_clock_weather');
  assert.equal(clockPage.widgets.some((w) => w.type === 'button'), false);

  // Page 6 Smart Home cards are decomposed atomic groups
  const haPage = project.pages.find((p) => p.id === 'p_ha_control')!;
  const lampGroup = haPage.widgets.filter((w) => w.groupId === 'grp_p6_lamp');
  assert.ok(lampGroup.length >= 8);
  assert.ok(lampGroup.some((w) => w.type === 'toggle_switch'));
  assert.ok(lampGroup.some((w) => w.type === 'icon'));
  assert.ok(lampGroup.some((w) => w.type === 'text'));

  // Page 11 Quick Launcher matches hardware photo tiles
  const quickPage = project.pages.find((p) => p.id === 'p_quick_launcher')!;
  assert.ok(quickPage.widgets.some((w) => w.binding.label === 'Settings'));
  assert.ok(quickPage.widgets.some((w) => w.binding.label === 'Clock'));
  assert.ok(quickPage.widgets.some((w) => w.binding.label === 'Note'));
});

test('standalone icon catalog & decomposable scene kits are properly separated', () => {
  assert.ok(BASIC_PALETTE.length >= 10);
  assert.equal(ICON_CATALOG.length, 26);
  const cats = new Set(ICON_CATALOG.map((i) => i.category));
  assert.deepEqual([...cats].sort(), ['home', 'read_note', 'system', 'weather']);

  assert.ok(SCENE_KITS.length >= 8);
  for (const kit of SCENE_KITS) {
    const parts = kit.build(16, 16, 'test_kit');
    assert.ok(parts.length >= 3, `${kit.id} should contain >=3 atomic primitives`);
    assert.ok(parts.every((p) => Boolean(p.groupId)), `${kit.id} parts should share groupId`);
  }
});

test('hardware geometry & orientation transform keep widgets inside bounds', () => {
  assert.equal(pxToMm(83), 9);
  assert.equal(alignTo8Px(13), 16);
  const flipped = computeGt911TouchRect({ x: 16, y: 100, w: 120, h: 80 }, 'portrait', true);
  assert.equal(flipped.yMin, 620);
  assert.equal(flipped.yMax, 700);

  const project = createDefaultProject();
  const portrait = project.pages[0];
  const landscape = transformPageOrientation(portrait, 'landscape');
  assert.equal(landscape.width, HARDWARE_SPEC.LANDSCAPE_W);
  assert.equal(landscape.height, HARDWARE_SPEC.LANDSCAPE_H);
  for (const w of landscape.widgets) {
    assert.ok(w.x >= 0 && w.x + w.w <= landscape.width);
    assert.ok(w.y >= 0 && w.y + w.h <= landscape.height);
  }
});

test('applyEInkQuantization outputs pure 1-bit palette or 4G palette and packed bitmap bytes', () => {
  const width = 16;
  const height = 4;
  const data = new Uint8ClampedArray(width * height * 4);
  for (let i = 0; i < width * height; i++) {
    const v = Math.round((i / (width * height - 1)) * 255);
    data[i * 4] = v;
    data[i * 4 + 1] = v;
    data[i * 4 + 2] = v;
    data[i * 4 + 3] = 255;
  }

  const fakeImg1Bit = { data: new Uint8ClampedArray(data), width, height } as ImageData;
  const packed = applyEInkQuantization(fakeImg1Bit, '1bit_dither', 'bayer_12_5', {
    threshold: 128,
    contrast: 0,
    invert: false,
    ditherMode: 'bayer',
  });
  assert.equal(packed.length, Math.ceil(width / 8) * height);

  const g0R = parseInt(EPD_PALETTE.G0.slice(1, 3), 16);
  const g3R = parseInt(EPD_PALETTE.G3.slice(1, 3), 16);
  for (let i = 0; i < width * height; i++) {
    const r = fakeImg1Bit.data[i * 4];
    assert.ok(r === g0R || r === g3R, `1-bit pixel R=${r} must be G0 or G3`);
  }

  const fakeImg4G = { data: new Uint8ClampedArray(data), width, height } as ImageData;
  applyEInkQuantization(fakeImg4G, '4g_grayscale', 'bayer_12_5');
  const valid4G = new Set([
    parseInt(EPD_PALETTE.G0.slice(1, 3), 16),
    parseInt(EPD_PALETTE.G1.slice(1, 3), 16),
    parseInt(EPD_PALETTE.G2.slice(1, 3), 16),
    parseInt(EPD_PALETTE.G3.slice(1, 3), 16),
  ]);
  for (let i = 0; i < width * height; i++) {
    assert.ok(valid4G.has(fakeImg4G.data[i * 4]));
  }
});

test('UX linter detects small font, small touch target, unaligned partial, and fixes them', () => {
  const badWidget: Widget = {
    id: 'bad_btn',
    type: 'button',
    name: '過小按鈕',
    x: 13,
    y: 20,
    w: 50,
    h: 40,
    z: 1,
    style: {
      bg: 'G1',
      fg: 'G2',
      border_color: 'G3',
      border_width: 1,
      radius: 4,
      font_size: 14,
      font_weight: 600,
    },
    refresh: { partial_enabled: true, byte_aligned_8px: false },
    binding: { entity_id: 'btn.bad', label: '點我', interactive: true },
  };
  let page: Page = {
    id: 'p_lint',
    name: '健檢頁',
    partition: 'ota_1',
    orientation: 'portrait',
    width: 480,
    height: 800,
    display_mode: '4g_grayscale',
    dither_pattern: 'bayer_12_5',
    auto_full_refresh_threshold: 5,
    widgets: [badWidget],
  };

  const issues = lintPage(page);
  const codes = new Set(issues.map((i) => i.code));
  assert.ok(codes.has('small_font'));
  assert.ok(codes.has('small_touch_target'));
  assert.ok(codes.has('low_contrast'));
  assert.ok(codes.has('unaligned_partial'));
  assert.ok(codes.has('mode_4g_partial_conflict'));

  let fixed: Widget = badWidget;
  for (const issue of issues) {
    fixed = applyLintFix(fixed, issue);
  }
  assert.ok(fixed.style.font_size >= 18);
  assert.ok(fixed.w >= 76 && fixed.h >= 76);
  assert.equal(fixed.style.fg, 'G3');
  assert.equal(fixed.x % 8, 0);
  assert.equal(fixed.refresh.partial_enabled, false);
});

test('alignment & all 6 multi-framework exporters generate valid v2 output with copyright', () => {
  const project = createDefaultProject();
  const page = project.pages[0];
  const sampleIds = page.widgets.slice(0, 2).map((w) => w.id);
  const aligned = alignWidgets(page.widgets, sampleIds, 'left', page.width, page.height);
  const minX = Math.min(...page.widgets.slice(0, 2).map((w) => w.x));
  assert.equal(aligned[0].x, minX);
  assert.equal(aligned[1].x, minX);

  const json = exportLayoutJson(project, ['p_clock_weather']);
  assert.ok(json.includes('"schema_version": "2.0"'));
  assert.ok(json.includes('Taurus x LHW'));

  const espIdf = exportEspIdfHeader(project, ['p_clock_weather']);
  assert.ok(espIdf.includes('Taurus x LHW'));
  assert.ok(espIdf.includes('P_CLOCK_WEATHER_WIDGETS'));

  const esphome = exportEspHomeYaml(project, ['p_ha_control'], { gt911YFlip: true });
  assert.ok(esphome.includes('GT911'));
  assert.ok(esphome.includes('KEY_OK'));

  const lvgl = exportLvglC(project, ['p_quick_launcher']);
  assert.ok(lvgl.includes('lv_obj_set_pos'));

  const gfx = exportAdafruitGfx(project, ['p_quick_launcher']);
  assert.ok(gfx.includes('GxEPD2'));

  const agent = exportAgentPrompt(project, ['p_clock_weather']);
  assert.ok(agent.includes('KEY_OK'));
  assert.ok(agent.includes('Taurus x LHW'));
});

test('sticky_lunar & sticky_astro 1:1 ports compute exact 2026 lunar dates, holidays, and Taipei sunrise/sunset', () => {
  // 2026-02-17 is Lunar New Year (正月初一)
  const cny = gregorianToLunar(2026, 2, 17);
  assert.equal(cny.valid, true);
  assert.equal(cny.month, 1);
  assert.equal(cny.day, 1);
  assert.equal(formatLunarZh(cny), '農曆正月初一');
  assert.equal(formatLunarEn(cny), 'Lunar 1/1');
  assert.equal(TAIWAN_HOLIDAYS_2026['20261010'], '國慶日');

  // Taipei daytime check at 10:25+08:00 vs nighttime at 22:30+08:00
  const dayAstro = computeAstro(new Date('2026-10-10T10:25:00+08:00'));
  assert.equal(dayAstro.valid, true);
  assert.equal(dayAstro.isDay, true);
  assert.ok(dayAstro.sunriseMin > 300 && dayAstro.sunriseMin < 420);
  assert.ok(dayAstro.sunsetMin > 1000 && dayAstro.sunsetMin < 1140);
  assert.ok(dayAstro.arcPos > 0 && dayAstro.arcPos < 1);

  const nightAstro = computeAstro(new Date('2026-10-10T22:30:00+08:00'));
  assert.equal(nightAstro.isDay, false);
});

test('firmwareReducer handles Quad-Boot switching, ••• system menu, OK hold stages, and NVS bilingual toggle', () => {
  let sim = createInitialFirmwareState('ota_0');
  assert.equal(sim.slot, 'ota_0');
  assert.equal(sim.ota0Page, 0);

  // DOWN cycles Clock -> Stock Page 1 -> Stock Page 2 -> Stock Page 3 -> Clock
  sim = firmwareReducer(sim, { type: 'PRESS_KEY', key: 'KEY_DOWN' });
  assert.equal(sim.ota0Page, 1);
  sim = firmwareReducer(sim, { type: 'PRESS_KEY', key: 'KEY_DOWN' });
  assert.equal(sim.ota0Page, 2);

  // Medium-hold OK opens unified ••• System Menu
  sim = firmwareReducer(sim, { type: 'PRESS_KEY', key: 'KEY_OK', hold: 'medium' });
  assert.equal(sim.menuOpen, true);

  // Open Local Settings & toggle Language (globalIdx 0) zh-TW -> en-US
  sim = firmwareReducer(sim, { type: 'MENU_OPEN_SETTINGS' });
  assert.equal(sim.ota0SubView, 'settings');
  sim = firmwareReducer(sim, { type: 'LOCAL_SETTING_TOGGLE', globalIdx: 0 });
  assert.equal(sim.nvs.locale, 'en-US');

  // Switch to ota_1 via menu row 1 -> reboot splash -> complete reboot
  sim = firmwareReducer(sim, { type: 'TOGGLE_MENU', open: true });
  sim = firmwareReducer(sim, { type: 'MENU_SELECT_ROW', idx: 1 });
  assert.equal(sim.rebootTarget, 'ota_1');
  sim = firmwareReducer(sim, { type: 'COMPLETE_REBOOT' });
  assert.equal(sim.slot, 'ota_1');
  assert.equal(sim.rebootTarget, null);
});

test('firmwareReducer handles ota_1 HA Layer 1/2 + Voice commands, ota_2 Reader, ota_3 USB, and Deep Sleep wake', () => {
  let sim = createInitialFirmwareState('ota_1');
  assert.equal(sim.haDevices.length, 6);
  const initialLiving = sim.haDevices[0].on;

  // Toggle Living Light (idx 0)
  sim = firmwareReducer(sim, { type: 'HA_TOGGLE_DEVICE', idx: 0 });
  assert.equal(sim.haDevices[0].on, !initialLiving);

  // v2.6 HA pagination between Page 1 (4 lights) and Page 2 (Fan & Speaker)
  assert.equal(sim.haHomePageIdx, 0);
  sim = firmwareReducer(sim, { type: 'HA_SET_PAGE', page: 1 });
  assert.equal(sim.haHomePageIdx, 1);
  sim = firmwareReducer(sim, { type: 'HA_SET_PAGE', page: 0 });
  assert.equal(sim.haHomePageIdx, 0);

  // Open Dyson Fan Layer 2 Fine Control (idx 4) and raise speed with UP key
  sim = firmwareReducer(sim, { type: 'HA_OPEN_DETAIL', idx: 4 });
  assert.equal(sim.haDetailDevIdx, 4);
  const oldSpeed = sim.haDevices[4].fanSpeed ?? 4;
  sim = firmwareReducer(sim, { type: 'PRESS_KEY', key: 'KEY_UP' });
  assert.equal(sim.haDevices[4].fanSpeed, oldSpeed + 1);

  // Voice command turns off all smart home devices
  sim = firmwareReducer(sim, { type: 'VOICE_SEND_COMMAND', text: '關閉全部家電' });
  assert.equal(sim.haDevices.every((d) => !d.on), true);

  // ota_2 CrossPoint Reader page turn + voice note recording
  sim = firmwareReducer(sim, { type: 'BOOT_SLOT', slot: 'ota_2', instant: true });
  sim = firmwareReducer(sim, { type: 'READER_OPEN_BOOK', bookId: 'book_atomic' });
  assert.equal(sim.ota2View, 'reader');
  sim = firmwareReducer(sim, { type: 'PRESS_KEY', key: 'KEY_DOWN' });
  assert.equal(sim.bookPageIndices.book_atomic, 1);
  sim = firmwareReducer(sim, { type: 'PRESS_KEY', key: 'KEY_OK' });
  assert.equal(sim.readerVoiceNoteRecording, true);

  // ota_3 USB Sub-Display stream toggle
  sim = firmwareReducer(sim, { type: 'BOOT_SLOT', slot: 'ota_3', instant: true });
  sim = firmwareReducer(sim, { type: 'USB_TOGGLE_STREAM' });
  assert.equal(sim.usbStreamingActive, true);

  // Long-press OK enters Deep Sleep; any key wakes back up
  sim = firmwareReducer(sim, { type: 'PRESS_KEY', key: 'KEY_OK', hold: 'long' });
  assert.equal(sim.sleeping, true);
  sim = firmwareReducer(sim, { type: 'PRESS_KEY', key: 'KEY_OK', hold: 'short' });
  assert.equal(sim.sleeping, false);
});

test('Design Mode templates match v2.6 Simulator structure (Clock, Style-2 Calendar, HA 2x2)', () => {
  const project = createDefaultProject();
  const clockPage = project.pages.find((p) => p.id === 'p_clock_weather')!;
  assert.ok(clockPage.widgets.some((w) => w.binding.icon === 'sky_arch'));
  assert.ok(clockPage.widgets.some((w) => w.binding.icon === 'nordic_house'));
  assert.ok(clockPage.widgets.some((w) => w.binding.icon === 'battery_minimal'));

  const calPage = project.pages.find((p) => p.id === 'p_calendar')!;
  assert.ok(calPage.widgets.some((w) => w.binding.label === '2026年10月'));
  assert.ok(calPage.widgets.some((w) => w.type === 'calendar_grid' && w.binding.calendar?.month === 10));

  const haPage = project.pages.find((p) => p.id === 'p_ha_control')!;
  assert.ok(haPage.widgets.some((w) => w.binding.label === '第 1/2 頁'));
  assert.ok(haPage.widgets.some((w) => w.binding.label === '← 語音對話'));
});

