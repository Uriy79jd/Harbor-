/* Room at the edges of the screen: the status bar and the Dynamic Island above, OpenHarmony's three buttons (back, home, recents) or its swipe
 * line below, the keyboard. An app draws its background to all edges and keeps everything that is touched or read inside this.
 *   In the ability:  onWindowStageCreate: Room.watch(stage)
 *   In a page:       @StorageProp('roomTop') top: number = 0;  also roomBottom, roomKeyboard; all in vp */
import window from '@ohos.window';

/** What the three buttons take, should the system not tell: their dock and the iPhone's own bar under it (system/buttons.py). */
const BUTTONS: number = 70;

export class Room {
  static async watch(stage: window.WindowStage): Promise<void> {
    AppStorage.setOrCreate('roomTop', 44);
    AppStorage.setOrCreate('roomBottom', BUTTONS);
    AppStorage.setOrCreate('roomKeyboard', 0);
    try {
      const w: window.Window = await stage.getMainWindow();
      await w.setWindowLayoutFullScreen(true);
      Room.measure(w);
      w.on('avoidAreaChange', () => Room.measure(w));
      w.on('windowSizeChange', () => Room.measure(w));
    } catch (e) {
      console.error(`Harbor: no room measured: ${JSON.stringify(e)}`);
    }
  }

  private static measure(w: window.Window): void {
    try {
      const dense: number = w.getUIContext().vp2px(1);
      const bars: window.AvoidArea = w.getWindowAvoidArea(window.AvoidAreaType.TYPE_SYSTEM);
      const line: window.AvoidArea = w.getWindowAvoidArea(window.AvoidAreaType.TYPE_NAVIGATION_INDICATOR);
      const hole: window.AvoidArea = w.getWindowAvoidArea(window.AvoidAreaType.TYPE_CUTOUT);
      const keys: window.AvoidArea = w.getWindowAvoidArea(window.AvoidAreaType.TYPE_KEYBOARD);
      const top: number = Math.max(bars.topRect.height, hole.topRect.height) / dense;
      const bottom: number = Math.max(bars.bottomRect.height, line.bottomRect.height) / dense;
      console.info(`Harbor: room above ${top}, below ${bottom}, keyboard ${keys.bottomRect.height / dense}`);
      AppStorage.setOrCreate('roomTop', top > 0 ? top : 44);
      AppStorage.setOrCreate('roomBottom', Math.max(bottom, BUTTONS));
      AppStorage.setOrCreate('roomKeyboard', keys.bottomRect.height / dense);
    } catch (e) {
      console.error(`Harbor: no room measured: ${JSON.stringify(e)}`);
    }
  }
}
