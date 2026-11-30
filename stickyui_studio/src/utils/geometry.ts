import {
  GridSnap,
  HARDWARE_SPEC,
  Orientation,
  Page,
  SmartGuide,
  Widget,
} from '../types/studio';

export function pxToMm(px: number): number {
  return Math.round((px / HARDWARE_SPEC.PX_PER_MM) * 10) / 10;
}

export function mmToPx(mm: number): number {
  return Math.round(mm * HARDWARE_SPEC.PX_PER_MM);
}

export function snapValue(value: number, grid: GridSnap): number {
  if (grid <= 0) return Math.round(value);
  return Math.round(value / grid) * grid;
}

export function alignTo8Px(value: number): number {
  return Math.round(value / 8) * 8;
}

export function alignWidgetForPartial(widget: Widget): Pick<Widget, 'x' | 'w'> {
  const x = Math.max(0, alignTo8Px(widget.x));
  const w = Math.max(8, alignTo8Px(widget.w));
  return { x, w };
}

export function clampWidgetToCanvas(
  x: number,
  y: number,
  w: number,
  h: number,
  canvasW: number,
  canvasH: number
): { x: number; y: number; w: number; h: number } {
  const clampedW = Math.max(16, Math.min(w, canvasW));
  const clampedH = Math.max(4, Math.min(h, canvasH));
  const clampedX = Math.max(0, Math.min(x, canvasW - clampedW));
  const clampedY = Math.max(0, Math.min(y, canvasH - clampedH));
  return { x: clampedX, y: clampedY, w: clampedW, h: clampedH };
}

export interface RectBox {
  x: number;
  y: number;
  w: number;
  h: number;
}

export function isRectIntersecting(a: RectBox, b: RectBox): boolean {
  return (
    a.x < b.x + b.w &&
    a.x + a.w > b.x &&
    a.y < b.y + b.h &&
    a.y + a.h > b.y
  );
}

export function computeSmartGuides(
  moving: RectBox,
  others: Widget[],
  canvasW: number,
  canvasH: number,
  threshold = 5
): { snappedX: number; snappedY: number; guides: SmartGuide[] } {
  let snappedX = moving.x;
  let snappedY = moving.y;
  let bestDx = threshold + 1;
  let bestDy = threshold + 1;
  const guides: SmartGuide[] = [];

  const xTargets: { pos: number; minY: number; maxY: number }[] = [
    { pos: 0, minY: 0, maxY: canvasH },
    { pos: canvasW / 2, minY: 0, maxY: canvasH },
    { pos: canvasW, minY: 0, maxY: canvasH },
  ];
  const yTargets: { pos: number; minX: number; maxX: number }[] = [
    { pos: 0, minX: 0, maxX: canvasW },
    { pos: canvasH / 2, minX: 0, maxX: canvasW },
    { pos: canvasH, minX: 0, maxX: canvasW },
  ];

  for (const w of others) {
    if (w.hidden) continue;
    xTargets.push(
      { pos: w.x, minY: w.y, maxY: w.y + w.h },
      { pos: w.x + w.w / 2, minY: w.y, maxY: w.y + w.h },
      { pos: w.x + w.w, minY: w.y, maxY: w.y + w.h }
    );
    yTargets.push(
      { pos: w.y, minX: w.x, maxX: w.x + w.w },
      { pos: w.y + w.h / 2, minX: w.x, maxX: w.x + w.w },
      { pos: w.y + w.h, minX: w.x, maxX: w.x + w.w }
    );
  }

  const movingXEdges = [
    { edge: moving.x, offset: 0 },
    { edge: moving.x + moving.w / 2, offset: moving.w / 2 },
    { edge: moving.x + moving.w, offset: moving.w },
  ];
  const movingYEdges = [
    { edge: moving.y, offset: 0 },
    { edge: moving.y + moving.h / 2, offset: moving.h / 2 },
    { edge: moving.y + moving.h, offset: moving.h },
  ];

  let xGuide: SmartGuide | null = null;
  for (const target of xTargets) {
    for (const m of movingXEdges) {
      const d = Math.abs(target.pos - m.edge);
      if (d < bestDx) {
        bestDx = d;
        snappedX = Math.round(target.pos - m.offset);
        xGuide = {
          axis: 'x',
          position: target.pos,
          start: Math.min(target.minY, moving.y),
          end: Math.max(target.maxY, moving.y + moving.h),
        };
      }
    }
  }

  let yGuide: SmartGuide | null = null;
  for (const target of yTargets) {
    for (const m of movingYEdges) {
      const d = Math.abs(target.pos - m.edge);
      if (d < bestDy) {
        bestDy = d;
        snappedY = Math.round(target.pos - m.offset);
        yGuide = {
          axis: 'y',
          position: target.pos,
          start: Math.min(target.minX, moving.x),
          end: Math.max(target.maxX, moving.x + moving.w),
        };
      }
    }
  }

  if (xGuide) guides.push(xGuide);
  if (yGuide) guides.push(yGuide);

  return { snappedX, snappedY, guides };
}

export type AlignCommand =
  | 'left'
  | 'centerH'
  | 'right'
  | 'top'
  | 'centerV'
  | 'bottom'
  | 'distH'
  | 'distV';

