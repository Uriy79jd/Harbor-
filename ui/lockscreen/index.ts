/* The lock screen's widgets lie on glass, as the control center's buttons do. Clock, date, lock icon and the row itself are OpenHarmony's own;
 * config.json here says what stands in the row. */
import { clear, dressNamed, glass, nothing } from '../sceneboard/Glass';

const TINT = '#2EFFFFFF';     // left without a color, the glass turns dark over bright parts of the wallpaper, and each widget looks another way
const DATE = 46;              // the date stands this deep under the clock, but the row starts right at the digits

/* When the lock screen is made with a row of widgets, the page is sometimes never laid out: everything is there and has no size, until the screen goes
 * off and on. Then the page leaves the picture for a moment and comes back, which has it laid out. */
declare const ViewStackProcessor: Object;
let away: Object | undefined;
function layOut(page: Object, id: number, tries: number = 0): void {
  setTimeout(() => {
    try {
      const home = page['getUIContext']()?.getFrameNodeById('MainPageView_Screen_Lock_Home') as Object | null;
      const size = home?.['getMeasuredSize']() as Object | undefined;
      if (size && size['width'] === 0) {
        console.warn('harbor: the lock screen is without a size, once more');
        away = page;
        page['UpdateElement'](id);
        away = undefined;
        setTimeout(() => page['UpdateElement'](id), 32);
      }
      if (tries < 12 && !(size && (size['width'] as number) > 0)) {
        layOut(page, id, tries + 1);
      }
    } catch (e) {
      away = undefined;
      console.error(`harbor: the lock screen's size: ${(e as Error)?.message}`);
    }
  }, tries < 4 ? 250 : 1000);
}

export function start(): void {
  const seen: WeakSet<Object> = new WeakSet();
  dressNamed('MainPageView', {
    'Stack.visibility': (old, args, page) => {
      if (!seen.has(page)) {
        seen.add(page);
        layOut(page, ViewStackProcessor['GetElmtIdToAccountFor']() as number);
      }
      old(...(away === page ? [Visibility.None] : args));
    },
  });
  // the row is laid out below the clock, but it has no name of its own, and then nothing of the whole page is laid out
  dressNamed('FormPanelView', {
    'Stack.alignRules': (old, args, _page, part) => {
      old(...args);
      (part['id'] as Function)('sl_form_panel');
      (part['margin'] as Function)({ top: DATE });
    },
  });
  // the lock above the clock is drawn even when no password is set; whether it stands open or closed is still the system's
  dressNamed('LockIcon', {
    'Stack.create': (old, args, page) => {
      Object.defineProperty(page, 'hasPwd', { get: () => true, set: () => {}, configurable: true });
      old(...args);
    },
  });
  dressNamed('ScreenLockFormCard', {
    // the pane behind a widget is a Stack with round ends; what fills it are columns that are only a background
    'Stack.clip': (_old, _args, _page, part) => (part['systemMaterial'] as Function)(glass(TINT)),
    'Column.backgroundColor': clear,
    'Column.backgroundEffect': nothing,
    'Column.backgroundBrightness': nothing,
  });
}
