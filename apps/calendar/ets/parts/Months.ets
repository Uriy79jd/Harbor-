// The month: pages to swipe between, a dot for each event, and the chosen day.
import { CHANGED, Item, onDay, store } from '../model/Store';
import { dateNumber, firstOf, firstWeekday, gridStart, monthOf, MONTHS, narrowWeekday, rowsOf, today } from '../model/Days';

export const ROW: number = 50;

export class Numbers implements IDataSource {          // 0, 1, 2 ... for a Swiper that makes its pages when they are needed
  private count: number;

  constructor(count: number) {
    this.count = count;
  }

  totalCount(): number {
    return this.count;
  }

  getData(i: number): number {
    return i;
  }

  registerDataChangeListener(l: DataChangeListener): void {
  }

  unregisterDataChangeListener(l: DataChangeListener): void {
  }
}

@Component
struct MonthPage {
  month: number = 0;
  @Link chosen: number;
  onChoose: (day: number) => void = () => {};
  @StorageProp('eventsChanged') @Watch('load') changes: number = 0;
  @StorageProp('today') now: number = today();
  @State dots: string[][] = [];

  aboutToAppear(): void {
    this.load();
  }

  load(): void {
    const first = gridStart(this.month), count = rowsOf(this.month) * 7;
    store.days(first, count).then((items: Item[]) => {
      const dots: string[][] = [];
      for (let n = 0; n < count; n++) {
        const colors: string[] = [];
        for (const i of onDay(items, first + n)) {
          if (colors.length < 3 && !colors.includes(i.color)) {
            colors.push(i.color);
          }
        }
        dots.push(colors);
      }
      this.dots = dots;
    });
  }

  @Builder
  Day(day: number, n: number) {
    Column() {
      Stack() {
        if (day === this.now) {
          Circle().width(38).height(38).fill($r('app.color.accent'))
        } else if (day === this.chosen) {
          Circle().width(38).height(38).fill($r('app.color.chosen')).stroke($r('app.color.edge')).strokeWidth(1)
        }
        Text(`${dateNumber(day)}`)
          .fontSize(18)
          .fontWeight(day === this.now || day === this.chosen ? FontWeight.Bold : FontWeight.Medium)
          .fontColor(day === this.now ? Color.White : monthOf(day) === this.month ? $r('app.color.text') : $r('app.color.faint'))
      }.width(38).height(38)

      Row({ space: 3 }) {
        ForEach(this.dots[n] ?? [], (c: string) => {
          Circle().width(5).height(5).fill(c).opacity(monthOf(day) === this.month ? 1 : 0.4)
        }, (c: string) => c)
      }.height(8)
    }
    .layoutWeight(1)
    .height(ROW)
    .accessibilityText(`${dateNumber(day)}`)
    .onClick(() => {
      this.onChoose(day);
    })
  }

  build() {
    Column() {
      ForEach(Array.from<number, number>({ length: rowsOf(this.month) }, (_: number, i: number) => i), (r: number) => {
        Row() {
          ForEach([0, 1, 2, 3, 4, 5, 6], (d: number) => {
            this.Day(gridStart(this.month) + r * 7 + d, r * 7 + d)
          }, (d: number) => `${d}`)
        }.width('100%')
      }, (r: number) => `${r}`)
    }.width('100%').height('100%').justifyContent(FlexAlign.Start)
  }
}

@Component
export struct Weekdays {
  build() {
    Row() {
      ForEach([0, 1, 2, 3, 4, 5, 6], (d: number) => {
        Text(narrowWeekday((firstWeekday() + d) % 7))
          .layoutWeight(1).textAlign(TextAlign.Center).fontSize(13).fontWeight(FontWeight.Medium).fontColor($r('app.color.quiet'))
      }, (d: number) => `${d}`)
    }.width('100%').height(24)
  }
}

@Component
export struct Months {
  @Link chosen: number;
  @Link @Watch('follow') month: number;
  private pages: Numbers = new Numbers(MONTHS);
  private swiper: SwiperController = new SwiperController();
  private shown: number = 0;
  private first: number = 0;                          // the page it opens on; later pages come by swipe or changeIndex
  @State high: number = 6 * ROW;

  aboutToAppear(): void {
    this.shown = this.month;
    this.first = this.month;
    this.high = rowsOf(this.month) * ROW;
  }

  follow(): void {                                    // the month was changed from outside
    if (this.month !== this.shown) {
      const near = Math.abs(this.month - this.shown) < 3;
      this.shown = this.month;
      this.swiper.changeIndex(this.month, near);
    }
    this.getUIContext().animateTo({ duration: 250, curve: Curve.Friction }, () => {
      this.high = rowsOf(this.month) * ROW;
    });
  }

  turned(i: number): void {                           // a swipe went to this month
    if (i !== this.shown) {
      this.shown = i;
      this.month = i;
      this.chosen = monthOf(today()) === i ? today() : firstOf(i);
    }
  }

  choose(day: number): void {
    this.chosen = day;
    this.month = monthOf(day);
  }

  build() {
    Swiper(this.swiper) {
      LazyForEach(this.pages, (m: number) => {
        MonthPage({ month: m, chosen: this.chosen, onChoose: (day: number) => this.choose(day) })
      }, (m: number) => `${m}`)
    }
    .index(this.first)
    .cachedCount(1)
    .loop(false)
    .indicator(false)
    .duration(300)
    .height(this.high)
    .clip(true)
    .onAnimationStart((_: number, to: number) => this.turned(to))     // the title changes as the page slides, not after
    .onChange((i: number) => this.turned(i))
  }
}
