// The room that the system's own bars take: the clock and the Dynamic Island above, the three buttons (or OpenHarmony's line for gestures) below,
// and the keyboard. Everything of the browser stays inside.
import { window } from '@kit.ArkUI';
import { say } from './Store';

const BUTTONS = 70;                 // the dock of the three buttons and the iPhone's own bar under it (system/buttons.py); the system tells apps only 28

@ObservedV2
export class Screen {
  @Trace top: number = 44;
  @Trace bottom: number = BUTTONS;        // the buttons, and nothing of the keyboard
  @Trace night: boolean = false;    // the system's dark look
  @Trace keyboard: number = 0;      // from the lower edge of the screen, 0 while there is none
  private shown: window.Window | undefined = undefined;
  private system: number = 0;
  private line: number = 0;
  private dock: number = 0;
  private bar: number = 0;
  private island: number = 0;

  async follow(w: window.Window): Promise<void> {
    this.shown = w;
    try {
      await w.setWindowLayoutFullScreen(true);
    } catch (e) {
      say('no full screen: ' + JSON.stringify(e));
    }
    const kinds: window.AvoidAreaType[] = [window.AvoidAreaType.TYPE_SYSTEM, window.AvoidAreaType.TYPE_CUTOUT, window.AvoidAreaType.TYPE_KEYBOARD,
      window.AvoidAreaType.TYPE_NAVIGATION_INDICATOR, window.AvoidAreaType.TYPE_FLOAT_NAVIGATION];
    for (const kind of kinds) {
      try {
        this.take(kind, w.getWindowAvoidArea(kind));
      } catch (e) {
        say('no room known of kind ' + kind);
      }
    }
    w.on('avoidAreaChange', (change: window.AvoidAreaOptions) => this.take(change.type, change.area));
  }

  private take(kind: window.AvoidAreaType, area: window.AvoidArea): void {
    const ui = this.shown?.getUIContext();
    if (!ui) {
      return;
    }
    const above = ui.px2vp(area.topRect.height), below = ui.px2vp(area.bottomRect.height);
    switch (kind) {
      case window.AvoidAreaType.TYPE_SYSTEM:
        this.bar = above;
        this.system = below;
        break;
      case window.AvoidAreaType.TYPE_CUTOUT:
        this.island = above;
        break;
      case window.AvoidAreaType.TYPE_KEYBOARD:
        this.keyboard = below;
        break;
      case window.AvoidAreaType.TYPE_NAVIGATION_INDICATOR:
        this.line = below;
        break;
      case window.AvoidAreaType.TYPE_FLOAT_NAVIGATION:
        this.dock = below;
        break;
      default:
        return;
    }
    this.top = Math.max(this.bar, this.island);
    this.bottom = Math.max(this.system, this.line, this.dock, BUTTONS);
    say(`room: above ${this.top}, below ${this.bottom} (system ${this.system}, line ${this.line}, dock ${this.dock}), keyboard ${this.keyboard}`);
  }

  /** Light or dark clock and icons, by what is behind them. */
  icons(light: boolean): void {
    this.shown?.setWindowSystemBarProperties({ statusBarContentColor: light ? '#FFFFFF' : '#000000' }).catch(() => {
    });
  }

  bars(visible: boolean): void {
    this.shown?.setWindowSystemBarEnable(visible ? ['status', 'navigation'] : []).catch(() => {
    });
  }
}

export const screen: Screen = new Screen();
