/* The lock screen's widgets lie on glass, as the control center's buttons do. Clock, date, lock icon and the row itself are OpenHarmony's own;
 * config.json here says what stands in the row. */
import { clear, dress, glass, nothing } from '@normalized:N&&&sceneboard/src/main/ets/harbor/sceneboard/Glass&';

/* A page that its file keeps to itself can be had only when it is first made. */
function whenMade(name: string, then: (kind: Object) => void): void {
  const pages = (globalThis as Object)['ViewPU'] as Object;
  const old = pages['create'] as Function;
  pages['create'] = function (page: Object): Object {
    if (page?.constructor?.name === name) {
      pages['create'] = old;
      then(page.constructor);
    }
    return old.call(pages, page);
  };
}

export function start(): void {
  whenMade('ScreenLockFormCard', (card: Object) => dress('ScreenLockFormCard', card, {
    // the pane behind a widget is a Stack with round ends; what fills it are columns that are only a background
    'Stack.clip': (_old, _args, _page, part) => (part['systemMaterial'] as Function)(glass()),
    'Column.backgroundColor': clear,
    'Column.backgroundEffect': nothing,
    'Column.backgroundBrightness': nothing,
  }));
}
