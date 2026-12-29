/* Harbor's wallpapers behind OpenHarmony's home and lock screen. Each has a still version, which becomes the system's own wallpaper, and a live one:
 * native/ draws it into a layer above that picture, and it moves with the fingers on the screen (the system's input monitor tells them, so that the home
 * screen gets them too). It is drawn only while the home or lock screen shows, and rests when nobody touches it for a while. */
import fs from '@ohos:file.fs';
import image from '@ohos:multimedia.image';
import inputMonitor from '@ohos:multimodalInput.inputMonitor';
import systemWallpaper from '@ohos:wallpaper';
import commonEventManager from '@ohos:commonEventManager';
import { NodeController, typeNode } from '@ohos:arkui.node';
import wall from '@normalized:Y&&&libharborwall.so&';
import lazy { DesktopWallpaper } from '@normalized:N&&&@ohos/wallpapercomponent/src/main/ets/wallpaper/view/DesktopWallpaper&1.0.0';
import lazy { TsSceneBoardStateListenerManager } from '@normalized:N&&&@ohos/wallpapercomponent/src/main/ets/themeassistant/TsSceneBoardStateListenerManager&1.0.0';
import lazy { StateType } from '@normalized:N&&&@ohos/frameworkwrapper/src/main/ets/manager/fsm/SceneBoardStateConfig&1.0.0';
import lazy { DesktopWallpaperState } from '@normalized:N&&&@ohos/wallpapercomponent/src/main/ets/wallpaper/viewmodel/DesktopWallpaperState&1.0.0';
import lazy { SCBWallpaper } from '@normalized:N&&&@ohos/phonebase/src/main/ets/SceneBoard/systemscene/SCBWallpaper&1.0.0';
import lazy { SCBDesktop } from '@normalized:N&&&@ohos/phonebase/src/main/ets/SceneBoard/systemscene/SCBDesktop&1.0.0';
import lazy { EditModeDockViewModel } from '@normalized:N&&&@ohos/desktopedit/src/main/ets/default/viewmodel/EditModeDockViewModel&1.0.0';
import lazy { editModeManager } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/editmode/model/EditModeManager&1.0.0';
import lazy { DesktopMode } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/constants/CommonConstants&1.0.0';
import lazy { HiEditModeDataExitType } from '@normalized:N&&&@ohos/launchercommon/src/main/ets/editmode/hisysevent/HiEditModeData&1.0.0';
import { Picker } from './Picker';

export const FOLDER = '/system/etc/harbor/wallpapers';
const CURRENT = '/data/storage/el2/base/haps/themecomponent/files';
export const NAMES = ['tide', 'ember', 'lagoon', 'drift', 'nebula', 'monsoon'];
export interface Choice { name: string; live: boolean }      // name '': the system's own wallpaper, whatever it is

const say = (text: string): void => console.warn(`harbor: wallpaper: ${text}`);
const complain = (what: string) => (e: Object): void => console.error(`harbor: wallpaper: ${what}: ${e?.['code'] ?? ''} ${e?.['message'] ?? e}`);

let choice: Choice = { name: '', live: false };
let context: Object | undefined, screen: Object | undefined;  // of the page that draws the wallpaper
let icons: Object | undefined;                                // how much of the home screen's icons one sees: none while the picker is open
const picker = new Picker((open) => screen?.['animateTo']({ duration: 250 }, () => icons?.['set'](open ? 0 : 1)));
let layer: Object | undefined, stage: Object | undefined;     // the XComponent's node, and the one that holds it
let surface = false, watching = false, homeShows = true, locked = false, turn = 0;

/* ---- what is chosen ---- */
const note = (): string => `${context?.['filesDir']}/harbor_wallpaper.json`;
function remember(): void {
  try {
    const file = fs.openSync(note(), fs.OpenMode.CREATE | fs.OpenMode.READ_WRITE | fs.OpenMode.TRUNC);
    fs.writeSync(file.fd, JSON.stringify(choice));
    fs.closeSync(file);
  } catch (e) {
    complain('cannot be remembered')(e as Object);
  }
}
function recall(): void {
  try {
    if (fs.accessSync(note())) {
      const was = JSON.parse(fs.readTextSync(note())) as Choice;
      choice = { name: NAMES.includes(was.name) ? was.name : '', live: was.live === true };
    }
  } catch (e) {
    complain('what was chosen cannot be read')(e as Object);
  }
}
export const chosen = (): Choice => choice;

/* ---- pictures ---- */
async function decode(path: string): Promise<Object> {
  const source = image.createImageSource(path);
  try {
    return await source.createPixelMap({ desiredPixelFormat: image.PixelMapFormat.RGBA_8888, editable: false });
  } finally {
    source.release();
  }
}
async function give(which: number, path: string): Promise<void> {
  const map = await decode(path), about = await map['getImageInfo']() as Object;
  const bytes = new ArrayBuffer(map['getPixelBytesNumber']());
  await map['readPixelsToBuffer'](bytes);
  wall.picture(which, about['size']['width'], about['size']['height'], bytes, about['alphaType'] === image.AlphaType.PREMUL);
  map['release']();
}

