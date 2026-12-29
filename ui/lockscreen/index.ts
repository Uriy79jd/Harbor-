/* The lock screen's widgets lie on glass, as the control center's buttons do. Clock, date, lock icon and the row itself are OpenHarmony's own;
 * config.json here says what stands in the row. */
import { clear, dressNamed, glass, nothing } from '../sceneboard/Glass';

const TINT = '#2EFFFFFF';     // left without a color, the glass turns dark over bright parts of the wallpaper, and each widget looks another way
const DATE = 46;              // the date stands this deep under the clock, but the row starts right at the digits

/* Made while the screen is on, the lock screen's page is sometimes never laid out: everything is there and has no size, until the screen goes off and
 * on. Its outermost Stack is then marked as waiting for a layout that the engine has dropped, and whatever asks from inside ends at that mark. Only a
 * change of that Stack's own size goes past it, to what lies around it. */
declare const ViewStackProcessor: Object;
const current = (): number => ViewStackProcessor['GetElmtIdToAccountFor']() as number;
const seen: WeakSet<Object> = new WeakSet();
let root: { page: Object, id: number } | undefined, narrow = false;
function layOut(page: Object, tries: number = 0): void {
  setTimeout(() => {
    try {
      const size = page['getUIContext']()?.getFrameNodeById('MainPageView_Screen_Lock_Home')?.getMeasuredSize() as Object | undefined;
      if (size && size['width'] === 0 && root) {
        const { page: outer, id } = root;
        console.warn('harbor: the lock screen has no size yet, asked for again');
        narrow = true;
        try {
          outer['UpdateElement'](id);
        } finally {
          narrow = false;
        }
        setTimeout(() => outer['UpdateElement'](id), 50);
      }
      if (tries < 30 && !(size && (size['width'] as number) > 0)) {
        layOut(page, tries + 1);
      }
    } catch (e) {
      console.error(`harbor: the lock screen's size: ${(e as Error)?.message}`);
    }
  }, tries ? 1000 : 400);
}

export function start(): void {
  dressNamed('SCBScreenLock', {
    'Stack.id': (old, args, page) => {
      old(...args);
      if (args[0] as Object === 'ScreenLockRootComponent') {
        root = { page: page, id: current() };
      }
    },
    'Stack.width': (old, args, page) => old(...(narrow && root?.page === page && root.id === current() ? ['99.9%'] : args)),
  });
  dressNamed('MainPageView', {
    'Stack.visibility': (old, args, page) => {
      old(...args);
      if (!seen.has(page)) {
        seen.add(page);
        layOut(page);
      }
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
