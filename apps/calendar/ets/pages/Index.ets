// Harbor's calendar: the month, a day by the hour, and what comes. The glass over it is shared by all of Harbor's apps (common/Glass.ets).
import { common } from '@kit.AbilityKit';
import { GlassButton, GlassChoices } from '../common/Glass';
import { dayOf, firstOf, longDay, monthName, monthOf, startOf, today, yearOf, HOUR } from '../model/Days';
import { Item, onDay, store } from '../model/Store';
import { Agenda, dayTitle } from '../parts/Agenda';
import { DayView } from '../parts/Day';
import { Editor } from '../parts/Editor';
import { EventCard, Nothing } from '../parts/Events';
import { Months, Weekdays } from '../parts/Months';
import { Year } from '../parts/Year';

enum View { MONTH, DAY, NEXT }
const BAR: number = 58;             // the glass at the bottom

@Entry
@Component
struct Index {
  @StorageProp('roomTop') top: number = 44;
  @StorageProp('roomBottom') bottom: number = 48;
  @StorageProp('today') now: number = today();
  @StorageProp('eventsChanged') @Watch('load') changes: number = 0;
  @State wide: number = 360;
  @StorageProp('openAt') @Watch('visit') openAt: number = 0;       // a reminder was tapped: when its event begins
  @State view: number = View.MONTH;
  @State @Watch('load') chosen: number = today();
  @State month: number = monthOf(today());
  @State items: Item[] = [];
  @State loaded: boolean = false;
  @State editing: boolean = false;
  @State year: boolean = false;
  @State searching: boolean = false;
  @State words: string = '';
  @State trouble: string = '';
  private edited: Item = store.fresh(0);
  private timer: number = 0;

  aboutToAppear(): void {
    AppStorage.setOrCreate('today', today());
    AppStorage.setOrCreate('minute', Date.now());
    this.timer = setInterval(() => {
      AppStorage.setOrCreate('minute', Date.now());
      if (today() !== AppStorage.get<number>('today')) {
        AppStorage.setOrCreate('today', today());
      }
    }, 30000);
    this.open();
    this.visit();
  }

  aboutToDisappear(): void {
    clearInterval(this.timer);
  }

  onPageShow(): void {
    if (this.loaded) {
      store.changed();              // another app may have changed the events meanwhile
    }
  }

  onBackPress(): boolean {
    if (this.searching) {
      this.stopSearch();
      return true;
    }
    if (this.view !== View.MONTH) {
      this.show(View.MONTH);
      return true;
    }
    return false;
  }

  visit(): void {
    if (this.openAt > 0) {
      this.stopSearch();
      this.editing = false;
      this.view = View.MONTH;
      this.chosen = dayOf(this.openAt);
      this.month = monthOf(this.chosen);
    }
  }

  open(): void {
    store.open(this.getUIContext().getHostContext() as common.UIAbilityContext).then(() => {
      this.trouble = store.trouble;
    });
  }

  load(): void {
    const day = this.chosen;
    store.days(day, 1).then((items: Item[]) => {
      if (day === this.chosen) {
        this.items = onDay(items, day);
        this.loaded = true;
      }
    });
  }

  show(view: number): void {
    this.month = monthOf(this.chosen);
    this.getUIContext().animateTo({ duration: 200 }, () => {
      this.view = view;
    });
  }

  goToday(): void {
    this.chosen = today();
    this.month = monthOf(this.chosen);
  }

  stopSearch(): void {
    this.searching = false;
    this.words = '';
  }

  edit(i: Item): void {
    const open = (one: Item) => {
      this.edited = one;
      this.editing = true;
    };
    if (i.id > 0) {
      store.full(i).then(open).catch(() => open(i));
    } else {
      open(i);
    }
  }

  create(start: number = 0): void {
    if (store.groups.length === 0) {
      this.open();
      return;
    }
    if (!start) {
      const day = this.view === View.NEXT ? today() : this.chosen;
      start = startOf(day) + Math.min(23, day === today() ? new Date().getHours() + 1 : 9) * HOUR;
    }
    this.edit(store.fresh(start));
  }

  @Builder
  Sheet() {
    Editor({ item: this.edited, onDone: () => {
      this.editing = false;
    } })
  }

  @Builder
  YearSheet() {
    Year({ year: yearOf(this.month), chosen: this.month, onChoose: (m: number) => {
      this.year = false;
      this.chosen = monthOf(today()) === m ? today() : firstOf(m);
      this.month = m;
    } })
  }