/* ---- the live version ---- */
class Surface extends XComponentController {
  onSurfaceCreated(id: string): void {
    surface = true;
    wall.open(id);
    play().catch(complain('the live version does not start'));
  }
  onSurfaceChanged(_id: string, r: Object): void {
    wall.size(r['surfaceWidth'], r['surfaceHeight']);
  }
  onSurfaceDestroyed(_id: string): void {
    surface = false;
    wall.close();
  }
}
async function play(): Promise<void> {
  const me = ++turn, name = choice.name, folder = `${FOLDER}/${name}`;
  if (!surface || !name || !choice.live) {
    return;
  }
  const about = JSON.parse(fs.readTextSync(`${folder}/about.json`)) as Object, layers = about['layers'] as number[][];
  await give(0, `${folder}/ground.jpg`);
  for (let i = 0; i < layers.length; i++) {
    await give(i + 1, `${folder}/${i + 1}.webp`);
    if (me !== turn) {
      return;                                 // another one has been chosen in the meantime
    }
  }
  if (about['kind'] === 'sand') {
    await give(4, `${folder}/gust.png`);
  }
  if (me !== turn) {
    return;
  }
  const flat = (rows?: number[][]): number[] => ([] as number[]).concat(...(rows ?? []));
  wall.play(about['kind'] === 'glass', layers.length, flat(layers), flat(about['discs']), about['wind'] ?? [], about['grains'] ?? []);
  wall.wake(1);
  attend();
  appear(me, 0);
}
/* The layer shows once the first picture is on it; until then, and if none comes, the still version is what one sees. */
function appear(me: number, tries: number): void {
  if (me !== turn || tries > 400) {
    return;
  }
  if (wall.pictures() > 1) {
    say(`${choice.name} moves: ${wall.about()}`);
    screen?.['animateTo']({ duration: 400 }, () => layer?.['attribute']['opacity'](1));
  } else {
    setTimeout(() => appear(me, tries + 1), 50);
  }
}
/* Draws and listens only while there is something to see. */
const fingers = (e: Object): boolean => {
  const kind = e['action'] as number, t = (e['touch'] ?? e['touches']?.[0]) as Object;      // 0 cancel, 1 down, 2 move, 3 up
  const first = e['touches']?.['length'] <= 1 || kind === 2;
  if (t && first) {
    wall.touch(t['screenX'], t['screenY'], kind === 1 || kind === 2);
  }
  return false;
};
function attend(): void {
  const yes = homeShows && !locked && choice.live && surface;
  wall.run(yes);
  if (yes !== watching) {
    watching = yes;
    say(yes ? 'it moves' : 'it rests');
    try {
      if (yes) {
        inputMonitor.on('touch', fingers);
      } else {
        inputMonitor.off('touch', fingers);
      }
    } catch (e) {
      complain('touches')(e as Object);
    }
  }
}

/* ---- the layer behind home and lock screen ---- */
class Behind extends NodeController {
  makeNode(ui: Object): Object {
    screen = ui;
    stage = typeNode.createNode(ui, 'Stack');
    stage['initialize']();
    stage['attribute']['width']('100%')['height']('100%')['hitTestBehavior'](HitTestMode.None);
    refresh();
    return stage as Object;
  }
}
/* The XComponent is there only for a live version: its pictures take memory. It has a surface of its own: as a TEXTURE it stands still after five pictures
 * here, because the home screen's process never hears that the system is done with them. */
function refresh(): void {
  if (choice.name && choice.live && !layer) {
    layer = typeNode.createNode(screen, 'XComponent', { type: XComponentType.SURFACE, controller: new Surface() });
    layer['attribute']['width']('100%')['height']('100%')['opacity'](0)['hitTestBehavior'](HitTestMode.None);
    stage?.['appendChild'](layer);
  } else if (!(choice.name && choice.live) && layer) {
    turn++;
    stage?.['removeChild'](layer);
    layer['dispose']?.();
    layer = undefined;
  } else if (layer) {
    play().catch(complain('the live version does not start'));
  }
  attend();
}

