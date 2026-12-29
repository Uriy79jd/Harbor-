import { Configuration, ConfigurationConstant, UIAbility } from '@kit.AbilityKit';
import { window } from '@kit.ArkUI';
import { Room } from '../common/Room';

export default class MainAbility extends UIAbility {
  onCreate(): void {
    this.context.getApplicationContext().setColorMode(ConfigurationConstant.ColorMode.COLOR_MODE_NOT_SET);
    this.look(this.context.config);
  }

  onConfigurationUpdate(config: Configuration): void {
    this.look(config);
  }

  private look(config: Configuration): void {
    AppStorage.setOrCreate('dark', config.colorMode === ConfigurationConstant.ColorMode.COLOR_MODE_DARK);
  }

  onWindowStageCreate(stage: window.WindowStage): void {
    stage.getMainWindowSync().setWindowLayoutFullScreen(true).catch(() => {});
    stage.loadContent('pages/Index').then(() => Room.watch(stage)).catch(() => {});
  }
}
