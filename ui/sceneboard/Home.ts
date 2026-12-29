/* The home screen in HarmonyOS's manner. */
import lazy { RadiusUtil } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/utils/RadiusUtil&1.0.0';
import lazy { AppIconCommonView } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/launchericon/view/AppIconCommonView&1.0.0';
import lazy { GetLayoutInfoFromConfig } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/layoutconfig/GetLayoutInfoFromConfig&1.0.0';
import lazy { FormCommonUtil } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/utils/FormCommonUtil&1.0.0';
import PhonePresetConstants from '@normalized:N&&&@ohos/phonebase/src/main/ets/common/constants/PhonePresetConstants&1.0.0';
import { dressNamed, glazed, nothing } from './Glass';

const CORNER = 0.27;                        // of an icon's width: a rounded square, as the system's own mask for icons has it

const ABOVE_BUTTONS = 38;                   // what the dock with the three buttons takes more than the space that was below the four apps
const WIDGET = 1;

export function room(): void {              // before anything reads these
  const sizes = PhonePresetConstants as Object;
  for (const name of ['DEFAULT_DOCK_MARGIN_BOTTOM', 'DEFAULT_DOCK_MARGIN_BOTTOM_HIDE_BAR']) {
    sizes[name] = sizes[name] as number + ABOVE_BUTTONS;
  }
}

export function home(): void {
  // Widgets of the first layout have no number yet. Without this they are thrown out as broken before they are asked for.
  const first = GetLayoutInfoFromConfig.prototype as Object, complete = first['complementaryLayoutInfo'] as Function;
  first['complementaryLayoutInfo'] = function (this: Object, layout: Object): void {
    complete.call(this, layout);
    (layout?.['layoutInfo'] as Object[])?.forEach((item: Object) => {
      if (item['typeId'] === WIDGET) {
        item['cardId'] = FormCommonUtil.getCardUUID();
      }
    });
  };
  const util = RadiusUtil as Object, icon = AppIconCommonView.prototype as Object;
  const radius = util['calculateRadius'] as Function, circle = icon['getCircleIconRadius'] as Function;
  util['calculateRadius'] = (size: number, ...more: Object[]) => size > 0 ? size * CORNER : radius.call(util, size, ...more);
  icon['getCircleIconRadius'] = function (this: Object) {
    const size = this['iconSize'] as number;
    return size > 0 ? size * CORNER : circle.call(this);
  };
  // edit mode's round buttons: wallpaper, widgets, icons
  dressNamed('EditModeButtonList', { 'Row.backgroundColor': glazed, 'Row.opacity': nothing });
  dressNamed('ContractedFolder', {
    'Column.backgroundColor': (old, args, page, part) =>
      args[0] === page['layoutOsr']?.['folderBgOsr']?.['backgroundColor'] ? glazed(old, args, page, part) : old(...args),
  });
}
