/* The lock screen's widgets lie on glass, as the control center's buttons do. Clock, date, lock icon and the row itself are OpenHarmony's own;
 * config.json here says what stands in the row. */
import { clear, dressNamed, glass, nothing } from '../sceneboard/Glass';

const TINT = '#2EFFFFFF';     // left without a color, the glass turns dark over bright parts of the wallpaper, and each widget looks another way
const DATE = 46;              // the date stands this deep under the clock, but the row starts right at the digits

/* A page made while the screen is on, as at a start, is sometimes never laid out: everything is there and has no size, is not drawn and feels no touch.
 * The engine has then dropped what waited for a layout, and nothing asks again. OpenHarmony gets out of it when the screen goes off and on, because it
 * makes the page anew: the page stands only while the screen is not "blank". So the same is done here, without the screen going off. */
declare const ViewStackProcessor: Object;
const seen: WeakSet<Object> = new WeakSet();
let holder: { page: Object, id: number } | undefined, blank = false, remade = 0;
function makeAnew(): void {
  const state = holder?.page['slBindState'] as Object | undefined, kind = state && Object.getPrototypeOf(state) as Object;
  if (!holder || !kind) {
    return;
  }
  if (!seen.has(kind)) {
    seen.add(kind);
    const old = kind['getBlankScreen'] as Function;
    kind['getBlankScreen'] = function (this: Object): boolean {
      return blank || old.call(this) as boolean;
    };
  }
  const { page, id } = holder;
  blank = true;
  try {
    page['UpdateElement'](id);
  } finally {
    blank = false;
  }
  setTimeout(() => page['UpdateElement'](id), 50);
}
function look(page: Object): void {
  setTimeout(() => {
    try {
      const size = page['getUIContext']()?.getFrameNodeById('MainPageView_Screen_Lock_Home')?.['getMeasuredSize']() as Object | undefined;
      if (size && size['width'] === 0 && remade < 8) {
        remade++;
        console.warn(`harbor: the lock screen has no size and is made anew, ${remade}`);
        makeAnew();
      }
    } catch (e) {
      console.error(`harbor: the lock screen's size: ${(e as Error)?.message}`);
    }
  }, 1500 * (remade + 1));      // each time longer, so that a slow phone is not always interrupted
}

export function start(): void {
  dressNamed('SCBScreenLock', {
    'If.create': (old, args, page) => {
      old(...args);
      if (holder?.page !== page) {      // the first If is the one around the page
        holder = { page: page, id: ViewStackProcessor['GetElmtIdToAccountFor']() as number };
      }
    },
  });
  dressNamed('MainPageView', {
    'Stack.visibility': (old, args, page) => {
      old(...args);
      if (!seen.has(page)) {
        seen.add(page);
        look(page);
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
