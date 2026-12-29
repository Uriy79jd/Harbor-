/* OpenHarmony's three buttons (back, home, recent apps) lie in a dock of glass. The window is the dock's width and higher than the dock, which leaves
 * the iPhone's own bar at the bottom of the screen free. Everybody else learns from that window how much room to leave. */
import AbilityStage from '@bundle:com.ohos.floatingnavigation/entry/ets/application/FloatingNavAbilityStage';
import { clear, dressNamed, glass } from './Glass';

const DOCK = 48;

try {
  // by its name: OpenHarmony loads the page anew for its window, so what an import gives here is not what is drawn
  dressNamed('ThreeKeysNavigation', {
    'Stack.create': (old) => old({ alignContent: Alignment.Top }),
    'Row.justifyContent': (old, args, _page, part) => {
      old(...args);
      (part['height'] as Function)(DOCK);
      (part['borderRadius'] as Function)(DOCK / 2);
      (part['systemMaterial'] as Function)(glass());
    },
    'Column.justifyContent': (old, args, _page, part) => {
      old(...args);
      (part['width'] as Function)(DOCK);
      (part['borderRadius'] as Function)(DOCK / 2);
      (part['systemMaterial'] as Function)(glass());
    },
    'Button.height': (old, args, page) => old(args[0] === page['viewData']['singleKeyWidth'] ? args[0] : DOCK),      // or they hang out below the dock
    'Button.backgroundColor': clear,
  });
  console.warn('harbor: the three buttons are dressed');
} catch (e) {
  console.error(`harbor: the three buttons: ${(e as Error)?.message} ${(e as Error)?.stack}`);
}

export default AbilityStage;
