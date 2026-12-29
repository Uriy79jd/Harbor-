/* Weather: the sky of the place moves behind everything (native/), and what is known about it scrolls over it. Swipe sideways for the next place. */
import { LengthMetrics } from '@ohos.arkui.node';
import { GlassButton } from '../common/Glass';
import { degrees, Forecast, Place, sayAir, sayCode } from '../model/Forecast';
import { Scene, SCENES, SkyScreen, skyOf } from '../model/Sky';
import { keyOf, store } from '../model/Store';
import { DaysCard, HoursCard, Tiles } from '../view/Cards';
import { Places } from '../view/Places';

/** The row of buttons above, below which everything scrolls; from there to the first card; and how far the cards stay from the sides. */
const BUTTONS: number = 54;
const HEAD: number = 276;
const SIDE: number = 14;
const SOFT: ShadowOptions = { radius: 10, color: '#40103060', offsetY: 2 };

@Component
struct PlacePage {
  @StorageProp('roomBottom') bottom: number = 0;
  @Prop place: Place;
  @Prop f: Forecast | undefined;
  @Prop trouble: string;
  @Prop fahrenheit: boolean;
  onScrolled: (offset: number) => void = () => {};
  onRetry: () => void = () => {};
  @State private offsetY: number = 0;
  private scroller: Scroller = new Scroller();

  @Builder
  private head() {
    Column() {
      Row({ space: 6 }) {
        SymbolGlyph($r('sys.symbol.local_fill')).fontSize(19).fontColor([Color.White])
        Text(this.place.name).fontSize(26).fontColor(Color.White).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).textShadow(SOFT)
      }.padding({ left: 60, right: 60 })
      Text(this.f ? degrees(this.f.temp, this.fahrenheit) : '--°').fontSize(104).fontWeight(FontWeight.Bold).fontColor(Color.White).maxLines(1).lineHeight(112)
        .textShadow(SOFT).margin({ left: 26 }).contentTransition(new NumericTextTransition({ flipDirection: FlipDirection.UP, enableBlur: false }))
      if (this.f) {
        Text(`${degrees(this.f.days[this.f.today].high, this.fahrenheit)}/${degrees(this.f.days[this.f.today].low, this.fahrenheit)}`)
          .fontSize(20).fontWeight(FontWeight.Medium).fontColor(Color.White).textShadow(SOFT)
        Row({ space: 10 }) {
          Text(sayCode(this.f.code, this.f.day)).fontSize(19).fontColor(Color.White).textShadow(SOFT)
          if (this.f.air >= 0) {
            Divider().vertical(true).height(14).color('#80FFFFFF').strokeWidth(1)
            Text(`${sayAir(this.f.air, true)} AQ`).fontSize(19).fontColor(Color.White).textShadow(SOFT)
          }
        }.margin({ top: 8 })
      }
      if (this.trouble) {
        Text(this.trouble).fontSize(14).fontColor(Color.White).textAlign(TextAlign.Center).margin({ top: 10 }).padding({ left: 40, right: 40 }).textShadow(SOFT)
          .onClick(() => this.onRetry())
      }
    }
    .width('100%').height(HEAD).padding({ top: 4 })
    .opacity(Math.max(0, 1 - this.offsetY / 230)).translate({ y: this.offsetY * 0.45 }).scale({ x: 1 - Math.max(0, Math.min(0.12, this.offsetY / 1800)), y: 1 - Math.max(0, Math.min(0.12, this.offsetY / 1800)) })
  }

  build() {
    Scroll(this.scroller) {
      Column({ space: 12 }) {
        this.head()
        if (this.f) {
          HoursCard({ f: this.f, fahrenheit: this.fahrenheit })
          DaysCard({ f: this.f, fahrenheit: this.fahrenheit })
          Tiles({ f: this.f, fahrenheit: this.fahrenheit })
          Text('Weather data by Open-Meteo.com').fontSize(12).fontColor('#B3FFFFFF').margin({ top: 6 })
        }
      }
      .width('100%').padding({ left: SIDE, right: SIDE, bottom: this.bottom + 20 })
    }
    .width('100%').height('100%').scrollBar(BarState.Off).fadingEdge(true, { fadingEdgeLength: LengthMetrics.vp(26) }).edgeEffect(EdgeEffect.Spring, { alwaysEnabled: true }).align(Alignment.Top)
    .onDidScroll(() => {
      this.offsetY = this.scroller.currentOffset()?.yOffset ?? 0;
      this.onScrolled(this.offsetY);
    })
  }
}

