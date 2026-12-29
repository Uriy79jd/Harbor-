import UIAbility from '@ohos.app.ability.UIAbility';
import window from '@ohos.window';
import { Room } from '../common/Room';
import { store } from '../model/Store';

export default class EntryAbility extends UIAbility {
  onWindowStageCreate(stage: window.WindowStage): void {
    store.open(this.context);
    Room.watch(stage);
    AppStorage.setOrCreate('seen', true);
    stage.loadContent('pages/Index', (e) => {
      if (e.code) {
        console.error(`Harbor weather: no page: ${JSON.stringify(e)}`);
        return;
      }
      // the sky is behind the status bar, whatever the system's light or dark mode: its text is white
      stage.getMainWindowSync().setWindowSystemBarProperties({ statusBarContentColor: '#FFFFFF' }).catch((): void => {});
    });
  }

  onForeground(): void {
    AppStorage.setOrCreate('seen', true);
  }

  onBackground(): void {
    AppStorage.setOrCreate('seen', false);
  }
}
