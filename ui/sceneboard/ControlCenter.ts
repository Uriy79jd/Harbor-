/* The control center: every button, slider and card is a piece of glass. */
import { clear, dress, glass, glazed, nothing } from './Glass';
import lazy { ToggleComponent } from '@normalized:N&&&@ohos/controlcentercommon/src/main/ets/toggle/view/NewToggleBaseComponent&1.0.0';
import lazy { SliderButtonComponent } from '@normalized:N&&&@ohos/controlcentercommon/src/main/ets/sliderButton/SliderButtonComponent&1.0.0';
import lazy MediaCardLayout from '@normalized:N&&&@ohos/controlcentercomponent/src/main/ets/com/ohos/pages/newStyle/ControlCenterMediaCardLayout&1.0.0';
import lazy MediaCard from '@normalized:N&&&@ohos/mediacontrolcomponent/src/main/ets/default/pages/MediaCardComponent&1.0.0';
import lazy Header from '@normalized:N&&&@ohos/controlcentercomponent/src/main/ets/com/ohos/pages/newStyle/ControlCenterHeaderLayout&1.0.0';
import type { Rule } from './Glass';
import { topRows } from './TopRows';
import lazy Constants from '@normalized:N&&&@ohos/commonconstants/src/main/ets/constants/Constants&1.0.0';
import lazy { QuickToggleController } from '@normalized:N&&&@ohos/controlcentercomponent/src/main/ets/com/ohos/controller/QuickToggleController&1.0.0';

const ON = '#E60A59F7';

// what is there until a person arranges it anew
const LONG = ['mediaCard', 'combined_slider', 'wifi_ui_extension', 'bluetooth_ui_extension', 'dark_mode', 'focus_mode', 'hotspot_tagged', 'mobile_data_tagged'];
const MORE = ['dark_mode', 'CastToggle', 'location', 'air_plane'];      // what else may be a long button
const ROUND = ['flashlight', 'ring_mode', 'auto_rotate', 'toggle_scanner', 'share', 'air_plane', 'mobile_data', 'hotspot', 'toggle_screenshot', 'toggle_screen_recorder',
  'CastToggle', 'location', 'eye_comfort', 'nfc'];
const WHITE = '#FFFFFFFF';
const white: Rule = (old) => old(WHITE);
const whiteSymbol: Rule = (old) => old([WHITE]);

export function controlCenter(): void {
  // other names in the settings: a list that OpenHarmony wrote before this one came does not count
  const names = Constants as Object;
  names['KEY_TOGGLE_DATA'] = 'settings.control.harbor_toggles';
  names['KEY_TOP_TOGGLE_DATA'] = 'settings.control.harbor_top_toggles';
  names['KEY_QUICK_TOGGLE_DATA_EDITED'] = 'settings.control.harbor_toggles_edited';
  const first = QuickToggleController.prototype as Object;
  first['getDefaultTopToggleData'] = () => [...LONG];
  first['getDefaultQuickToggleData'] = () => [...ROUND];
  const saved = first['getQuickToggleData'] as Function;
  first['getQuickToggleData'] = function (this: Object): string[] {
    const list = saved.call(this) as string[];
    return this['quickToggleStr'] ? list : [...ROUND];         // at a first start the stock list comes from a text of its own, with WLAN and others twice
  };
  first['migrateQuickToggleData'] = (list: string[]) => list.filter((s) => s);
  const refresh = first['refreshToggleData'] as Function;
  first['refreshToggleData'] = function (this: Object, anew: boolean): Object {
    const all = this['allTopToggle'] as string[];
    MORE.forEach((s) => all.includes(s) || all.push(s));
    return refresh.call(this, anew);
  };
  topRows();
  // the moving icons (WLAN, Bluetooth, ...) are colored one stroke at a time
  const button = ToggleComponent.prototype as Object;
  button['changeLottieColor'] = function (this: Object): void {
    const color = this['colorTool']['getArrayColor']({ id: 1442844329, type: 10001, params: [], bundleName: 'com.ohos.sceneboard', moduleName: 'phone_sceneboard' });   // white
    this['iconChangeColor'](color, color);
  };

  // a round button is a Stack over a Row that is only its background; a long one is a RelativeContainer
  dress('ToggleComponent', ToggleComponent, {
    'Stack.pointLight': (_old, _args, page, part) => (part['systemMaterial'] as Function)(glass(page['toggleViewData']?.['isOn'] ? ON : undefined)),
    'Stack.borderWidth': nothing,
    'Stack.borderColor': nothing,
    'Row.backgroundColor': clear,
    'Row.backgroundBrightnessInternal': nothing,
    'RelativeContainer.backgroundColor': clear,
    'RelativeContainer.backgroundBrightnessInternal': glazed,
    'Text.fontColor': white,
    'Text.wordBreak': (old) => old(2),         // WordBreak.BREAK_WORD
    'SymbolGlyph.fontColor': whiteSymbol,
    'Image.fillColor': white,
  });
  dress('SliderButtonComponent', SliderButtonComponent, {
    'RelativeContainer.shadow': glazed,
    'Row.backgroundColor': clear,
    'Row.backgroundBrightnessInternal': nothing,
    'Row.backgroundEffect': nothing,
    'Row.pointLight': nothing,
    // how far it is pushed; its own page (isExpand) keeps OpenHarmony's colors
    'Column.backgroundColor': (old, args, page) => old(page['isExpand'] ? args[0] : '#66FFFFFF'),
    'Column.backgroundBrightnessInternal': (old, args, page) => page['isExpand'] ? old(...args) : undefined,
    'SymbolGlyph.fontColor': whiteSymbol,
    'Image.fillColor': white,
  });
  dress('MediaCardLayout', MediaCardLayout, {
    'Column.pointLight': glazed,
    'Column.backgroundColor': clear,
  });
  dress('MediaCard', MediaCard, {
    'Flex.backgroundColor': clear,
    'Flex.backgroundBrightnessInternal': nothing,
    'Column.backgroundBrightnessInternal': nothing,
    'Column.backgroundColor': clear,
    'Text.fontColor': white,
    'Marquee.fontColor': white,
    'SymbolGlyph.fontColor': whiteSymbol,
    'Image.fillColor': white,
  });
  dress('Header', Header, {
    'Row.backgroundColor': clear,
    'Row.backgroundBrightnessInternal': glazed,
  });
}
