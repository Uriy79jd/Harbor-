import { preferences } from '@kit.ArkData';
import { camera } from '@kit.CameraKit';
import { curves } from '@kit.ArkUI';
import { engine, Mode, Frame } from '../model/Engine';
import { GlassButton, GlassChoices, GlassKind, GlassPanel, GlassRow, GlassSwitch } from '../common/Glass';

const DELAYS: number[] = [0, 3, 10];
const ROW: number = 84;                                   // the shutter
const SIDE: number = 50;                                  // photos, the modes and the other camera, in a row below it
const BAR: number = 44;
const GAP: number = 12;
const CHOSEN: string = '#FFD84A';
const SHADE: string = '#4D000000';                        // in the glass over the picture, so that white words stay readable on a bright one
const MODES: Mode[] = [Mode.VIDEO, Mode.PHOTO];           // from left to right, as on an iPhone

@Entry
@Component
struct Index {
  @StorageProp('roomTop') above: number = 44;
  @StorageProp('roomBottom') under: number = 48;           // the system's three buttons
  @State wide: number = 0;
  @State tall: number = 0;
  @State grid: boolean = false;
  @State delay: number = 0;
  @State left: number = 0;                                // seconds until the photo is taken
  @State options: boolean = false;
  @State dark: boolean = false;                           // the moment a photo is taken
  @State mirror: boolean = true;
  @State ringX: number = 0;
  @State ringY: number = 0;
  @State ring: boolean = false;
  @State turns: number = 0;
  @State pressed: boolean = false;
  @State modeAt: number = 1;
  @State shapeAt: number = 0;
  @State zoomAt: number = 0;
  private view: XComponentController = new XComponentController();
  private zoomFrom: number = 1;
  private counting: number = -1;
  private ringOff: number = -1;
  private kept: preferences.Preferences | null = null;

  aboutToAppear(): void {
    try {
      this.kept = preferences.getPreferencesSync(getContext(this), { name: 'camera' });
      this.grid = this.kept.getSync('grid', false) as boolean;
      this.mirror = this.kept.getSync('mirror', true) as boolean;
      engine.mirror = this.mirror;
      this.shapeAt = this.kept.getSync('shape', 0) as number;
      engine.setShape(this.shapeAt);
    } catch (e) {
      console.error('camera: settings: ' + (e as Error).message);
    }
  }

  onPageHide(): void {
    this.stopCounting();
    this.options = false;
  }

  onBackPress(): boolean {
    if (this.options) {
      this.options = false;
      return true;
    }
    return false;
  }

  private keep(name: string, value: preferences.ValueType): void {
    this.kept?.putSync(name, value);
    this.kept?.flush().catch(() => {});
  }

  // ---- where things stand

  private isWide(): boolean {
    return engine.mode === Mode.VIDEO || engine.shape === Frame.WIDE;
  }

  private long(): number {                                // the whole picture
    return this.wide * (this.isWide() ? 16 / 9 : 4 / 3);
  }

  private boxHeight(): number {
    return !this.isWide() && engine.shape === Frame.SQUARE ? this.wide : Math.min(this.long(), this.tall - this.above - this.under);
  }

  private boxTop(): number {
    if (this.isWide()) {
      return this.above;
    }
    const top = this.above + BAR + 2 * GAP;
    return engine.shape === Frame.SQUARE ? top + this.wide / 6 : top;
  }

  // ---- what is done

  private press(): void {
    if (engine.mode === Mode.VIDEO) {
      engine.recording ? engine.stopFilm() : engine.startFilm();
      return;
    }
    if (this.left > 0) {
      this.stopCounting();
      return;
    }
    if (this.delay === 0) {
      this.take();
      return;
    }
    this.left = this.delay;
    engine.touchFeel(10);
    this.counting = setInterval(() => {
      this.left--;
      if (this.left <= 0) {
        this.stopCounting();
        this.take();
      } else {
        engine.touchFeel(10);
      }
    }, 1000);
  }

  private stopCounting(): void {
    clearInterval(this.counting);
    this.left = 0;
  }