@Entry
@Component
struct Index {
  @StorageProp('roomTop') top: number = 0;
  @StorageProp('roomBottom') bottom: number = 0;
  @StorageProp('seen') @Watch('seenChanged') seen: boolean = true;
  @State private places: Place[] = [];
  @State private forecasts: (Forecast | undefined)[] = [];
  @State private troubles: string[] = [];
  @State private at: number = 0;
  @State private fahrenheit: boolean = false;
  @State private list: boolean = false;
  @State private more: boolean = false;
  @State private scenes: boolean = false;
  @State private scene: number = 0;
  private sky: SkyScreen | undefined = undefined;
  private offsets: Map<number, number> = new Map();
  private wide: number = 393;
  private tall: number = 852;
  private clock: number = -1;
  private turner: SwiperController = new SwiperController();

  /** What is seen for the moment before the sky is drawn: about its colors, so that nothing flashes. */
  private before(): [ResourceColor, number][] {
    const f: Forecast | undefined = this.forecasts[this.at], hour: number = new Date().getHours();
    const day: boolean = f ? f.day : hour > 6 && hour < 18, wet: boolean = f !== undefined && f.code >= 45;
    return day ? (wet ? [['#4C6078', 0], ['#8193A8', 1]] : [['#1E74D6', 0], ['#6DB0F8', 1]]) : (wet ? [['#10141F', 0], ['#1C2536', 1]] : [['#0A1130', 0], ['#24356E', 1]]);
  }

  aboutToAppear(): void {
    this.fahrenheit = store.fahrenheit();
    this.places = store.places();
    this.recall();
    this.begin();
    this.clock = setInterval(() => {
      if (this.seen) {
        this.refresh();
      }
    }, 300000);
  }

  aboutToDisappear(): void {
    clearInterval(this.clock);
  }

  /** What was known the last time is shown at once, the newest comes later. */
  private recall(): void {
    this.forecasts = this.places.map((p: Place) => store.last(p));
    this.troubles = this.places.map((): string => '');
    this.at = Math.max(0, Math.min(this.at, this.places.length - 1));
    this.paint(0);
  }

  private async begin(): Promise<void> {
    if (this.places.length === 0) {
      try {
        const p: Place | undefined = await store.firstPlace();
        if (p && this.places.length === 0) {
          this.places = [p];
          store.setPlaces(this.places);
          this.recall();
        }
      } catch (e) {
        console.error(`Harbor weather: no first place: ${e}`);
      }
      if (this.places.length === 0) {
        this.list = true;
        return;
      }
    }
    this.refresh();
  }

  private async refresh(anyway: boolean = false): Promise<void> {
    await Promise.all(this.places.map(async (p: Place): Promise<void> => {
      let f: Forecast | undefined = undefined;
      try {
        f = await store.forecast(p, anyway);
      } catch (e) {
        console.error(`Harbor weather: no forecast: ${e} ${JSON.stringify(e)}`);
      }
      const i: number = this.places.findIndex((q: Place) => keyOf(q) === keyOf(p));
      if (i < 0) {
        return;
      }
      if (f) {
        this.forecasts[i] = f;
      }
      this.troubles[i] = f ? '' : this.forecasts[i] ? 'No connection. This is the last forecast that came. Touch to try again.' : 'The forecast did not come. Is there a connection to the internet? Touch to try again.';
      if (i === this.at) {
        this.paint(1.2);
      }
    }));
    store.tellForms();
  }

  /** Shows the sky of the place, or of the scene that is looked at. */
  private paint(seconds: number): void {
    const f: Forecast | undefined = this.forecasts[this.at];
    this.sky?.show(this.scenes ? SCENES[this.scene].values : f ? skyOf(f) : SCENES[0].values, seconds);
    this.follow();
  }

  /** Tells the sky where the first card's edge is, for the rain that splashes and the snow that settles on it. */
  private follow(): void {
    const y: number = this.offsets.get(this.at) ?? 0;
    const edge: number = (this.top + BUTTONS + HEAD + 12 - y) / this.tall;
    const card: boolean = !this.scenes && !this.list && this.forecasts[this.at] !== undefined && edge > (this.top + BUTTONS) / this.tall;
    this.sky?.ledge(card ? edge : -1, SIDE / this.wide, 1 - SIDE / this.wide, this.scenes ? 0 : Math.max(0, Math.min(1, y / 260)));
  }

  private seenChanged(): void {
    this.sky?.run(this.seen);
    if (this.seen) {
      this.refresh();
    } else {
      console.info(`Harbor weather: the sky ${this.sky?.about()}`);
    }
  }

  private look(yes: boolean): void {
    this.getUIContext().animateTo({ duration: 350 }, () => {
      this.scenes = yes;
    });
    this.paint(1);
  }

  @Builder
  private menu() {
    Menu() {
      MenuItem({ content: this.fahrenheit ? 'Show °C' : 'Show °F' }).onClick(() => {
        this.fahrenheit = !this.fahrenheit;
        store.setFahrenheit(this.fahrenheit);
        store.tellForms();
      })
      MenuItem({ content: 'Fetch again' }).onClick(() => {
        this.refresh(true);
      })
      MenuItem({ content: 'See all skies' }).onClick(() => this.look(true))
    }
  }

