import { HARDWARE_SPEC, Page, ProjectIR, Widget } from '../types/studio';
import { alignTo8Px, computeGt911TouchRect } from './geometry';
import { formatCBitmapPlaceholder } from './imageProcessor';
import { isWidgetInteractive } from './linter';

function sanitizeId(input: string): string {
  return input
    .replace(/[^a-zA-Z0-9_]/g, '_')
    .replace(/^(\d)/, '_$1')
    .toLowerCase();
}

function escapeCString(input: string): string {
  return input.replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/\n/g, '\\n');
}

function filterPages(project: ProjectIR, pageIds?: string[]): Page[] {
  if (!pageIds || pageIds.length === 0) return project.pages;
  const set = new Set(pageIds);
  return project.pages.filter((p) => set.has(p.id));
}

export function exportLayoutJson(project: ProjectIR, pageIds?: string[]): string {
  const subset: ProjectIR = {
    ...project,
    pages: filterPages(project, pageIds),
  };
  return JSON.stringify(subset, null, 2);
}

export function parseProjectJson(
  raw: string
): { ok: true; data: ProjectIR } | { ok: false; error: string } {
  try {
    const parsed: unknown = JSON.parse(raw);
    if (!parsed || typeof parsed !== 'object') {
      return { ok: false, error: 'JSON 根節點必須為物件' };
    }
    const candidate = parsed as Partial<ProjectIR>;
    if (!Array.isArray(candidate.pages) || candidate.pages.length === 0) {
      return { ok: false, error: '缺少有效的 pages 陣列' };
    }
    const normalized: ProjectIR = {
      schema_version: '2.0',
      project_name:
        typeof candidate.project_name === 'string' ? candidate.project_name : 'StickyUI 匯入專案',
      copyright:
        typeof candidate.copyright === 'string' ? candidate.copyright : HARDWARE_SPEC.COPYRIGHT,
      device: {
        model: 'reTerminal_Sticky',
        ppi: 235,
        touch_y_flip_portrait: candidate.device?.touch_y_flip_portrait ?? true,
      },
      pages: candidate.pages,
      prefabs: Array.isArray(candidate.prefabs) ? candidate.prefabs : [],
      macros: Array.isArray(candidate.macros) ? candidate.macros : [],
    };
    return { ok: true, data: normalized };
  } catch (err) {
    return { ok: false, error: err instanceof Error ? err.message : '無法解析 JSON' };
  }
}