  private take(): void {
    if (!engine.live || engine.taking) {
      return;
    }
    engine.shoot();
    this.dark = true;
    setTimeout(() => {
      this.getUIContext().animateTo({ duration: 180 }, () => { this.dark = false; });
    }, 60);
  }

  private setMode(m: Mode): void {
    this.stopCounting();
    engine.setMode(m);
    this.zoomAt = 0;
    this.getUIContext().animateTo({ curve: curves.springMotion(0.38, 0.75) }, () => { this.modeAt = MODES.indexOf(engine.mode); });
  }

  private focus(x: number, y: number): void {
    if (!engine.focuses) {
      return;
    }
    const h = this.long(), over = (h - this.boxHeight()) / 2;
    engine.focusAt((y + over) / h, 1 - x / this.wide);
    clearTimeout(this.ringOff);
    this.ringX = x, this.ringY = y, this.ring = true;
    this.ringOff = setTimeout(() => { this.ring = false; }, 1500);
  }

  private time(): string {
    const s = engine.seconds, two = (n: number): string => n < 10 ? '0' + n : '' + n;
    return `${two(Math.floor(s / 60))}:${two(s % 60)}`;
  }

  // ---- how it looks

  @Builder lines() {
    Stack() {
      Row() {
        Blank()
        Divider().vertical(true).strokeWidth(0.7).color('#80FFFFFF')
        Blank()
        Divider().vertical(true).strokeWidth(0.7).color('#80FFFFFF')
        Blank()
      }.width('100%').height('100%')
      Column() {
        Blank()
        Divider().strokeWidth(0.7).color('#80FFFFFF')
        Blank()
        Divider().strokeWidth(0.7).color('#80FFFFFF')
        Blank()
      }.width('100%').height('100%')
    }.width('100%').height('100%').hitTestBehavior(HitTestMode.None)
  }

  @Builder picture() {
    Stack() {
      XComponent({ type: XComponentType.SURFACE, controller: this.view })
        .onLoad(() => engine.attach(this.view.getXComponentSurfaceId()))
        .width(this.wide).height(this.long())
        .scale({ x: engine.beyond(), y: engine.beyond() })
      if (this.grid) {
        this.lines()
      }
      Column().width('100%').height('100%').backgroundColor(Color.Black)
        .opacity(this.dark || !engine.live ? 1 : 0)
        .animation({ duration: engine.live ? 220 : 80 })
        .hitTestBehavior(HitTestMode.None)
      if (engine.trouble) {
        Text(engine.trouble).fontSize(16).fontColor('#B3FFFFFF')
      }
      if (this.ring) {
        Row().width(72).height(72).borderRadius(20).border({ width: 1.5, color: '#FFD84A' })
          .position({ x: this.ringX - 36, y: this.ringY - 36 })
          .transition(TransitionEffect.OPACITY.animation({ duration: 150 }).combine(TransitionEffect.scale({ x: 1.4, y: 1.4 })))
          .hitTestBehavior(HitTestMode.None)
      }
      if (this.left > 0) {
        Text(`${this.left}`).fontSize(120).fontWeight(FontWeight.Lighter).fontColor(Color.White).textShadow({ radius: 20, color: '#80000000' })
          .hitTestBehavior(HitTestMode.None)
      }
    }
    .width(this.wide).height(this.boxHeight())
    .borderRadius(28).clip(true)
    .position({ x: 0, y: this.boxTop() })
    .animation({ curve: curves.springMotion(0.4, 0.9) })
    .gesture(GestureGroup(GestureMode.Exclusive,
      PinchGesture()
        .onActionStart(() => { this.zoomFrom = engine.zoom; })
        .onActionUpdate((e: GestureEvent) => {
          if (engine.canZoom()) {
            engine.setZoom(this.zoomFrom * e.scale);
            this.zoomAt = engine.zoom < 1.95 ? 0 : engine.zoom < 2.95 ? 1 : 2;
          }
        }),
      SwipeGesture({ direction: SwipeDirection.Horizontal, speed: 300 })
        .onAction((e: GestureEvent) => { this.setMode(Math.abs(e.angle) > 90 ? Mode.VIDEO : Mode.PHOTO); }),
      TapGesture()
        .onAction((e: GestureEvent) => {
          if (this.options) {
            this.options = false;
          } else if (e.fingerList.length > 0) {
            this.focus(e.fingerList[0].localX, e.fingerList[0].localY);
          }
        })
    ))
  }