  @Builder
  Head() {
    Row({ space: 10 }) {
      if (this.searching) {
        TextInput({ text: this.words, placeholder: 'Search events' }).layoutWeight(1).height(44).borderRadius(22).fontSize(16)
          .backgroundColor($r('app.color.card')).fontColor($r('app.color.text')).placeholderColor($r('app.color.quiet')).border({ width: 1, color: $r('app.color.edge') })
          .defaultFocus(true)
          .onChange((v: string) => {
            this.words = v;
          })
        GlassButton({ w: 44, h: 44, corner: 22, symbol: $r('sys.symbol.xmark'), ink: $r('app.color.text'), hint: 'Stop searching', onPress: () => this.stopSearch() })
      } else {
        Column() {
          Text(this.view === View.NEXT ? 'Upcoming' : monthName(this.view === View.DAY ? monthOf(this.chosen) : this.month))
            .fontSize(32).fontWeight(FontWeight.Bold).fontColor($r('app.color.text')).maxLines(1)
          if (this.view !== View.NEXT) {
            Row({ space: 4 }) {
              Text(`${yearOf(this.view === View.DAY ? monthOf(this.chosen) : this.month)}`).fontSize(16).fontColor($r('app.color.quiet'))
              SymbolGlyph($r('sys.symbol.chevron_down')).fontSize(14).fontColor([$r('app.color.quiet')])
            }
          }
        }.layoutWeight(1).alignItems(HorizontalAlign.Start).onClick(() => {
          if (this.view !== View.NEXT) {
            this.month = this.view === View.DAY ? monthOf(this.chosen) : this.month;
            this.year = true;
          }
        })
        if (this.view !== View.NEXT && (this.chosen !== this.now || this.month !== monthOf(this.now))) {
          GlassButton({ w: 76, h: 44, corner: 22, textSize: 15, ink: $r('app.color.text'), label: 'Today', hint: 'Go to today', onPress: () => this.goToday() })
        }
        GlassButton({ w: 44, h: 44, corner: 22, symbol: $r('sys.symbol.magnifyingglass'), ink: $r('app.color.text'), hint: 'Search', onPress: () => {
          this.searching = true;
        } })
      }
    }.width('100%').constraintSize({ minHeight: 64 }).padding({ left: 20, right: 16 })
  }

  @Builder
  Month() {
    Column() {
      Column() {
        Weekdays()
        Months({ chosen: this.chosen, month: this.month })
      }.width('100%').padding({ left: 12, right: 12 })

      List({ space: 8 }) {
        ListItem() {
          Text(this.chosen === this.now ? dayTitle(this.chosen, this.now) : longDay(this.chosen)).width('100%').fontSize(16).fontWeight(FontWeight.Bold).fontColor($r('app.color.text'))
            .padding({ left: 4, top: 10, bottom: 2 })
        }
        if (this.trouble) {
          ListItem() {
            Column({ space: 12 }) {
              Nothing({ text: this.trouble })
              Button('Try again').onClick(() => this.open())
            }.width('100%')
          }
        } else if (this.loaded && this.items.length === 0) {
          ListItem() {
            Nothing({ text: 'No events' })
          }
        }
        ForEach(this.items, (i: Item) => {
          ListItem() {
            EventCard({ item: i, day: this.chosen, onOpen: (x: Item) => this.edit(x) })
          }
        }, (i: Item) => JSON.stringify([i.id, i.start, i.end, i.title, i.color, i.place, i.repeat, this.chosen]))
      }.layoutWeight(1).width('100%').padding({ left: 16, right: 16 }).contentEndOffset(this.bottom + BAR + 24).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring)
    }.width('100%').height('100%')
  }

  build() {
    Stack({ alignContent: Alignment.Bottom }) {
      Column() {
        this.Head()
        Column() {
          if (this.searching) {
            Agenda({ bottom: this.bottom + 24, words: this.words, onOpen: (i: Item) => this.edit(i) })
          } else if (this.view === View.MONTH) {
            this.Month()
          } else if (this.view === View.DAY) {
            DayView({ chosen: this.chosen, bottom: this.bottom + BAR + 24, onOpen: (i: Item) => this.edit(i), onNew: (start: number) => this.create(start) })
          } else {
            Agenda({ bottom: this.bottom + BAR + 24, onOpen: (i: Item) => this.edit(i) })
          }
        }.layoutWeight(1).width('100%')
      }.width('100%').height('100%').padding({ top: this.top })
      // on a part of its own: of two sheets on one part the second closes the first
      .bindSheet($$this.year, this.YearSheet(), {
        height: SheetSize.FIT_CONTENT, dragBar: true, showClose: false, backgroundColor: $r('app.color.sheet'), preferType: SheetType.BOTTOM
      })

      if (!this.searching) {
        // what scrolls by fades under the glass, so that its words stay clear
        Column().width('100%').height(this.bottom + BAR + 36).hitTestBehavior(HitTestMode.None)
          .linearGradient({ direction: GradientDirection.Bottom, colors: [[$r('app.color.veil0'), 0], [$r('app.color.veil1'), 0.32], [$r('app.color.veil1'), 1]] })
        Row({ space: 10 }) {
          GlassChoices({ choices: ['Month', 'Day', 'Upcoming'], index: this.view, each: Math.floor((this.wide - 2 * 16 - 10 - BAR - 8) / 3), h: BAR, onPick: (n: number) => this.show(n) })
          GlassButton({ w: BAR, h: BAR, corner: BAR / 2, textSize: 26, symbol: $r('sys.symbol.plus'), ink: $r('app.color.accent'), hint: 'New event', onPress: () => this.create() })
        }.width('100%').padding({ left: 16, right: 16 }).margin({ bottom: this.bottom + 8 })
      }
    }
    .width('100%').height('100%')
    .onSizeChange((_: SizeOptions, now: SizeOptions) => {
      this.wide = Number(now.width);
    })
    .linearGradient({ angle: 160, colors: [[$r('app.color.back1'), 0], [$r('app.color.back2'), 0.55], [$r('app.color.back3'), 1]] })
    .bindSheet($$this.editing, this.Sheet(), {
      height: SheetSize.LARGE, dragBar: true, showClose: false, backgroundColor: $r('app.color.sheet'), preferType: SheetType.BOTTOM
    })
  }
}