export function exportEspIdfHeader(project: ProjectIR, pageIds?: string[]): string {
  const pages = filterPages(project, pageIds);
  const lines: string[] = [
    '/*',
    ' * StickyUI Studio — ESP-IDF / C++ Atomic Framebuffer Layout Header',
    ' * Target Hardware: Seeed Studio reTerminal Sticky (3.97" 235 PPI)',
    ' * Physical Side Keys (Top -> Bottom): OK, UP, DOWN',
    ` * Copyright: ${project.copyright}`,
    ` * Generated Pages: ${pages.length}`,
    ' */',
    '#pragma once',
    '#include <stdint.h>',
    '#include <stdbool.h>',
    '',
    'typedef enum {',
    '  EPD_MODE_1BIT_DITHER = 0,',
    '  EPD_MODE_4G_GRAYSCALE = 1',
    '} EpdDisplayMode;',
    '',
    'typedef enum {',
    '  EPD_COLOR_G0_WHITE = 0xFF, // #eceeed',
    '  EPD_COLOR_G1_LIGHT = 0xAA, // #cfd4d1',
    '  EPD_COLOR_G2_DARK  = 0x55, // #666c68',
    '  EPD_COLOR_G3_BLACK = 0x00  // #161817',
    '} EpdGrayColor;',
    '',
    'typedef struct {',
    '  int16_t x;',
    '  int16_t y;',
    '  int16_t w;',
    '  int16_t h;',
    '  bool partial_refresh;',
    '  uint8_t font_size;',
    '  const char* entity_id;',
    '  const char* label;',
    '} UiWidgetRect;',
    '',
  ];

  for (const page of pages) {
    const pageSym = sanitizeId(page.id).toUpperCase();
    lines.push(
      `// Page: ${page.name} [${page.partition}] (${page.width}x${page.height}, ${page.display_mode})`
    );
    lines.push(`static constexpr int16_t UI_PAGE_${pageSym}_W = ${page.width};`);
    lines.push(`static constexpr int16_t UI_PAGE_${pageSym}_H = ${page.height};`);
    lines.push(
      `static constexpr EpdDisplayMode UI_PAGE_${pageSym}_MODE = ${
        page.display_mode === '4g_grayscale' ? 'EPD_MODE_4G_GRAYSCALE' : 'EPD_MODE_1BIT_DITHER'
      };`
    );

    // Emit C Bitmap stubs for any custom imported image widgets
    const imageWidgets = page.widgets.filter((w) => !w.hidden && w.type === 'image');
    for (const imgW of imageWidgets) {
      lines.push(formatCBitmapPlaceholder(`img_${sanitizeId(imgW.id)}`, imgW.w, imgW.h));
    }

    lines.push(`static const UiWidgetRect UI_PAGE_${pageSym}_WIDGETS[] = {`);
    for (const w of page.widgets.filter((item) => !item.hidden)) {
      const alignedX = w.refresh.partial_enabled ? alignTo8Px(w.x) : w.x;
      const alignedW = w.refresh.partial_enabled ? Math.max(8, alignTo8Px(w.w)) : w.w;
      lines.push(
        `  { ${alignedX}, ${w.y}, ${alignedW}, ${w.h}, ${
          w.refresh.partial_enabled ? 'true' : 'false'
        }, ${w.style.font_size}, "${escapeCString(w.binding.entity_id)}", "${escapeCString(
          w.binding.label
        )}" }, // ${w.id} (${w.type})`
      );
    }
    lines.push('};');
    lines.push('');

    lines.push(`inline void ui_draw_${sanitizeId(page.id)}(void* fb) {`);
    lines.push('  (void)fb;');
    for (const w of page.widgets.filter((item) => !item.hidden)) {
      lines.push(
        `  // draw_${w.type}(fb, ${w.x}, ${w.y}, ${w.w}, ${w.h}, "${escapeCString(w.binding.label)}");`
      );
    }
    lines.push('}');
    lines.push('');
  }

  return lines.join('\n');
}

