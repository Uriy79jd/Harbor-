// What comes, day after day, and what a search finds.
import { Item, onDay, store } from '../model/Store';
import { longDay, today } from '../model/Days';
import { EventCard, Nothing } from './Events';

const STEP: number = 42;            // days that are read at once
const MOST: number = 420;

class Section {
  day: number;
  items: Item[];

  constructor(day: number, items: Item[]) {
    this.day = day;
    this.items = items;
  }

  key(): string {
    return `${this.day} ` + this.items.map((i: Item) => `${i.id}${i.title}${i.start}${i.end}${i.color}${i.place}`).join('|');
  }
}

export function dayTitle(day: number, now: number): string {
  return day === now ? `Today · ${longDay(day)}` : day === now + 1 ? `Tomorrow · ${longDay(day)}` : longDay(day);
}

@Component
export struct Agenda {
  @Prop bottom: number;
  @Prop @Watch('load') words: string = '';
  onOpen: (i: Item) => void = () => {};
  @StorageProp('eventsChanged') @Watch('load') changes: number = 0;
  @StorageProp('today') @Watch('load') now: number = today();
  @State sections: Section[] = [];
  @State found: Item[] = [];
  @State ready: boolean = false;
  private count: number = STEP;
  private turn: number = 0;

  aboutToAppear(): void {
    this.load();
  }

  async load(): Promise<void> {
    const turn = ++this.turn;
    if (this.words.trim()) {
      const found = await store.search(this.words);
      if (turn === this.turn) {
        this.found = found;
        this.ready = true;
      }
      return;
    }
    const items = await store.days(this.now, this.count);
    const sections: Section[] = [];
    for (let d = this.now; d < this.now + this.count; d++) {
      const here = onDay(items, d);
      if (here.length > 0) {
        sections.push(new Section(d, here));
      }
    }
    if (turn !== this.turn) {
      return;
    }
    if (sections.length < 5 && this.count < MOST) {   // little to show: look further ahead
      this.count = Math.min(this.count * 2, MOST);
      return this.load();
    }
    this.sections = sections;
    this.ready = true;
  }

  @Builder
  Head(day: number) {
    Text(dayTitle(day, this.now)).width('100%').fontSize(15).fontWeight(FontWeight.Bold)
      .fontColor(day === this.now ? $r('app.color.accent') : $r('app.color.quiet')).padding({ left: 4, top: 14, bottom: 8 })
  }

  build() {
    Column() {
      if (this.words.trim()) {
        if (this.found.length > 0) {
          List({ space: 8 }) {
            ForEach(this.found, (i: Item) => {
              ListItem() {
                EventCard({ item: i, day: -1, withDate: true, onOpen: this.onOpen })
              }
            }, (i: Item) => `${i.id} ${i.start} ${i.title} ${i.color}`)
          }.width('100%').height('100%').padding({ left: 16, right: 16, top: 8 }).contentEndOffset(this.bottom).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring)
        } else if (this.ready) {
          Nothing({ text: 'No event has these words.' })
        }
      } else if (this.sections.length > 0) {
        List() {
          ForEach(this.sections, (s: Section) => {
            ListItemGroup({ header: this.Head(s.day), space: 8 }) {
              ForEach(s.items, (i: Item) => {
                ListItem() {
                  EventCard({ item: i, day: s.day, onOpen: this.onOpen })
                }
              }, (i: Item) => `${i.id} ${i.start} ${i.title} ${i.color}`)
            }
          }, (s: Section) => s.key())
        }.width('100%').height('100%').padding({ left: 16, right: 16 }).contentEndOffset(this.bottom).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring)
        .onReachEnd(() => {
          if (this.ready && this.count < MOST) {
            this.count = Math.min(this.count + STEP, MOST);
            this.load();
          }
        })
      } else if (this.ready) {
        Nothing({ text: 'Nothing is coming up. Tap + to add an event.' })
      }
    }.width('100%').height('100%')
  }
}
