import { AbilityConstant, ConfigurationConstant, Configuration, UIAbility, Want } from '@kit.AbilityKit';
import { window } from '@kit.ArkUI';
import { Room } from '../common/Room';

export default class MainAbility extends UIAbility {
  private stage: window.WindowStage | undefined = undefined;

  onCreate(want: Want, launch: AbilityConstant.LaunchParam): void {
    this.reminded(want);
  }

  onNewWant(want: Want, launch: AbilityConstant.LaunchParam): void {
    this.reminded(want);
  }

  private reminded(want?: Want): void {         // calendar://com.ohos.calendar?event_id=2&start=1798516800000&end=...
    const start = /[?&]start=(\d+)/.exec(want?.uri ?? '');
    if (start) {
      AppStorage.setOrCreate('openAt', 0);
      AppStorage.setOrCreate('openAt', Number(start[1]));
    }
  }

  onWindowStageCreate(stage: window.WindowStage): void {
    this.stage = stage;
    Room.watch(stage);              // the room that the status bar and the three buttons need, for the page
    stage.loadContent('pages/Index', () => this.bars(this.context.config.colorMode));
  }

  onConfigurationUpdate(now: Configuration): void {
    this.bars(now.colorMode);
  }

  private bars(mode?: ConfigurationConstant.ColorMode): void {     // the time and the battery, dark on our light page
    try {
      const ink = mode === ConfigurationConstant.ColorMode.COLOR_MODE_DARK ? '#FFFFFF' : '#10131A';
      this.stage?.getMainWindowSync().setWindowSystemBarProperties({ statusBarContentColor: ink, navigationBarContentColor: ink });
    } catch (e) {
      console.error('HarborCalendar', `bars: ${JSON.stringify(e)}`);
    }
  }
}