  @Builder
  private skies() {
    Column({ space: 10 }) {
      Scroll() {
        Row({ space: 8 }) {
          ForEach(SCENES, (s: Scene, i: number) => {
            GlassButton({ w: 78, h: 42, corner: 21, label: s.name, textSize: 14, ink: Color.White, selected: i === this.scene, onPress: () => {
              this.scene = i;
              this.paint(1.5);
            } })
          }, (s: Scene) => s.name)
        }.padding({ left: SIDE, right: SIDE, top: 8, bottom: 8 })
      }.scrollable(ScrollDirection.Horizontal).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring).width('100%')
      GlassButton({ w: 110, h: 44, corner: 22, label: 'Done', textSize: 16, ink: Color.White, onPress: () => this.look(false) })
    }.width('100%').padding({ bottom: this.bottom + 14 })
  }

  build() {
    Stack({ alignContent: Alignment.Top }) {
      XComponent({ id: 'sky', type: XComponentType.TEXTURE, libraryname: 'weathersky' })
        .onLoad((context?: object) => {
          this.sky = context as SkyScreen;
          this.paint(0);
          this.sky?.run(this.seen);
        })
        .width('100%').height('100%').hitTestBehavior(HitTestMode.None).accessibilityLevel('no')

      if (!this.scenes) {
        Swiper(this.turner) {
          ForEach(this.places, (p: Place, i: number) => {
            PlacePage({ place: p, f: this.forecasts[i], trouble: this.troubles[i], fahrenheit: this.fahrenheit,
              onScrolled: (y: number) => {
                this.offsets.set(i, y);
                if (i === this.at) {
                  this.follow();
                }
              },
              onRetry: () => {
                this.refresh(true);
              } })
          }, (p: Place) => keyOf(p))
        }
        .index($$this.at).loop(false).indicator(false).cachedCount(1).width('100%').height('100%').padding({ top: this.top + BUTTONS }).effectMode(EdgeEffect.Spring)
        .onAnimationStart((_: number, next: number) => {
          if (next !== this.at) {
            this.at = next;
            this.paint(1);
          }
        })
        .transition(TransitionEffect.OPACITY)

        Row() {
          GlassButton({ w: 44, h: 44, corner: 22, symbol: $r('sys.symbol.list_bullet'), ink: Color.White, hint: 'Places', onPress: () => {
            this.getUIContext().animateTo({ duration: 300 }, () => {
              this.list = true;
            });
            this.follow();
          } })
          Row({ space: 6 }) {
            ForEach(this.places, (p: Place, i: number) => {
              Circle({ width: 6, height: 6 }).fill(i === this.at ? '#FFFFFFFF' : '#66FFFFFF')
            }, (p: Place, i: number) => `${keyOf(p)} ${i === this.at}`)
          }.visibility(this.places.length > 1 ? Visibility.Visible : Visibility.Hidden)
          Row() {
            GlassButton({ w: 44, h: 44, corner: 22, symbol: $r('sys.symbol.dot_grid_2x2'), ink: Color.White, hint: 'More', onPress: () => {
              this.more = true;
            } })
          }.bindMenu(this.more, this.menu(), { onDisappear: () => {
            this.more = false;
          } })
        }
        .width('100%').justifyContent(FlexAlign.SpaceBetween).padding({ left: 18, right: 18 }).margin({ top: this.top + 6 }).hitTestBehavior(HitTestMode.Transparent)
        .transition(TransitionEffect.OPACITY)
      } else {
        Column() { this.skies() }.width('100%').height('100%').justifyContent(FlexAlign.End).transition(TransitionEffect.OPACITY)
      }

      if (this.list) {
        Places({ places: this.places, fahrenheit: this.fahrenheit,
          onPick: (i: number) => {
            this.recall();
            this.at = i;
            this.shut();
            this.refresh();
          },
          onClose: () => this.shut() })
          .transition(TransitionEffect.OPACITY.combine(TransitionEffect.translate({ y: 40 })))
      }
    }
    .width('100%').height('100%').linearGradient({ angle: 180, colors: this.before() })
    .onSizeChange((_: SizeOptions, now: SizeOptions) => {
      this.wide = Number(now.width);
      this.tall = Number(now.height);
      this.follow();
    })
  }

  private shut(): void {
    this.getUIContext().animateTo({ duration: 250 }, () => {
      this.list = false;
    });
    if (this.forecasts.length !== this.places.length) {
      this.recall();
    }
    this.paint(1);
  }

  onBackPress(): boolean {
    if (this.scenes) {
      this.look(false);
      return true;
    }
    if (this.list && this.places.length > 0) {
      this.shut();
      return true;
    }
    return false;
  }
}