  @Builder top() {
    Row({ space: GAP }) {
      if (engine.recording) {
        GlassPanel({ w: 108, h: BAR, corner: BAR / 2, inset: 0, side: Alignment.Center }) {
          Row({ space: 8 }) {
            Circle().width(10).height(10).fill('#FF453A')
            Text(this.time()).fontSize(17).fontWeight(FontWeight.Medium).fontColor(Color.White)
          }
        }
      } else {
        if (engine.flashes) {
          GlassButton({ w: BAR, h: BAR, corner: BAR / 2, symbol: this.flashSymbol(), textSize: 21, hint: 'Flash', onPress: () => {
            engine.setFlash(engine.flash === camera.FlashMode.FLASH_MODE_CLOSE ? camera.FlashMode.FLASH_MODE_AUTO :
              engine.flash === camera.FlashMode.FLASH_MODE_AUTO ? camera.FlashMode.FLASH_MODE_OPEN : camera.FlashMode.FLASH_MODE_CLOSE);
          } })
        }
        Blank()
        if (engine.mode === Mode.PHOTO) {
          GlassButton({ w: BAR, h: BAR, corner: BAR / 2, symbol: this.delay > 0 ? undefined : $r('sys.symbol.timer'), label: `${this.delay}s`,
            textSize: this.delay > 0 ? 16 : 21, ink: this.delay > 0 ? CHOSEN : '#FFFFFF', hint: 'Timer', onPress: () => {
              this.stopCounting();
              this.delay = DELAYS[(DELAYS.indexOf(this.delay) + 1) % DELAYS.length];
            } })
        }
        GlassButton({ w: BAR, h: BAR, corner: BAR / 2, symbol: $r('sys.symbol.gearshape'), textSize: 21, ink: this.options ? CHOSEN : '#FFFFFF',
          hint: 'Options', onPress: () => { this.options = !this.options; } })
      }
    }
    .width('100%').justifyContent(FlexAlign.Center).padding({ left: 16, right: 16 })
    .position({ x: 0, y: this.above + GAP })
  }

  private flashSymbol(): Resource {
    return engine.flash === camera.FlashMode.FLASH_MODE_CLOSE ? $r('sys.symbol.camera_flash_slash') :
      engine.flash === camera.FlashMode.FLASH_MODE_AUTO ? $r('sys.symbol.camera_flash_auto') : $r('sys.symbol.camera_flash');
  }

  @Builder panel() {
    Column() {
      GlassPanel({ inset: 8, kind: GlassKind.THICK, tint: SHADE }) {
        Column() {
          if (engine.mode === Mode.PHOTO) {
            GlassRow({ title: 'Shape', symbol: $r('sys.symbol.aspectratio') }) {
              GlassChoices({ choices: ['4:3', '1:1', '16:9'], index: $shapeAt, each: 54, h: 38, onPick: (i: number) => {
                engine.setShape(i);
                this.keep('shape', i);
              } })
            }
          }
          GlassRow({ title: 'Grid', symbol: $r('sys.symbol.camera_assistive_grid') }) {
            GlassSwitch({ on: $grid, onTurn: (on: boolean) => this.keep('grid', on) })
          }
          GlassRow({ title: 'Mirror front photos', symbol: $r('sys.symbol.switch_camera') }) {
            GlassSwitch({ on: $mirror, onTurn: (on: boolean) => {
              engine.mirror = on;
              this.keep('mirror', on);
            } })
          }
        }
      }
    }
    .width(this.wide - 32)
    .position({ x: 16, y: this.above + BAR + 2 * GAP })
    .transition(TransitionEffect.OPACITY.combine(TransitionEffect.scale({ x: 0.85, y: 0.85, centerX: '95%', centerY: 0 })).animation({ curve: curves.springMotion(0.35, 0.8) }))
  }

