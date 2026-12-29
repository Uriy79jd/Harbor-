// One day by the hour: the week on top, events where they lie, a line for now. A tap on a free hour starts an event there.
import { Item, lastDay, onDay, store } from '../model/Store';
import { clock, dateNumber, dayOf, DAYS, firstWeekday, HOUR, hourName, narrowWeekday, startOf, today, weekStart } from '../model/Days';
import { Numbers } from './Months';

const HIGH: number = 60;            // of an hour
const LEFT: number = 56;

class Block {
  item: Item;
  top: number;
  high: number;
  column: number = 0;
  columns: number = 1;

  constructor(item: Item, day: number) {
    const start = startOf(day), end = startOf(day + 1);
    this.item = item;
    this.top = Math.max(0, item.start - start) / HOUR * HIGH;
    this.high = Math.max(26, (Math.min(item.end, end) - start) / HOUR * HIGH - this.top - 2);
  }
}

// Events that overlap stand side by side.
function place(items: Item[], day: number): Block[] {
  const blocks = items.map((i: Item) => new Block(i, day));
  let group: Block[] = [], until = -1;
  const close = () => {
    const n = group.reduce((most: number, b: Block) => Math.max(most, b.column + 1), 1);
    group.forEach((b: Block) => {
      b.columns = n;
    });
    group = [];
  };
  for (const b of blocks) {
    if (b.top >= until) {
      close();
      until = -1;
    }
    const taken = group.filter((o: Block) => o.top + o.high > b.top).map((o: Block) => o.column);
    while (taken.includes(b.column)) {
      b.column++;
    }
    group.push(b);
    until = Math.max(until, b.top + b.high);
  }
  close();
  return blocks;
}

@Component
struct Hours {
  day: number = 0;
  @Prop bottom: number;
  onOpen: (i: Item) => void = () => {};
  onNew: (start: number) => void = () => {};
  @StorageProp('eventsChanged') @Watch('load') changes: number = 0;
  @StorageProp('minute') minute: number = Date.now();
  @State blocks: Block[] = [];
  @State whole: Item[] = [];
  @State wide: number = 300;
  private scroller: Scroller = new Scroller();

  aboutToAppear(): void {
    this.load();
  }

  load(): void {
    store.days(this.day, 1).then((items: Item[]) => {
      const all = (i: Item) => i.allDay || (dayOf(i.start) < this.day && lastDay(i) > this.day);
      this.whole = items.filter((i: Item) => all(i));
      this.blocks = place(onDay(items, this.day).filter((i: Item) => !all(i)), this.day);
    });
  }

