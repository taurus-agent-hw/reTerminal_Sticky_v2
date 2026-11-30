import { ZH_TW } from '../i18n/zhTw';
import { HARDWARE_SPEC, LintIssue, Page, Widget } from '../types/studio';
import { alignTo8Px } from './geometry';

const NON_TEXT_WIDGETS = new Set([
  'rect',
  'ellipse',
  'line',
  'icon',
  'image',
  'progress_bar',
  'sparkline',
]);

const INTERACTIVE_TYPES = new Set(['button', 'toggle_switch']);

export function isWidgetInteractive(widget: Widget): boolean {
  return Boolean(
    widget.binding.interactive ||
      (widget.binding.touch_action && widget.binding.touch_action.trim().length > 0) ||
      INTERACTIVE_TYPES.has(widget.type)
  );
}

export function lintWidget(widget: Widget, page: Page): LintIssue[] {
  if (widget.hidden) return [];
  const issues: LintIssue[] = [];

  // 1. Minimum Font Size Check (< 18px)
  if (!NON_TEXT_WIDGETS.has(widget.type) && widget.style.font_size < HARDWARE_SPEC.MIN_FONT_PX) {
    issues.push({
      id: `${widget.id}_small_font`,
      code: 'small_font',
      severity: 'warning',
      widgetId: widget.id,
      widgetName: widget.name,
      message: ZH_TW.linter.smallFont,
      fixable: true,
      fixLabel: ZH_TW.linter.fixFont18,
    });
  }

  // 2. Touch Target Minimum Size (< 76x76 px)
  if (
    isWidgetInteractive(widget) &&
    (widget.w < HARDWARE_SPEC.MIN_TOUCH_PX || widget.h < HARDWARE_SPEC.MIN_TOUCH_PX)
  ) {
    issues.push({
      id: `${widget.id}_small_touch`,
      code: 'small_touch_target',
      severity: 'warning',
      widgetId: widget.id,
      widgetName: widget.name,
      message: ZH_TW.linter.smallTouch,
      fixable: true,
      fixLabel: ZH_TW.linter.fixTouch76,
    });
  }

  // 3. Contrast Guard: G2 gray text on G1/dither bg OR small text (<= 20px) in G2
  const isLightOrDitherBg =
    widget.style.bg === 'G1' ||
    widget.style.bg === 'dither_12_5' ||
    widget.style.bg === 'dither_25';
  const hasLowContrast =
    !NON_TEXT_WIDGETS.has(widget.type) &&
    ((isLightOrDitherBg && widget.style.fg === 'G2') ||
      (widget.style.font_size <= 20 && widget.style.fg === 'G2') ||
      (widget.style.bg === 'G0' && widget.style.fg === 'G1'));

  if (hasLowContrast) {
    issues.push({
      id: `${widget.id}_low_contrast`,
      code: 'low_contrast',
      severity: 'warning',
      widgetId: widget.id,
      widgetName: widget.name,
      message: ZH_TW.linter.lowContrast,
      fixable: true,
      fixLabel: ZH_TW.linter.fixToBlack,
    });
  }

  // 4. Partial Refresh 8px Byte Alignment Check
  if (
    widget.refresh.partial_enabled &&
    (widget.x % HARDWARE_SPEC.PARTIAL_ALIGN_PX !== 0 ||
      widget.w % HARDWARE_SPEC.PARTIAL_ALIGN_PX !== 0)
  ) {
    issues.push({
      id: `${widget.id}_unaligned_partial`,
      code: 'unaligned_partial',
      severity: 'warning',
      widgetId: widget.id,
      widgetName: widget.name,
      message: ZH_TW.linter.unalignedPartial,
      fixable: true,
      fixLabel: ZH_TW.linter.fixAlign8,
    });
  }

  // 5. Hardware Conflict Guard: 4G page + 1-bit partial refresh enabled
  if (page.display_mode === '4g_grayscale' && widget.refresh.partial_enabled) {
    issues.push({
      id: `${widget.id}_4g_partial_conflict`,
      code: 'mode_4g_partial_conflict',
      severity: 'error',
      widgetId: widget.id,
      widgetName: widget.name,
      message: ZH_TW.linter.mode4gConflict,
      fixable: true,
      fixLabel: ZH_TW.linter.fixDisablePartial,
    });
  }

  return issues;
}

export function lintPage(page: Page): LintIssue[] {
  return page.widgets.flatMap((widget) => lintWidget(widget, page));
}

export function applyLintFix(widget: Widget, issue: LintIssue): Widget {
  switch (issue.code) {
    case 'low_contrast':
      return {
        ...widget,
        style: { ...widget.style, fg: 'G3' },
      };
    case 'unaligned_partial':
      return {
        ...widget,
        x: Math.max(0, alignTo8Px(widget.x)),
        w: Math.max(8, alignTo8Px(widget.w)),
        refresh: { ...widget.refresh, byte_aligned_8px: true },
      };
    case 'small_font':
      return {
        ...widget,
        style: { ...widget.style, font_size: HARDWARE_SPEC.MIN_FONT_PX },
      };
    case 'small_touch_target':
      return {
        ...widget,
        w: Math.max(widget.w, alignTo8Px(HARDWARE_SPEC.MIN_TOUCH_PX)),
        h: Math.max(widget.h, HARDWARE_SPEC.MIN_TOUCH_PX),
      };
    case 'mode_4g_partial_conflict':
      return {
        ...widget,
        refresh: { ...widget.refresh, partial_enabled: false },
      };
    default:
      return widget;
  }
}