  private zoomNames(): string[] {
    const z = engine.zoom, own = (from: number, to: number, plain: string): string => z > from && z < to ? `${z.toFixed(1)}×` : plain;
    return [own(1.05, 1.95, '1×'), own(2.05, 2.95, '2×'), own(3.05, 99, '3×')];
  }

  @Builder shutter() {
    Stack() {
      Circle().width(78).height(78).fill('#1FFFFFFF').stroke(Color.White).strokeWidth(4)
      Row()
        .width(engine.recording ? 32 : 62).height(engine.recording ? 32 : 62)
        .borderRadius(engine.recording ? 9 : 31)
        .backgroundColor(engine.mode === Mode.VIDEO ? '#FF453A' : Color.White)
        .scale(this.pressed ? { x: 0.86, y: 0.86 } : { x: 1, y: 1 })
        .animation({ curve: curves.springMotion(0.3, 0.7) })
    }
    .width(ROW).height(ROW)
    .opacity(engine.live ? 1 : 0.5)
    .accessibilityText(engine.mode === Mode.PHOTO ? 'Take a photo' : engine.recording ? 'Stop recording' : 'Record a video')
    .onTouch((e: TouchEvent) => { this.pressed = e.type === TouchType.Down || (e.type === TouchType.Move && this.pressed); })
    .onClick(() => this.press())
  }

  @Builder bottom() {
    Column({ space: GAP }) {
      if (engine.canZoom()) {
        GlassChoices({ choices: this.zoomNames(), index: $zoomAt, each: 44, h: 38, textSize: 14, chosen: CHOSEN, tint: SHADE, onPick: (i: number) => {
          this.getUIContext().animateTo({ curve: curves.springMotion(0.4, 0.9) }, () => { engine.setZoom(i + 1); });
        } })
      }
      this.shutter()
      Row() {
        GlassButton({ w: SIDE, h: SIDE, corner: SIDE / 2, hint: 'Photos', onPress: () => engine.openPhotos(),
          symbol: engine.last ? undefined : $r('sys.symbol.picture'), textSize: 22, ink: '#FFFFFF' }) {
          Image(engine.last).width(SIDE - 6).height(SIDE - 6).borderRadius(SIDE / 2 - 3).objectFit(ImageFit.Cover)
        }
        GlassChoices({ choices: ['Video', 'Photo'], index: $modeAt, each: 86, h: SIDE, chosen: CHOSEN, tint: SHADE, onPick: (i: number) => this.setMode(MODES[i]) })
        GlassButton({ w: SIDE, h: SIDE, corner: SIDE / 2, hint: 'Other camera', onPress: () => {
          this.stopCounting();
          this.turns++;
          this.zoomAt = 0;
          engine.turn();
        } }) {
          Stack() {
            SymbolGlyph($r('sys.symbol.switch_camera')).fontSize(24).fontColor([Color.White])
          }
          .rotate({ angle: this.turns * 180 })
          .animation({ curve: curves.springMotion(0.5, 0.8) })
        }
      }
      .width('100%').padding({ left: 22, right: 22 }).justifyContent(FlexAlign.SpaceBetween)
      .visibility(engine.recording ? Visibility.Hidden : Visibility.Visible)
    }
    .width('100%').height('100%').justifyContent(FlexAlign.End)
    .padding({ bottom: this.under + GAP })
    .hitTestBehavior(HitTestMode.Transparent)
  }

  build() {
    Stack({ alignContent: Alignment.TopStart }) {
      if (this.wide > 0) {
        this.picture()
        this.bottom()
        this.top()
        if (this.options && !engine.recording) {
          this.panel()
        }
      }
    }
    .width('100%').height('100%').backgroundColor(Color.Black)
    .onSizeChange((_: SizeOptions, now: SizeOptions) => {
      this.wide = now.width as number, this.tall = now.height as number;
    })
  }
}
