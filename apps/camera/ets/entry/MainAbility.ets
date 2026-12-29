import { ConfigurationConstant, UIAbility } from '@kit.AbilityKit';
import { window } from '@kit.ArkUI';
import { Room } from '../common/Room';
import { engine } from '../model/Engine';

export default class MainAbility extends UIAbility {
  onWindowStageCreate(stage: window.WindowStage): void {
    engine.context = this.context;
    this.context.getApplicationContext().setColorMode(ConfigurationConstant.ColorMode.COLOR_MODE_DARK);       // it stands on the camera's picture
    Room.watch(stage);
    stage.loadContent('pages/Index', (e) => {
      if (e.code) {
        console.error(`camera: no page: ${e.code} ${e.message}`);
      }
    });
    stage.getMainWindow().then((w: window.Window) => {
      w.setWindowSystemBarProperties({ statusBarContentColor: '#FFFFFF', navigationBarContentColor: '#FFFFFF' });
      w.setWindowKeepScreenOn(true);
    }).catch((e: Error) => console.error(`camera: the window: ${e.message}`));
  }

  onForeground(): void {
    engine.show(true);
  }

  onBackground(): void {
    engine.show(false);
  }

  onWindowStageDestroy(): void {
    engine.show(false);
  }
}
