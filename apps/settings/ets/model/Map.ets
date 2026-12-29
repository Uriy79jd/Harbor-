/* What there is to set, for the first page and for the search. A page named "stock:x" is one of OpenHarmony's own that is not remade. */
export interface Item {
  title: string
  icon: Resource
  tint: string
  page: string
  words: string
}

function entry(title: string, icon: Resource, tint: string, page: string, words: string): Item {
  return { title: title, icon: icon, tint: tint, page: page, words: words }
}

const BLUE = '#0A84FF', GREEN = '#30B65A', ORANGE = '#FF8A1F', RED = '#FF453A', PURPLE = '#8E5CF6', GREY = '#7B8494', TEAL = '#16A9B8', PINK = '#F2528D'

/* Only for a phone in developer mode; the stock app does not open it otherwise. */
export const DEVELOPING = 'stock:developer_options_settings'

export const GROUPS: Item[][] = [
  [
    entry('Internet', $r('sys.symbol.wifi'), BLUE, 'internet', 'wlan wi-fi network connection ip address online'),
    entry('Bluetooth', $r('sys.symbol.bluetooth'), BLUE, 'bluetooth', 'devices nearby name pair')
  ],
  [
    entry('Home screen & navigation', $r('sys.symbol.house_fill'), PURPLE, 'home', 'three buttons gestures back recent wallpaper theme'),
    entry('Display & text', $r('sys.symbol.sun_max_fill'), ORANGE, 'display', 'brightness dark mode text size bold sleep screen off font'),
    entry('Sound & vibration', $r('sys.symbol.speaker_wave_2_fill'), PINK, 'sound', 'volume ring silent media alarm ringtone'),
    entry('Notifications', $r('sys.symbol.bell_fill'), RED, 'notifications', 'alerts apps badges')
  ],
  [
    entry('Apps', $r('sys.symbol.square_grid_2x2'), TEAL, 'apps', 'uninstall permissions cache force stop default'),
    entry('Storage', $r('sys.symbol.storagebox'), GREY, 'storage', 'space free memory full'),
    entry('Battery', $r('sys.symbol.battery_fill'), GREEN, 'battery', 'power saving charge')
  ],
  [
    entry('Date & time', $r('sys.symbol.clock'), ORANGE, 'time', '24-hour time zone clock'),
    entry('Language & region', $r('sys.symbol.character'), BLUE, 'language', 'country translate'),
    entry('Keyboard & input', $r('sys.symbol.keyboard'), GREY, 'stock:set_input', 'typing input method'),
    entry('Accessibility', $r('sys.symbol.visual_accessibility'), BLUE, 'accessibility', 'contrast invert colors animation mono audio blind')
  ],
  [
    entry('Screen lock & passcode', $r('sys.symbol.lock_fill'), GREEN, 'stock:biometrics_and_password_settings', 'password pin unlock security'),
    entry('Privacy & security', $r('sys.symbol.checkmark_shield_fill'), BLUE, 'stock:privacy_settings', 'location permission certificates'),
    entry('Developer options', $r('sys.symbol.hammer_fill'), GREY, DEVELOPING, 'usb debugging'),
    entry('Reset', $r('sys.symbol.arrow_counterclockwise'), RED, 'stock:reset_settings', 'restore factory erase')
  ]
]

export const ABOUT: Item = entry('About this phone', $r('sys.symbol.info_circle_fill'), GREY, 'about', 'version kernel model openharmony harbor')

/* The addresses other apps use for pages of Settings. */
const KNOWN: Record<string, string> = {
  'wifi_entry': 'internet', 'network_settings': 'internet', 'wifi_menu': 'internet', 'bluetooth_entry': 'bluetooth', 'volume_settings': 'sound',
  'systemui_notification_settings': 'notifications', 'about_device': 'about', 'date_and_time': 'time', 'accessibility_feature': 'accessibility',
  'display_settings': 'display', 'storage_settings': 'storage', 'application_info_entry': 'apps', 'ai_bar_settings': 'home',
  'settings://storage_manager': 'storage', 'settings://battery': 'battery', 'settings:': '', 'settings://': ''
}

export function pageOf(uri: string): string {
  const page: string | undefined = KNOWN[uri]
  return page === undefined ? `stock:${uri}` : page
}

export function find(text: string): Item[] {
  const parts = text.toLowerCase().split(' ').filter(p => p.length > 0)
  const all: Item[] = []
  GROUPS.forEach(g => g.forEach(e => { all.push(e) }))
  all.push(ABOUT)
  return all.filter(e => parts.every(p => ` ${e.title} ${e.words}`.toLowerCase().includes(` ${p}`)))
}