export function exportEspHomeYaml(
  project: ProjectIR,
  pageIds: string[] | undefined,
  options: { gt911YFlip: boolean }
): string {
  const pages = filterPages(project, pageIds);
  const lines: string[] = [
    '# StickyUI Studio — ESPHome Display Lambda & GT911 Touch Config',
    `# Hardware: Seeed Studio reTerminal Sticky (3.97" 480x800, Keys: OK/UP/DOWN) · ${project.copyright}`,
    `# GT911 Portrait Y-Flip (800 - y): ${options.gt911YFlip ? 'ENABLED' : 'DISABLED'}`,
    '',
    'display:',
    '  - platform: waveshare_epaper',
    '    id: epd_sticky',
    '    pages:',
  ];

  for (const page of pages) {
    const pageId = sanitizeId(page.id);
    lines.push(`      - id: page_${pageId}`);
    lines.push('        lambda: |-');
    lines.push(`          // ${page.name} (${page.width}x${page.height}, ${page.display_mode})`);
    lines.push('          it.fill(COLOR_OFF);');
    for (const w of page.widgets.filter((item) => !item.hidden)) {
      if (w.type === 'line') {
        lines.push(
          `          it.filled_rectangle(${w.x}, ${w.y}, ${w.w}, ${Math.max(2, w.h)}, COLOR_ON);`
        );
        continue;
      }
      if (w.type === 'ellipse') {
        const cx = Math.round(w.x + w.w / 2);
        const cy = Math.round(w.y + w.h / 2);
        const r = Math.round(Math.min(w.w, w.h) / 2);
        lines.push(
          w.style.bg === 'G3'
            ? `          it.filled_circle(${cx}, ${cy}, ${r}, COLOR_ON);`
            : `          it.circle(${cx}, ${cy}, ${r}, COLOR_ON);`
        );
        continue;
      }
      if (w.type === 'image') {
        lines.push(`          it.image(${w.x}, ${w.y}, id(img_${sanitizeId(w.id)}));`);
        continue;
      }
      if (w.style.bg === 'G3') {
        lines.push(`          it.filled_rectangle(${w.x}, ${w.y}, ${w.w}, ${w.h}, COLOR_ON);`);
      }
      if (w.style.border_width > 0 && w.style.border_color !== 'transparent') {
        lines.push(`          it.rectangle(${w.x}, ${w.y}, ${w.w}, ${w.h}, COLOR_ON);`);
      }
      if (w.binding.label) {
        const textColor = w.style.fg === 'G0' ? 'COLOR_OFF' : 'COLOR_ON';
        lines.push(
          `          it.printf(${w.x + 8}, ${w.y + 8}, id(font_${w.style.font_size}), ${textColor}, "${escapeCString(w.binding.label)}");`
        );
      }
    }
  }

  lines.push('');
  lines.push('touchscreen:');
  lines.push('  - platform: gt911');
  lines.push('    id: sticky_touch');
  lines.push('    on_touch:');
  lines.push('      - lambda: |-');
  lines.push('          int tx = touch.x;');
  lines.push(
    options.gt911YFlip
      ? '          int ty = 800 - touch.y; // GT911 portrait Y-axis mirror calibration'
      : '          int ty = touch.y;'
  );

  for (const page of pages) {
    const interactiveWidgets = page.widgets.filter((w) => !w.hidden && isWidgetInteractive(w));
    if (interactiveWidgets.length === 0) continue;
    lines.push(`          // Touch zones for page: ${page.name}`);
    for (const w of interactiveWidgets) {
      const rect = computeGt911TouchRect(w, page.orientation, options.gt911YFlip);
      const comment =
        options.gt911YFlip && page.orientation === 'portrait'
          ? ` // raw GT911 Y: [${rect.yMin}..${rect.yMax}]`
          : '';
      lines.push(
        `          if (tx >= ${w.x} && tx <= ${w.x + w.w} && ty >= ${w.y} && ty <= ${w.y + w.h}) {${comment}`
      );
      lines.push(
        `            ESP_LOGI("stickyui", "Touch: %s -> %s", "${escapeCString(
          w.binding.entity_id
        )}", "${escapeCString(w.binding.touch_action || 'tap')}");`
      );
      lines.push('          }');
    }
  }

  lines.push('');
  lines.push('# Physical Side Buttons (Right Edge Top -> Bottom: KEY_OK, KEY_UP, KEY_DOWN)');
  lines.push('binary_sensor:');
  lines.push('  - platform: gpio');
  lines.push('    id: btn_key_ok # Top gray button (KEY_OK)');
  lines.push('    name: "KEY_OK"');
  lines.push('  - platform: gpio');
  lines.push('    id: btn_key_up # Middle white button (KEY_UP)');
  lines.push('    name: "KEY_UP"');
  lines.push('  - platform: gpio');
  lines.push('    id: btn_key_down # Bottom white button (KEY_DOWN)');
  lines.push('    name: "KEY_DOWN"');

  return lines.join('\n');
}