  build() {
    Column() {
      if (this.whole.length > 0) {
        Column({ space: 4 }) {
          ForEach(this.whole, (i: Item) => {
            Text(i.title).width('100%').fontSize(14).fontWeight(FontWeight.Medium).fontColor(Color.White).maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis }).padding({ left: 12, right: 12, top: 6, bottom: 6 }).borderRadius(14).backgroundColor(i.color)
              .onClick(() => this.onOpen(i))
          }, (i: Item) => `${i.id} ${i.start} ${i.title} ${i.color}`)
        }.padding({ left: LEFT, right: 16, bottom: 8 })
      }
      Scroll(this.scroller) {
        Stack({ alignContent: Alignment.TopStart }) {
          Column() {
            ForEach(Array.from<number, number>({ length: 24 }, (_: number, i: number) => i), (h: number) => {
              Row() {
                Text(hourName(h)).width(LEFT - 8).textAlign(TextAlign.End).fontSize(12).fontColor($r('app.color.quiet')).margin({ top: -8 })
                Divider().color($r('app.color.line')).layoutWeight(1).margin({ left: 8 })
              }.width('100%').height(HIGH).alignItems(VerticalAlign.Top)
              .onClick(() => this.onNew(startOf(this.day) + h * HOUR))
            }, (h: number) => `${h}`)
          }.width('100%')

          ForEach(this.blocks, (b: Block) => {
            Row({ space: 8 }) {
              Column().width(4).height('100%').borderRadius(2).backgroundColor(b.item.color)
              Column({ space: 2 }) {
                Text(b.item.title).fontSize(14).fontWeight(FontWeight.Medium).fontColor($r('app.color.text')).maxLines(b.high < 44 ? 1 : 2)
                  .textOverflow({ overflow: TextOverflow.Ellipsis })
                if (b.high >= 44) {
                  Text(clock(b.item.start) + (b.item.place ? ` · ${b.item.place}` : '')).fontSize(12).fontColor($r('app.color.quiet')).maxLines(1)
                    .textOverflow({ overflow: TextOverflow.Ellipsis })
                }
              }.layoutWeight(1).alignItems(HorizontalAlign.Start)
            }
            .alignItems(VerticalAlign.Top)
            .padding(5)
            .width((this.wide - LEFT - 16) / b.columns - 2)
            .height(b.high)
            .position({ x: LEFT + (this.wide - LEFT - 16) / b.columns * b.column, y: b.top + 1 })
            .borderRadius(12)
            .backgroundColor($r('app.color.block'))
            .border({ width: 1, color: b.item.color })
            .clip(true)
            .onClick(() => this.onOpen(b.item))
          }, (b: Block) => `${b.item.id} ${b.item.start} ${b.item.end} ${b.item.title} ${b.item.color} ${b.column} ${b.columns}`)

          if (this.day === dayOf(this.minute)) {
            Row() {
              Circle().width(9).height(9).fill($r('app.color.now'))
              Divider().color($r('app.color.now')).strokeWidth(2).layoutWeight(1)
            }.width(this.wide - LEFT - 8).position({ x: LEFT - 5, y: (this.minute - startOf(this.day)) / HOUR * HIGH - 4 }).hitTestBehavior(HitTestMode.None)
          }
        }.width('100%').height(24 * HIGH).margin({ top: 10, bottom: this.bottom })
      }
      .layoutWeight(1).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring).align(Alignment.Top)
      .onAppear(() => {
        const h = this.day === today() ? new Date().getHours() - 2 : 7;
        this.scroller.scrollTo({ xOffset: 0, yOffset: Math.max(0, h) * HIGH });
      })
    }.width('100%').height('100%')
    .onAreaChange((_: Area, a: Area) => {
      this.wide = Number(a.width);
    })
  }
}

@Component
export struct DayView {
  @Link @Watch('follow') chosen: number;
  @Prop bottom: number;
  onOpen: (i: Item) => void = () => {};
  onNew: (start: number) => void = () => {};
  @StorageProp('today') now: number = today();
  private pages: Numbers = new Numbers(DAYS);
  private swiper: SwiperController = new SwiperController();
  private shown: number = 0;

  aboutToAppear(): void {
    this.shown = this.chosen;
  }

  follow(): void {
    if (this.chosen !== this.shown) {
      const near = Math.abs(this.chosen - this.shown) < 8;
      this.shown = this.chosen;
      this.swiper.changeIndex(this.chosen, near);
    }
  }

  build() {
    Column() {
      Row() {
        ForEach([0, 1, 2, 3, 4, 5, 6].map((n: number) => weekStart(this.chosen) + n), (d: number, n: number) => {
          Column({ space: 4 }) {
            Text(narrowWeekday((firstWeekday() + n) % 7)).fontSize(13).fontWeight(FontWeight.Medium).fontColor($r('app.color.quiet'))
            Text(`${dateNumber(d)}`).width(38).height(38).textAlign(TextAlign.Center).borderRadius(19).fontSize(18)
              .fontWeight(d === this.chosen || d === this.now ? FontWeight.Bold : FontWeight.Medium)
              .fontColor(d === this.chosen ? Color.White : d === this.now ? $r('app.color.accent') : $r('app.color.text'))
              .backgroundColor(d === this.chosen ? $r('app.color.accent') : Color.Transparent)
          }.layoutWeight(1).onClick(() => {
            this.chosen = d;
          })
        }, (d: number) => `${d}`)
      }.width('100%').padding({ left: 12, right: 12, bottom: 10 })
      .gesture(SwipeGesture({ direction: SwipeDirection.Horizontal }).onAction((e: GestureEvent) => {
        this.chosen += Math.abs(e.angle) < 90 ? -7 : 7;
      }))

      Swiper(this.swiper) {
        LazyForEach(this.pages, (d: number) => {
          Hours({ day: d, bottom: this.bottom, onOpen: this.onOpen, onNew: this.onNew })
        }, (d: number) => `${d}`)
      }
      .index(this.chosen).cachedCount(1).loop(false).indicator(false).duration(300).layoutWeight(1).width('100%')
      .onChange((i: number) => {
        if (i !== this.chosen) {
          this.shown = i;
          this.chosen = i;
        }
      })
    }.width('100%').height('100%')
  }
}