export function alignWidgets(
  widgets: Widget[],
  selectedIds: string[],
  command: AlignCommand,
  canvasW: number,
  canvasH: number
): Widget[] {
  const selected = widgets.filter((w) => selectedIds.includes(w.id));
  if (selected.length === 0) return widgets;

  const updates = new Map<string, { x?: number; y?: number }>();

  if (selected.length === 1) {
    const item = selected[0];
    if (command === 'left') updates.set(item.id, { x: 0 });
    if (command === 'centerH') updates.set(item.id, { x: Math.round((canvasW - item.w) / 2) });
    if (command === 'right') updates.set(item.id, { x: canvasW - item.w });
    if (command === 'top') updates.set(item.id, { y: 0 });
    if (command === 'centerV') updates.set(item.id, { y: Math.round((canvasH - item.h) / 2) });
    if (command === 'bottom') updates.set(item.id, { y: canvasH - item.h });
  } else {
    const minX = Math.min(...selected.map((w) => w.x));
    const maxX = Math.max(...selected.map((w) => w.x + w.w));
    const minY = Math.min(...selected.map((w) => w.y));
    const maxY = Math.max(...selected.map((w) => w.y + w.h));
    const midX = (minX + maxX) / 2;
    const midY = (minY + maxY) / 2;

    if (command === 'left') {
      selected.forEach((w) => updates.set(w.id, { x: minX }));
    } else if (command === 'centerH') {
      selected.forEach((w) => updates.set(w.id, { x: Math.round(midX - w.w / 2) }));
    } else if (command === 'right') {
      selected.forEach((w) => updates.set(w.id, { x: maxX - w.w }));
    } else if (command === 'top') {
      selected.forEach((w) => updates.set(w.id, { y: minY }));
    } else if (command === 'centerV') {
      selected.forEach((w) => updates.set(w.id, { y: Math.round(midY - w.h / 2) }));
    } else if (command === 'bottom') {
      selected.forEach((w) => updates.set(w.id, { y: maxY - w.h }));
    } else if (command === 'distH' && selected.length >= 3) {
      const sorted = [...selected].sort((a, b) => a.x - b.x);
      const totalWidth = sorted.reduce((acc, w) => acc + w.w, 0);
      const span = sorted[sorted.length - 1].x + sorted[sorted.length - 1].w - sorted[0].x;
      const gap = (span - totalWidth) / (sorted.length - 1);
      let cursor = sorted[0].x;
      sorted.forEach((w) => {
        updates.set(w.id, { x: Math.round(cursor) });
        cursor += w.w + gap;
      });
    } else if (command === 'distV' && selected.length >= 3) {
      const sorted = [...selected].sort((a, b) => a.y - b.y);
      const totalHeight = sorted.reduce((acc, w) => acc + w.h, 0);
      const span = sorted[sorted.length - 1].y + sorted[sorted.length - 1].h - sorted[0].y;
      const gap = (span - totalHeight) / (sorted.length - 1);
      let cursor = sorted[0].y;
      sorted.forEach((w) => {
        updates.set(w.id, { y: Math.round(cursor) });
        cursor += w.h + gap;
      });
    }
  }

  return widgets.map((w) => {
    const patch = updates.get(w.id);
    if (!patch) return w;
    return {
      ...w,
      x: patch.x ?? w.x,
      y: patch.y ?? w.y,
    };
  });
}

export function transformPageOrientation(page: Page, target: Orientation): Page {
  if (page.orientation === target) return page;
  const newW = target === 'portrait' ? HARDWARE_SPEC.PORTRAIT_W : HARDWARE_SPEC.LANDSCAPE_W;
  const newH = target === 'portrait' ? HARDWARE_SPEC.PORTRAIT_H : HARDWARE_SPEC.LANDSCAPE_H;
  const scaleX = newW / page.width;
  const scaleY = newH / page.height;

  const widgets = page.widgets.map((w) => {
    const nextX = alignTo8Px(Math.round(w.x * scaleX));
    const nextY = Math.round(w.y * scaleY);
    const nextW = Math.max(w.type === 'line' ? 4 : 16, alignTo8Px(Math.round(w.w * scaleX)));
    const nextH = Math.max(w.type === 'line' ? 2 : 16, Math.round(w.h * scaleY));
    const clamped = clampWidgetToCanvas(nextX, nextY, nextW, nextH, newW, newH);
    return {
      ...w,
      ...clamped,
    };
  });

  return {
    ...page,
    orientation: target,
    width: newW,
    height: newH,
    widgets,
  };
}

/**
 * GT911 portrait touch Y-axis mirror formula:
 * y_real = 800 - y_raw  =>  for a widget box [y, y + h], raw Y range is [800 - (y + h), 800 - y].
 */
export function computeGt911TouchRect(
  widget: Pick<Widget, 'x' | 'y' | 'w' | 'h'>,
  orientation: Orientation,
  applyPortraitYFlip: boolean
): { xMin: number; xMax: number; yMin: number; yMax: number } {
  const xMin = widget.x;
  const xMax = widget.x + widget.w;
  if (orientation === 'portrait' && applyPortraitYFlip) {
    const yMin = HARDWARE_SPEC.PORTRAIT_H - (widget.y + widget.h);
    const yMax = HARDWARE_SPEC.PORTRAIT_H - widget.y;
    return { xMin, xMax, yMin, yMax };
  }
  return {
    xMin,
    xMax,
    yMin: widget.y,
    yMax: widget.y + widget.h,
  };
}