let writing = 0, last: Promise<void> = Promise.resolve();
export async function choose(name: string, live: boolean): Promise<void> {
  const other = name !== choice.name;
  choice = { name: name, live: live };
  remember();
  if (live) {
    refresh();                                // what moved before goes on until the new one is ready
  }
  if (other) {
    writing++;
    last = last.then(() => settle(name)).catch(complain(`${name} cannot be the system's`));      // one after the other, however fast one taps
    await last;
    writing--;
  }
  if (!live && !choice.live) {
    refresh();
  }
}
async function settle(name: string): Promise<void> {
  if (name === choice.name) {
    // OpenHarmony's own picker leaves the picture there, and home, lock screen and status bar take it from there when they hear of it
    if (!fs.accessSync(CURRENT)) {
      fs.mkdirSync(CURRENT, true);
    }
    for (const where of ['lock', 'unlock']) {
      await fs.copyFile(`${FOLDER}/${name}/still.jpg`, `${CURRENT}/wallpaper_${where}_image.webp`);
    }
    commonEventManager.publish('ts.event.theme.change', (e: Object) => e?.['code'] && complain('nobody hears of the new picture')(e));
    // the wallpaper service's picture is the one they take when that place cannot be read yet, and the one that apps get
    const still = await decode(`${FOLDER}/${name}/still.jpg`);
    for (const where of [systemWallpaper.WallpaperType.WALLPAPER_SYSTEM, systemWallpaper.WallpaperType.WALLPAPER_LOCKSCREEN]) {
      await systemWallpaper.setImage(still, where);
    }
    still['release']();
    say(`${name} is the system's wallpaper`);
  }
}

/* Opens the picker over the home screen, which leaves edit mode for it. more: what OpenHarmony itself would have opened. */
export function openPicker(more?: () => void): void {
  if (editModeManager.isInEditMode()) {       // edit mode blurs what is behind it, and that is what one wants to see now
    editModeManager.changeDesktopMode(DesktopMode.NORMAL_MODE, HiEditModeDataExitType.EXIT_PINCH);
  }
  picker.open(more);
}

function after(type: Object, name: string, then: (me: Object) => void): void {
  const old = type[name] as Function;
  type[name] = function (this: Object, ...args: Object[]): Object {
    const answer: Object = old.apply(this, args);
    try {
      then(this);
    } catch (e) {
      complain(name)(e as Object);
    }
    return answer;
  };
}

/* Puts a node over (or, for the wallpaper, into) what a page of the home screen draws. Fingers go through it, except where it has something of its own. */
function cover(type: Object, node: () => Object | undefined, see?: (page: Object) => number): void {
  const page = type['prototype'] as Object, draw = page['initialRender'] as Function;
  page['initialRender'] = function (this: Object): void {
    const ours = node.call(this) as Object | undefined;
    if (!ours) {
      draw.call(this);
      return;
    }
    this['observeComponentCreation2'](() => {
      Stack.create();
      Stack.width('100%');
      Stack.height('100%');
    }, Stack);
    if (see) {
      this['observeComponentCreation2'](() => {
        Stack.create();
        Stack.width('100%');
        Stack.height('100%');
        Stack.opacity(see(this));
      }, Stack);
    }
    draw.call(this);
    if (see) {
      Stack.pop();
    }
    this['observeComponentCreation2'](() => {
      NodeContainer.create(ours);
      NodeContainer.width('100%');
      NodeContainer.height('100%');
      NodeContainer.hitTestBehavior(HitTestMode.None);
    }, NodeContainer);
    Stack.pop();
  };
}

export function start(): void {
  let behind = false, over = false;           // only on the first display; another one has its own wallpaper
  cover(DesktopWallpaper, function (this: Object): Object | undefined {
    if (behind) {
      return undefined;
    }
    behind = true;
    context = this['context'] ?? getContext(this);
    recall();
    return new Behind();
  });
  cover(SCBDesktop, () => {
    const first = !over;
    over = true;
    return first ? picker : undefined;
  }, (page) => {
    icons = icons ?? new ObservedPropertySimplePU(1, page, 'harborIcons');
    return icons['get']() as number;
  });
  const window = SCBWallpaper.prototype as Object;    // the lock screen has a picture of its own, which lies above
  after(window, 'aboutToAppear', (me) => {
    locked = me['isInScreenLockState'] === true;
  });
  after(window, 'onLockReceived', () => {
    locked = true;
    attend();
  });
  after(window, 'onUnLockReceived', () => {
    locked = false;
    attend();
    wall.wake(1);
  });
  // Another picture from OpenHarmony's picker: ours is not chosen any more.
  after(DesktopWallpaperState.prototype as Object, 'getDefaultWallpaperPath', () => {
    const now = `${CURRENT}/wallpaper_unlock_image.webp`;
    if (choice.name && !writing && fs.accessSync(now) && fs.statSync(now).size !== fs.statSync(`${FOLDER}/${choice.name}/still.jpg`).size) {
      choice = { name: '', live: false };
      remember();
      refresh();
    }
  });
  TsSceneBoardStateListenerManager.getInstance().registerDesktopFsmListener((_from: number, to: number) => {
    const shows = to !== StateType.APP_OPEN;
    if (shows !== homeShows) {
      homeShows = shows;
      attend();
      if (shows && choice.live) {
        wall.wake(0.45);
      }
    }
  }, 'HarborWallpaper');
  const dock = EditModeDockViewModel.prototype as Object, open = dock['openEditModeExtensionUI'] as Function;
  dock['openEditModeExtensionUI'] = function (this: Object, want: Object): Object | undefined {
    if (want?.['parameters']?.['nav'] === 'wallpaperPicker') {
      openPicker(() => open.call(this, want));
      return undefined;
    }
    return open.call(this, want);
  };
}
