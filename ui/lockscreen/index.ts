/* The lock screen's widgets lie on glass, as the control center's buttons do. Clock, date, lock icon and the row itself are OpenHarmony's own;
 * config.json here says what stands in the row. */
import { clear, dressNamed, glass, nothing } from '../sceneboard/Glass';

const TINT = '#2EFFFFFF';     // left without a color, the glass turns dark over bright parts of the wallpaper, and each widget looks another way
const DATE = 46;              // the date stands this deep under the clock, but the row starts right at the digits

export function start(): void {
  // the row is laid out below the clock, but it has no name of its own, and then nothing of the whole page is laid out
  dressNamed('FormPanelView', {
    'Stack.alignRules': (old, args, _page, part) => {
      old(...args);
      (part['id'] as Function)('sl_form_panel');
      (part['margin'] as Function)({ top: DATE });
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
