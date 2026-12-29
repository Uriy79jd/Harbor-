/* The home screen in HarmonyOS's manner. */
import { RadiusUtil } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/utils/RadiusUtil&1.0.0';
import { AppIconCommonView } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/launchericon/view/AppIconCommonView&1.0.0';
import { dressNamed, glazed, nothing } from './Glass';

const CORNER = 0.27;                        // of an icon's width: a rounded square, as the system's own mask for icons has it

export function home(): void {
  const util = RadiusUtil as Object, icon = AppIconCommonView.prototype as Object;
  const radius = util['calculateRadius'] as Function, circle = icon['getCircleIconRadius'] as Function;
  util['calculateRadius'] = (size: number, ...more: Object[]) => size > 0 ? size * CORNER : radius.call(util, size, ...more);
  icon['getCircleIconRadius'] = function (this: Object) {
    const size = this['iconSize'] as number;
    return size > 0 ? size * CORNER : circle.call(this);
  };
  // edit mode's round buttons: wallpaper, widgets, icons
  dressNamed('EditModeButtonList', { 'Row.backgroundColor': glazed, 'Row.opacity': nothing });
}
