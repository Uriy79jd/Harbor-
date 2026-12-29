import { ConfigurationConstant, Configuration, UIAbility } from '@kit.AbilityKit';
import { window } from '@kit.ArkUI';
import { Room } from '../common/Room';

export default class MainAbility extends UIAbility {
  private stage: window.WindowStage | undefined = undefined;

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
