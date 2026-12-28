// Events as cards, for a day and for the list of what comes.
import { Item, lastDay } from '../model/Store';
import { clock, dayOf, mediumDay } from '../model/Days';

export function timesOf(i: Item, day: number): string {
  const first = dayOf(i.start), last = lastDay(i);
  if (i.allDay || (first < day && last > day)) {
    return 'All day';
  }
  if (first === last) {
    return i.end > i.start ? `${clock(i.start)} – ${clock(i.end)}` : clock(i.start);
  }
  return first === day ? `From ${clock(i.start)}` : last === day ? `Until ${clock(i.end)}` : `${mediumDay(first)}, ${clock(i.start)}`;
}

@Component
export struct EventCard {
  @Prop item: Item;
  @Prop day: number;
  @Prop withDate: boolean = false;
  onOpen: (i: Item) => void = () => {};

  build() {
    Row({ space: 12 }) {
      Column().width(4).height('100%').borderRadius(2).backgroundColor(this.item.color)
      Column({ space: 3 }) {
        Text(this.item.title).fontSize(17).fontWeight(FontWeight.Medium).fontColor($r('app.color.text')).maxLines(2).textOverflow({ overflow: TextOverflow.Ellipsis })
        Text((this.withDate ? `${mediumDay(dayOf(this.item.start))} · ` : '') + timesOf(this.item, this.day)).fontSize(14).fontColor($r('app.color.quiet'))
        if (this.item.place) {
          Text(this.item.place).fontSize(14).fontColor($r('app.color.quiet')).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis })
        }
      }.layoutWeight(1).alignItems(HorizontalAlign.Start)
      if (this.item.repeat >= 0) {
        SymbolGlyph($r('sys.symbol.repeat')).fontSize(18).fontColor([$r('app.color.quiet')])
      }
    }
    .width('100%')
    .height('auto')
    .constraintSize({ minHeight: 60 })
    .padding({ left: 14, right: 14, top: 11, bottom: 11 })
    .borderRadius(20)
    .backgroundColor($r('app.color.card'))
    .border({ width: 1, color: $r('app.color.edge') })
    .onClick(() => this.onOpen(this.item))
  }
}

@Component
export struct Nothing {
  @Prop text: string;

  build() {
    Column({ space: 8 }) {
      SymbolGlyph($r('sys.symbol.calendar')).fontSize(34).fontColor([$r('app.color.faint')])
      Text(this.text).fontSize(15).fontColor($r('app.color.quiet')).textAlign(TextAlign.Center)
    }.width('100%').padding({ top: 28, left: 32, right: 32 })
  }
}
