/* How apps open and close. OpenHarmony already lets a window grow out of its icon and sink back into it; here it moves softer, a touch springy on the way
 * home, and without the blur that it lays over the moving window, the wallpaper and a card that is closed: those cost more time than anything else in a
 * picture, just while it should be smooth. */
import curves from '@native:ohos.curves';
import lazy { StartAndExitResponse, StartAndExitUtil } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/utils/StartAndExitUtil&1.0.0';
import lazy { StartAndExitVisualEffectManager } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/manager/StartAndExitVisualEffectManager&1.0.0';
import lazy { SCBScenePanelViewModel } from '@normalized:N&&&@ohos/phonebase/src/main/ets/SceneBoard/scenemanager/viewmodel/SCBScenePanelViewModel&1.0.0';
import lazy { RecentsStyleConstants } from '@normalized:N&&&@ohos/windowscene/src/main/ets/recent/constants/RecentsStyleConstants&1.0.0';
import lazy { SCBScenePanel } from '@normalized:N&&&@ohos/phonebase/src/main/ets/SceneBoard/scenemanager/SCBScenePanel&1.0.0';

export function motion(): void {
  // how long a spring takes, in seconds; the stock ones are 0.26 to 0.3
  (StartAndExitUtil as Object)['getResponse'] = (kind: number): number => kind === StartAndExitResponse.EXIT ? 0.42 : 0.36;
  const view = SCBScenePanelViewModel.prototype as Object;
  view['getTransitionOutCurve'] = () => curves.springMotion(0.42, 0.8, 0);

  const effects = StartAndExitVisualEffectManager.prototype as Object;
  effects['isMotionBlurDisable'] = () => true;
  effects['isStartExitBlurDisable'] = () => true;
  effects['isStartExitWallpaperBlurDisable'] = () => true;

  // a card closed in recent apps shrinks and fades on its way out, while the others close the gap
  (RecentsStyleConstants as Object)['FOREGROUND_BLUR_RADIUS'] = 0;
  const panel = SCBScenePanel.prototype as Object, old = panel['deleteContainerInAnimation'] as Function;
  panel['deleteContainerInAnimation'] = function (this: Object, card: Object): void {
    old.call(this, card);
    const name = card['getName']() as string;
    card['needRenderRotate']['setAngle'](0);
    card['needRenderScale']['setScaleXWithDfx'](0.8, 'harbor', 'close', name);
    card['needRenderScale']['setScaleYWithDfx'](0.8, 'harbor', 'close', name);
    card['needRenderAlpha']['setNeedRenderAlphaWithDfx'](0, 'harbor', 'close', name);
  };
}
