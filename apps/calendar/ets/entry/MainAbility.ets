import { UIAbility } from '@kit.AbilityKit';
import { window } from '@kit.ArkUI';
import { Room } from '../common/Room';

export default class MainAbility extends UIAbility {
  onWindowStageCreate(stage: window.WindowStage): void {
    Room.watch(stage);              // the room that the status bar and the three buttons need, for the page
    stage.loadContent('pages/Index', () => {
    });
  }
}
