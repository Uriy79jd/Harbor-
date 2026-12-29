/* OpenHarmony's three buttons (back, home, recent apps) lie in a dock of glass. The window is the dock's width and higher than the dock, which leaves
 * the iPhone's own bar at the bottom of the screen free. Everybody else learns from that window how much room to leave. */
import AbilityStage from '@bundle:com.ohos.floatingnavigation/entry/ets/application/FloatingNavAbilityStage';
import { ThreeKeysNavigation } from '@bundle:com.ohos.floatingnavigation/entry/ets/pages/threekeysnavigation/ThreeKeysNavigation';
import { clear, dress, glass } from './Glass';

const DOCK = 48, SIDE = '100%';

try {
  dress('ThreeKeysNavigation', ThreeKeysNavigation, {
    'Stack.create': (old) => old({ alignContent: Alignment.Top }),
    'Row.height': (old, args) => old(args[0] === SIDE ? DOCK : args[0]),
    'Row.justifyContent': (old, args, _page, part) => {
      old(...args);
      (part['borderRadius'] as Function)(DOCK / 2);
      (part['systemMaterial'] as Function)(glass());
    },
    'Column.width': (old, args) => old(args[0] === SIDE ? DOCK : args[0]),
    'Column.justifyContent': (old, args, _page, part) => {
      old(...args);
      (part['borderRadius'] as Function)(DOCK / 2);
      (part['systemMaterial'] as Function)(glass());
    },
    'Button.backgroundColor': clear,
  });
  console.info('harbor: the three buttons are dressed');
} catch (e) {
  console.error(`harbor: the three buttons: ${(e as Error)?.message} ${(e as Error)?.stack}`);
}

export default AbilityStage;