export function exportLvglC(project: ProjectIR, pageIds?: string[]): string {
  const pages = filterPages(project, pageIds);
  const lines: string[] = [
    '/*',
    ` * StickyUI Studio — LVGL v9 C Atomic Layout Generator (${project.copyright})`,
    ' * Hardware: Seeed Studio reTerminal Sticky (235 PPI)',
    ' */',
    '#include "lvgl.h"',
    '',
    'static lv_color_t epd_tone(const char* tone) {',
    '  if (tone[1] == \'0\') return lv_color_hex(0xECEEED);',
    '  if (tone[1] == \'1\') return lv_color_hex(0xCFD4D1);',
    '  if (tone[1] == \'2\') return lv_color_hex(0x666C68);',
    '  return lv_color_hex(0x161817);',
    '}',
    '',
  ];

  for (const page of pages) {
    const fnName = `ui_build_page_${sanitizeId(page.id)}`;
    lines.push(`lv_obj_t* ${fnName}(void) {`);
    lines.push('  lv_obj_t* scr = lv_obj_create(NULL);');
    lines.push(`  lv_obj_set_size(scr, ${page.width}, ${page.height});`);
    lines.push('  lv_obj_set_style_bg_color(scr, epd_tone("G0"), 0);');
    lines.push('');

    for (const w of page.widgets.filter((item) => !item.hidden)) {
      const sym = sanitizeId(w.id);
      lines.push(`  // ${w.name} (${w.type})`);
      lines.push(`  lv_obj_t* ${sym} = lv_obj_create(scr);`);
      lines.push(`  lv_obj_set_pos(${sym}, ${w.x}, ${w.y});`);
      lines.push(`  lv_obj_set_size(${sym}, ${w.w}, ${w.h});`);
      lines.push(
        `  lv_obj_set_style_radius(${sym}, ${w.type === 'ellipse' ? 'LV_RADIUS_CIRCLE' : w.style.radius}, 0);`
      );
      lines.push(`  lv_obj_set_style_border_width(${sym}, ${w.style.border_width}, 0);`);
      if (w.binding.label) {
        lines.push(`  lv_obj_t* ${sym}_lbl = lv_label_create(${sym});`);
        lines.push(`  lv_label_set_text(${sym}_lbl, "${escapeCString(w.binding.label)}");`);
      }
      lines.push('');
    }
    lines.push('  return scr;');
    lines.push('}');
    lines.push('');
  }

  return lines.join('\n');
}

export function exportAdafruitGfx(project: ProjectIR, pageIds?: string[]): string {
  const pages = filterPages(project, pageIds);
  const lines: string[] = [
    `// StickyUI Studio — Adafruit_GFX / GxEPD2 C++ Sketch (${project.copyright})`,
    '// Hardware: Seeed Studio reTerminal Sticky (Keys: OK / UP / DOWN)',
    '#include <GxEPD2_BW.h>',
    '',
  ];

  for (const page of pages) {
    const fnName = `render_${sanitizeId(page.id)}`;
    lines.push('template <typename DisplayT>');
    lines.push(`void ${fnName}(DisplayT& display) {`);
    lines.push(
      `  display.setRotation(${page.orientation === 'landscape' ? 3 : 0}); // Landscape = 90deg CCW (OK/UP/DOWN on top)`
    );
    lines.push('  display.setFullWindow();');
    lines.push('  display.firstPage();');
    lines.push('  do {');
    lines.push('    display.fillScreen(GxEPD_WHITE);');

    for (const w of page.widgets.filter((item) => !item.hidden)) {
      const fg = w.style.fg === 'G0' ? 'GxEPD_WHITE' : 'GxEPD_BLACK';
      if (w.type === 'line') {
        lines.push(
          `    display.fillRect(${w.x}, ${w.y}, ${w.w}, ${Math.max(2, w.h)}, GxEPD_BLACK);`
        );
        continue;
      }
      if (w.type === 'ellipse') {
        const cx = Math.round(w.x + w.w / 2);
        const cy = Math.round(w.y + w.h / 2);
        const r = Math.round(Math.min(w.w, w.h) / 2);
        lines.push(
          w.style.bg === 'G3'
            ? `    display.fillCircle(${cx}, ${cy}, ${r}, GxEPD_BLACK);`
            : `    display.drawCircle(${cx}, ${cy}, ${r}, GxEPD_BLACK);`
        );
        continue;
      }
      if (w.type === 'image') {
        lines.push(
          `    display.drawBitmap(${w.x}, ${w.y}, img_${sanitizeId(w.id)}_bits, ${w.w}, ${w.h}, GxEPD_BLACK);`
        );
        continue;
      }
      if (w.style.bg === 'G3') {
        lines.push(
          `    display.fillRoundRect(${w.x}, ${w.y}, ${w.w}, ${w.h}, ${w.style.radius}, GxEPD_BLACK);`
        );
      } else if (w.style.border_width > 0 && w.style.border_color !== 'transparent') {
        lines.push(
          `    display.drawRoundRect(${w.x}, ${w.y}, ${w.w}, ${w.h}, ${w.style.radius}, GxEPD_BLACK);`
        );
      }
      if (w.binding.label) {
        lines.push(`    display.setTextColor(${fg});`);
        lines.push(`    display.setCursor(${w.x + 8}, ${w.y + Math.max(18, w.style.font_size)});`);
        lines.push(`    display.print("${escapeCString(w.binding.label)}");`);
      }
    }

    lines.push('  } while (display.nextPage());');
    lines.push('}');
    lines.push('');

    const partialWidgets = page.widgets.filter((w) => !w.hidden && w.refresh.partial_enabled);
    for (const w of partialWidgets) {
      const ax = alignTo8Px(w.x);
      const aw = Math.max(8, alignTo8Px(w.w));
      lines.push('template <typename DisplayT>');
      lines.push(
        `void partial_update_${sanitizeId(page.id)}_${sanitizeId(w.id)}(DisplayT& display, const char* text) {`
      );
      lines.push(`  display.setPartialWindow(${ax}, ${w.y}, ${aw}, ${w.h}); // 8px byte-aligned`);
      lines.push('  display.firstPage();');
      lines.push('  do {');
      lines.push(`    display.fillRect(${ax}, ${w.y}, ${aw}, ${w.h}, GxEPD_WHITE);`);
      lines.push(`    display.setCursor(${ax + 8}, ${w.y + Math.max(18, w.style.font_size)});`);
      lines.push('    display.print(text);');
      lines.push('  } while (display.nextPage());');
      lines.push('}');
      lines.push('');
    }
  }

  return lines.join('\n');
}

