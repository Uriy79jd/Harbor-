/* The upper part of the control center: the music card with two long buttons beside it, then two to a row, sound and brightness in a row of their own.
 * OpenHarmony puts only upright sliders beside the music card. The rows are drawn here as the ArkTS compiler would write them. */
import lazy Loader from '@normalized:N&&&@ohos/controlcentercomponent/src/main/ets/com/ohos/pages/newStyle/TopToggleLoader&1.0.0';
import lazy TopToggleRow from '@normalized:N&&&@ohos/controlcentercomponent/src/main/ets/com/ohos/pages/newStyle/TopToggleRow&1.0.0';
import lazy ControlCenter from '@normalized:N&&&@ohos/controlcentercomponent/src/main/ets/com/ohos/pages/newStyle/ControlCenterComponent&1.0.0';

declare const Row: Object, Column: Object, ForEach: Object, ViewPU: Object, VerticalAlign: Object;
const MEDIA = 'mediaCard', SLIDERS = 'combined_slider', SOUND = 'sound', BRIGHTNESS = 'brightness';

export function rowsOf(all: string[]): string[][] {
  const long = all.filter((s) => s && ![MEDIA, SLIDERS, SOUND, BRIGHTNESS].includes(s)), rows: string[][] = [];
  if (all.includes(MEDIA)) {
    rows.push([MEDIA, ...long.splice(0, 2)]);
  }
  if (long.length) {
    rows.push(long.splice(0, 2));
  }
  if ([SLIDERS, SOUND, BRIGHTNESS].some((s) => all.includes(s))) {
    rows.push([SOUND, BRIGHTNESS]);
  }
  while (long.length) {
    rows.push(long.splice(0, 2));
  }
  return rows;
}

function slot(row: Object, name: string): void {
  row['observeComponentCreation2']((id: number, first: boolean) => {
    if (first) {
      const params = { toggleSlot: name };
      const child = new (Loader as Object)(row, params, undefined, id, () => {}, { page: 'harbor', line: 1, col: 1 });
      ViewPU['create'](child);
      child['paramsGenerator_'] = () => params;
    } else {
      row['updateStateVarsOfChildByElmtId'](id, {});
    }
  }, { name: 'TopToggleLoader' });
}

/* An entry of the list is one button, or "a,b": buttons one above the other. */
function draw(this: Object): void {
  const row = this;
  row['observeComponentCreation2'](() => {
    const style = row['style'] as Object, move = row['animationData'] as Object;
    Row['create']({ space: style['space'] });
    Row['width'](style['newCardWidth'] * 2 + style['space']);
    Row['alignItems'](VerticalAlign['Top']);
    Row['translate']({ y: move['itemTranslate'] + Math.max(move['translate'], 0) });
    Row['opacity'](move['opacity']);
    Row['scale']({ x: move['scale'], y: move['scale'] });
  }, Row);
  row['observeComponentCreation2']((id: number) => {
    ForEach['create']();
    const slots = row['slots'] as string[];
    const parts = slots[0] === MEDIA ? [MEDIA, slots.slice(1).join(',')].filter((s) => s) : slots;
    row['forEachUpdateFunction'](id, parts, (part: string) => {
      if (slots[0] !== MEDIA || part === MEDIA) {
        slot(row, part);
        return;
      }
      row['observeComponentCreation2'](() => Column['create']({ space: row['style']['rowSpace'] }), Column);
      part.split(',').forEach((s) => slot(row, s));
      Column['pop']();
    }, (part: string) => part, false, false);
  }, ForEach);
  ForEach['pop']();
  Row['pop']();
}

export function topRows(): void {
  const center = (ControlCenter as Object)['prototype'] as Object;
  center['buildTopToggleArray'] = function (this: Object): void {
    this['topToggleArray'] = rowsOf(this['toggleData']['topToggle']);
  };
  const row = (TopToggleRow as Object)['prototype'] as Object;
  row['loadFixedLayout'] = draw;
}
