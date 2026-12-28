import { UIAbility } from '@kit.AbilityKit';
import { window } from '@kit.ArkUI';
import { display } from '@kit.ArkUI';

// The page draws under the status bar and the three buttons; how much of its top and bottom they cover is in AppStorage, for the page to keep free.
const COVERS: window.AvoidAreaType[] = [window.AvoidAreaType.TYPE_SYSTEM, window.AvoidAreaType.TYPE_CUTOUT, window.AvoidAreaType.TYPE_NAVIGATION_INDICATOR,
  window.AvoidAreaType.TYPE_FLOAT_NAVIGATION];
const BUTTONS: number = 48;     // the height of the three buttons (system/buttons.py), kept free also where the system does not report them

export default class MainAbility extends UIAbility {
  onWindowStageCreate(stage: window.WindowStage): void {
    AppStorage.setOrCreate('top', 44);
    AppStorage.setOrCreate('bottom', BUTTONS);
    stage.loadContent('pages/Index', () => {
      try {
        const w = stage.getMainWindowSync();
        w.setWindowLayoutFullScreen(true).catch(() => {
        });
        this.measure(w);
        w.on('avoidAreaChange', () => this.measure(w));
      } catch (e) {
        console.error('HarborCalendar', `window: ${JSON.stringify(e)}`);
      }
    });
  }

  private measure(w: window.Window): void {
    let top = 0, bottom = 0;
    for (const t of COVERS) {
      try {
        const a = w.getWindowAvoidArea(t);
        top = Math.max(top, a.topRect.height);
        bottom = Math.max(bottom, a.bottomRect.height);
      } catch (e) {
        // this system does not know the kind
      }
    }
    const scale = display.getDefaultDisplaySync().densityPixels;
    AppStorage.setOrCreate('top', Math.max(top / scale, 24));
    AppStorage.setOrCreate('bottom', Math.max(bottom / scale, BUTTONS));
  }
}