export function exportAgentPrompt(project: ProjectIR, pageIds?: string[]): string {
  const pages = filterPages(project, pageIds);
  const summaryLines = pages.map((p) => {
    const widgetSummary = p.widgets
      .filter((w) => !w.hidden)
      .map(
        (w: Widget) =>
          `  - [${w.id}] ${w.type}${w.groupName ? ` (group:${w.groupName})` : ''} ("${
            w.binding.label
          }"): rect=(${w.x},${w.y},${w.w},${w.h}), font=${w.style.font_size}px, bg=${
            w.style.bg
          }, fg=${w.style.fg}, partial=${w.refresh.partial_enabled}`
      )
      .join('\n');
    return `### Page: ${p.name} (${p.id}, ${p.partition}, ${p.width}x${p.height}, ${p.display_mode}, dither=${p.dither_pattern})\n${widgetSummary}`;
  });

  return [
    `# reTerminal Sticky UI 原子化實作規格包 (${project.copyright})`,
    '',
    '請根據隨附原生 480x800 / 800x480 視覺藍圖 PNG 與以下原子座標 IR，精準還原電子紙畫面：',
    '',
    '## 硬體與渲染規格',
    '- 裝置：Seeed Studio reTerminal Sticky (3.97 吋, 235 PPI, 側鍵由上至下：OK / UP / DOWN)',
    '- 4 灰階色盤：G0=#eceeed, G1=#cfd4d1, G2=#666c68, G3=#161817',
    '- GT911 觸控：直式版面請套用 Y 軸鏡像公式 y_real = 800 - y_raw',
    '- 1-bit 局刷：標記 partial=true 之元件 x 與 w 對齊 8 px 倍數',
    '',
    '## 頁面與原子元素座標',
    ...summaryLines,
    '',
    '## 完整 Layout JSON IR',
    '```json',
    exportLayoutJson(project, pageIds),
    '```',
  ].join('\n');
}
