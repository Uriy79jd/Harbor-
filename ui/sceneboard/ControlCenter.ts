/* The control center: every button, slider and card is a piece of glass. */
import { clear, dress, glass, nothing } from './Glass';
import { ToggleComponent } from '@normalized:N&&&@ohos/controlcentercommon/src/main/ets/toggle/view/NewToggleBaseComponent&1.0.0';
import { SliderButtonComponent } from '@normalized:N&&&@ohos/controlcentercommon/src/main/ets/sliderButton/SliderButtonComponent&1.0.0';
import MediaCardLayout from '@normalized:N&&&@ohos/controlcentercomponent/src/main/ets/com/ohos/pages/newStyle/ControlCenterMediaCardLayout&1.0.0';
import MediaCard from '@normalized:N&&&@ohos/mediacontrolcomponent/src/main/ets/default/pages/MediaCardComponent&1.0.0';
import Header from '@normalized:N&&&@ohos/controlcentercomponent/src/main/ets/com/ohos/pages/newStyle/ControlCenterHeaderLayout&1.0.0';
import { QuickToggleController } from '@normalized:N&&&@ohos/controlcentercomponent/src/main/ets/com/ohos/controller/QuickToggleController&1.0.0';

const ON = '#E60A59F7';

// what is there until a person arranges it anew
const LONG = ['mediaCard', 'wifi_ui_extension', 'bluetooth_ui_extension', 'super_device', 'focus_mode', 'sound', 'brightness', 'hotspot_tagged', 'mobile_data_tagged'];
const ROUND = ['flashlight', 'ring_mode', 'auto_rotate', 'toggle_scanner', 'share', 'air_plane', 'mobile_data', 'hotspot', 'toggle_screenshot', 'toggle_screen_recorder',
  'CastToggle', 'location', 'eye_comfort', 'dark_mode', 'nfc'];

export function controlCenter(): void {
  const first = QuickToggleController.prototype as Object;
  first['getDefaultTopToggleData'] = () => [...LONG];
  first['getDefaultQuickToggleData'] = () => [...ROUND];

  // a round button is a Stack over a Row that is only its background; a long one is a RelativeContainer
  dress('ToggleComponent', ToggleComponent, {
    'Stack.pointLight': (_old, _args, page, part) => (part['systemMaterial'] as Function)(glass(page['toggleViewData']?.['isOn'] ? ON : undefined)),
    'Stack.borderWidth': nothing,
    'Stack.borderColor': nothing,
    'Row.backgroundColor': clear,
    'Row.backgroundBrightnessInternal': nothing,
    'RelativeContainer.backgroundColor': clear,
    'RelativeContainer.backgroundBrightnessInternal': (_old, _args, _page, part) => (part['systemMaterial'] as Function)(glass()),
  });
  dress('SliderButtonComponent', SliderButtonComponent, {
    'RelativeContainer.shadow': (_old, _args, _page, part) => (part['systemMaterial'] as Function)(glass()),
    'Row.backgroundColor': clear,
    'Row.backgroundBrightnessInternal': nothing,
    'Row.backgroundEffect': nothing,
    'Row.pointLight': nothing,
  });
  dress('MediaCardLayout', MediaCardLayout, {
    'Column.pointLight': (_old, _args, _page, part) => (part['systemMaterial'] as Function)(glass()),
  });
  dress('MediaCard', MediaCard, {
    'Flex.backgroundColor': clear,
    'Flex.backgroundBrightnessInternal': nothing,
    'Column.backgroundBrightnessInternal': nothing,
    'Column.backgroundColor': clear,
  });
  dress('Header', Header, {
    'Row.backgroundColor': clear,
    'Row.backgroundBrightnessInternal': (_old, _args, _page, part) => (part['systemMaterial'] as Function)(glass()),
  });
}
