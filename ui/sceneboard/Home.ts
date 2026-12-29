/* The home screen in HarmonyOS's manner. */
import lazy { RadiusUtil } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/utils/RadiusUtil&1.0.0';
import lazy { AppIconCommonView } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/launchericon/view/AppIconCommonView&1.0.0';
import lazy { GetLayoutInfoFromConfig } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/layoutconfig/GetLayoutInfoFromConfig&1.0.0';
import lazy { FormCommonUtil } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/utils/FormCommonUtil&1.0.0';
import PhonePresetConstants from '@normalized:N&&&@ohos/phonebase/src/main/ets/common/constants/PhonePresetConstants&1.0.0';
import settings from '@ohos:settings';
import lazy { NaviBarSettingsDataMgr } from '@normalized:N&&&@ohos/phonebase/src/main/ets/SceneBoard/naviBar/settings/preference/NaviBarSettingsDataMgr&1.0.0';
import lazy { GlobalContext } from '@normalized:N&&&@ohos/frameworkwrapper/src/main/ets/TsIndex&1.0.0';
import lazy { PageDesktopLayoutConfig } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/layoutconfig/PageDesktopLayoutConfig&1.0.0';
import lazy { LaunchLayoutCacheManager } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/cache/layout/LaunchLayoutCacheManager&1.0.0';
import lazy { DesktopMode } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/constants/CommonConstants&1.0.0';
import lazy { HiEditModeDataEnterType } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/editmode/hisysevent/HiEditModeData&1.0.0';
import lazy { editModeGuideManager } from '@normalized:N&&&@ohos/pagedesktop/src/main/ets/default/common/EditModeGuideManager&1.0.0';
import lazy { editModeManager } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/editmode/model/EditModeManager&1.0.0';
import lazy { SCBSceneSessionManager } from '@normalized:N&&&@ohos/windowscene/src/main/ets/scene/session/SCBSceneSessionManager&1.0.0';
import lazy { FormCenterViewManager } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/manager/FormCenterViewManager&1.0.0';
import lazy { FloatingNavigationManager } from '@normalized:N&&&@ohos/phonebase/src/main/ets/SceneBoard/naviBar/proxy/FloatingNavigationManager&1.0.0';
import lazy FormStyle from '@normalized:N&&&@ohos/form/src/main/ets/default/common/constants/FormStyleConstants&1.0.0';
import { dressNamed, glazed, nothing } from './Glass';
import type { Rule } from './Glass';
const CORNER = 0.27;                        // of an icon's width: a rounded square, as the system's own mask for icons has it

const ABOVE_BUTTONS = 38;                   // what the dock with the three buttons takes more than the space that was below the four apps
const DOCK_WINDOW = 70;                     // the window of the three buttons: their dock and the iPhone's own bar under it
const WIDGET = 1, FOLDER = 20, BUTTONS = 50;      // kind of item; corner of a large folder; what the three buttons take from the lower edge of a panel

export function room(): void {              // before anything reads these
  const sizes = PhonePresetConstants as Object;
  for (const name of ['DEFAULT_DOCK_MARGIN_BOTTOM', 'DEFAULT_DOCK_MARGIN_BOTTOM_HIDE_BAR']) {
    sizes[name] = sizes[name] as number + ABOVE_BUTTONS;
  }
}

/** What fills in an item of the layout from its app also gives a widget the app's own ability, which has no widgets. The layout's stays. */
function keepWidgets(of: Object, name: string): void {
  const fill = of[name] as Function;
  of[name] = function (this: Object, item: Object, ...more: Object[]) {
    const widget = item?.['typeId'] === WIDGET, ability = item?.['abilityName'], module = item?.['moduleName'];
    const r = fill.call(this, item, ...more);
    if (widget && ability) {
      item['abilityName'] = ability;
      item['moduleName'] = module;
    }
    return r;
  };
}

