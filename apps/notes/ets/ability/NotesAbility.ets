import UIAbility from '@ohos.app.ability.UIAbility';
import window from '@ohos.window';
import type { KeyboardAvoidMode } from '@ohos.arkui.UIContext';
import { Room } from '../common/Room';
import { store } from '../model/Store';

/** KeyboardAvoidMode.RESIZE; the name itself is not there at run time. */
const RESIZE: number = 1;

export default class NotesAbility extends UIAbility {
  onWindowStageCreate(stage: window.WindowStage): void {
    store.open(this.context.filesDir);
    Room.watch(stage);
    AppStorage.setOrCreate<ResourceColor>('glassVeil', $r('app.color.veil'));
    stage.loadContent('pages/Notes', (e) => {
      if (e.code) {
        console.error(`Harbor notes: no page: ${JSON.stringify(e)}`);
        return;
      }
      stage.getMainWindowSync().getUIContext().setKeyboardAvoidMode(RESIZE as KeyboardAvoidMode);
    });
  }

  onBackground(): void {
    store.flush();
  }
}