export function home(): void {
  keepWidgets(PageDesktopLayoutConfig.prototype as Object, 'complementAppInfo');
  keepWidgets(PageDesktopLayoutConfig.prototype as Object, 'filterLayoutItem');
  keepWidgets(LaunchLayoutCacheManager.prototype as Object, 'updateLayoutInfoByAppInfo');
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
  // OpenHarmony opens the edit mode only for two fingers that close; a long press on a free place shows a hint about that, once. Here it opens it too.
  const hint = editModeGuideManager as Object;
  hint['openEditModeGuideBySwipe'] = (): void => {};
  hint['openEditModeGuideByLongClick'] = (): void => {
    if (!editModeManager['isInEditMode']()) {
      editModeManager['changeDesktopMode'](DesktopMode.EDIT_MODE, HiEditModeDataEnterType.ENTER_PINCH);
    }
  };
  // edit mode's round buttons: wallpaper, widgets, icons. Their names would touch the dock of the three buttons.
  dressNamed('EditModeButtonList', {
    'Row.backgroundColor': glazed,
    'Row.opacity': nothing,
  });
  dressNamed('EditModeButtonDock', { 'Stack.translate': (old, args) => old({ y: ((args[0] as Object)['y'] as number) - 14 }) });
  // "Add to home screen" and what lies above it
  const form = FormStyle as Object;
  ['FORM_MGR_ADD_TO_DESKTOP_BUTTON_BOTTOM_MARGIN', 'FORM_ADD_BUTTON_BOTTOM_MARGIN', 'FORM_SWIPER_FORMS_BOTTOM_HEIGHT', 'FORM_SWIPER_TWO_BUTTON_AREA_HEIGHT',
    'FORM_EDIT_VIEW_BUTTON_MARGIN_BOTTOM'].forEach((name) => { form[name] = (form[name] as number) + BUTTONS; });
  const rounded: Rule = (old, args) => old(typeof args[0] === 'number' ? Math.min(args[0] as number, FOLDER) : args[0]);     // like a widget, not a circle
  dressNamed('ContractedFolder', {
    'Column.backgroundColor': (old, args, page, part) =>
      args[0] === page['layoutOsr']?.['folderBgOsr']?.['backgroundColor'] ? glazed(old, args, page, part) : old(...args),
    'Column.borderRadius': rounded,
    'Stack.borderRadius': rounded,
    'Image.borderRadius': rounded,
  });
}

/* The three buttons are white over the home screen and dark over an app. The widget center is a light panel over the home screen: dark there too. */
function darkButtons(): void {
  const forms = FormCenterViewManager.prototype as Object;
  const tell = (me: Object): void => {
    const bar = (FloatingNavigationManager as Object)['getInstance']() as Object;
    bar['sendFloatingNavIsInApp'](!!me['isFormCenterViewShowing']() || !!me['isFormManagerViewShowing']() || !!bar['isInAppStatus']());
  };
  for (const name of ['openFormCenterView', 'openFormManagerView', 'closeFormCenterView', 'closeFormManagerView', 'hideFormCenterView']) {
    const old = forms[name] as Function;
    forms[name] = function (this: Object, ...args: Object[]): Object {
      const answer: Object = old.apply(this, args);
      setTimeout(() => tell(this), 200);
      return answer;
    };
  }
}

/* Every app learns from the system how much of its lower edge is taken. OpenHarmony tells it the height of the swipe line, 28, also while the three
 * buttons stand there; with them it is their dock's window now (system/buttons.py). On its side the dock is at the right, and nothing changes. */
function roomForButtons(): void {
  const windows = SCBSceneSessionManager.prototype as Object, bar = FloatingNavigationManager.prototype as Object;
  const higher = (area: Object): Object => {
    const on = !!(FloatingNavigationManager as Object)['getInstance']()['getSwitchStatus']();
    if (!on || !area || (area['left'] as number) + (area['right'] as number) > (area['bottom'] as number)) {
      return area;
    }
    return { ...area, top: Math.min(area['top'] as number, (area['bottom'] as number) - Math.round(vp2px(DOCK_WINDOW))) } as Object;
  };
  const show = windows['notifyAINavigationBarShowStatus'] as Function, next = windows['notifyNextAINavigationBarRectInfo'] as Function;
  let again: (() => void) | undefined;
  windows['notifyAINavigationBarShowStatus'] = function (this: Object, visible: boolean, area: Object, screen: number): void {
    again = () => show.call(this, visible, higher(area), screen);
    again();
  };
  windows['notifyNextAINavigationBarRectInfo'] = function (this: Object, screen: number, one: Object, other: Object): void {
    next.call(this, screen, higher(one), higher(other));
  };
  const change = bar['setSwitchStatus'] as Function;
  bar['setSwitchStatus'] = function (this: Object, on: boolean): void {
    change.call(this, on);
    again?.();
  };
}

/* The three buttons, chosen once and by OpenHarmony's own means: what harbor_settle writes into the settings from outside is sometimes not seen, when it
 * comes just as the settings are first opened. What is chosen later in Settings stays. */
export function buttons(): void {
  darkButtons();
  roomForButtons();
  const type = NaviBarSettingsDataMgr.prototype as Object, old = type['initData'] as Function, read = type['getValueSync'] as Function;
  let chosen = false;         // just written: the settings service may answer the next question from before that
  type['getValueSync'] = function (this: Object, key: string, ...rest: Object[]): string {
    const value = read.call(this, key, ...rest) as string;
    if (chosen && key === 'floatingNavigation') {
      chosen = false;
      return '0';
    }
    return value;
  };
  type['initData'] = function (this: Object, ...args: Object[]): Object {
    try {
      const at = GlobalContext.getContext(), where = settings.domainName.USER_PROPERTY;
      if (settings.getValueSync(at, 'harbor_buttons', '', where) !== '1') {
        settings.setValueSync(at, 'floatingNavigation', '0', where);
        settings.setValueSync(at, 'harbor_buttons', '1', where);
        chosen = true;
      }
    } catch (e) {
      console.error(`harbor: the three buttons: ${(e as Error)?.message}`);
    }
    return old.apply(this, args);
  };
}
