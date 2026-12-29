// A sheet to write a new event or change one.
import { GlassButton } from '../common/Glass';
import { Group, Item, lastDay, store } from '../model/Store';
import { clock, DAY, dayOf, HOUR, mediumDay, startOf } from '../model/Days';

const REPEATS: string[] = ['Never', 'Every day', 'Every week', 'Every month', 'Every year'];
const REPEAT_KINDS: number[] = [-1, 3, 2, 1, 0];      // the same as calendarManager.RecurrenceFrequency
const REMINDERS: number[] = [-1, 0, 5, 15, 30, 60, 1440];
const REMINDER_NAMES: string[] = ['None', 'At the start', '5 minutes before', '15 minutes before', '30 minutes before', '1 hour before', '1 day before'];

// What the builders below get, each as one object: only then ArkUI draws them again when something in it changes.
interface PillOf {
  text: string;
  name: string;
}

interface WhenOf {
  label: string;
  which: string;
  ms: number;
  day: number;
}

interface ChoiceOf {
  label: string;
  value: string;
  names: string[];
  chosen: number;
  choose: (n: number) => void;
}

function copy(i: Item): Item {
  return {
    id: i.id, group: i.group, color: i.color, title: i.title === 'New event' ? '' : i.title, place: i.place, notes: i.notes, start: i.start, end: i.end,
    allDay: i.allDay, repeat: i.repeat, reminder: i.reminder, whole: i.whole
  };
}

@Component
export struct Editor {
  item: Item = store.fresh(Date.now());
  onDone: () => void = () => {};
  @StorageProp('roomBottom') bottom: number = 48;
  @State draft: Item = store.fresh(0);
  @State picker: string = '';                         // which date or time is open
  @State wrong: string = '';
  @State busy: boolean = false;
  @State deleting: boolean = false;

  aboutToAppear(): void {
    this.draft = copy(this.item);
  }

  // The end keeps its distance when the start moves, and never comes before the start.
  setStart(ms: number): void {
    const length = this.draft.end - this.draft.start;
    this.draft.start = ms;
    this.draft.end = ms + length;
  }

  setEnd(ms: number): void {
    this.draft.end = Math.max(ms, this.draft.start);
  }

  at(day: number, of: number): number {               // this day, at the time that "of" has
    const d = new Date(startOf(day)), t = new Date(of);
    return new Date(d.getFullYear(), d.getMonth(), d.getDate(), t.getHours(), t.getMinutes()).getTime();
  }

  async save(): Promise<void> {
    if (this.busy) {
      return;
    }
    this.busy = true;
    const d = copy(this.draft);
    if (d.allDay) {
      d.start = startOf(dayOf(this.draft.start));
      d.end = startOf(this.endDay() + 1);
    }
    try {
      await store.save(d, this.item);
      this.onDone();
    } catch (e) {
      this.wrong = `This was not saved: ${(e as Error).message ?? JSON.stringify(e)}`;
    }
    this.busy = false;
  }

  async remove(onlyThisDate: boolean): Promise<void> {
    try {
      await store.remove(this.item, onlyThisDate);
      this.onDone();
    } catch (e) {
      this.wrong = `This was not deleted: ${(e as Error).message ?? JSON.stringify(e)}`;
    }
  }

  endDay(): number {                                  // the last day of the event
    return Math.max(dayOf(this.draft.start), dayOf(this.draft.allDay && this.draft.end > this.draft.start ? this.draft.end - 1 : this.draft.end));
  }

  setAllDay(on: boolean): void {
    if (on === this.draft.allDay) {
      return;
    }
    const first = dayOf(this.draft.start), last = lastDay(this.draft);
    this.draft.allDay = on;
    if (on) {
      this.draft.start = startOf(first);
      this.draft.end = startOf(last + 1);
      this.draft.reminder = this.draft.reminder >= 0 ? 0 : -1;
    } else {
      const hour = new Date().getHours() + 1;
      this.draft.start = startOf(first) + Math.min(hour, 22) * HOUR;
      this.draft.end = startOf(last) + (Math.min(hour, 22) + 1) * HOUR;
    }
    this.picker = '';
  }

  @Builder
  Pill(p: PillOf) {
    Text(p.text).fontSize(15).fontColor(this.picker === p.name ? $r('app.color.accent') : $r('app.color.text'))
      .padding({ left: 11, right: 11, top: 7, bottom: 7 }).borderRadius(12).backgroundColor($r('app.color.field'))
      .onClick(() => {
        this.getUIContext().getFocusController().clearFocus();
        this.getUIContext().animateTo({ duration: 220, curve: Curve.Friction }, () => {
          this.picker = this.picker === p.name ? '' : p.name;
        });
      })
  }

  @Builder
  When(w: WhenOf) {
    Row({ space: 8 }) {
      Text(w.label).fontSize(16).fontColor($r('app.color.text')).layoutWeight(1)
      this.Pill({ text: mediumDay(w.day), name: `${w.which} date` })
      if (!this.draft.allDay) {
        this.Pill({ text: clock(w.ms), name: `${w.which} time` })
      }
    }.width('100%').height(52).padding({ left: 16, right: 12 })
  }

  @Builder
  Pickers(which: string) {
    if (this.picker === `${which} date`) {
      DatePicker({ start: new Date(1970, 0, 1), end: new Date(2169, 11, 31), selected: new Date(startOf(which === 'start' ? dayOf(this.draft.start) : this.endDay())) })
        .height(170)
        .onDateChange((d: Date) => {
          const day = Math.floor(Date.UTC(d.getFullYear(), d.getMonth(), d.getDate()) / DAY);
          if (which === 'start') {
            const last = this.endDay() + day - dayOf(this.draft.start);
            this.draft.start = this.at(day, this.draft.start);
            this.draft.end = this.draft.allDay ? startOf(last + 1) : this.at(last, this.draft.end);
          } else {
            this.setEnd(this.draft.allDay ? startOf(Math.max(day, dayOf(this.draft.start)) + 1) : this.at(day, this.draft.end));
          }
        })
    } else if (this.picker === `${which} time`) {
      TimePicker({ selected: new Date(which === 'start' ? this.draft.start : this.draft.end) })
        .height(170)
        .onChange((t: TimePickerResult) => {
          const day = new Date(which === 'start' ? this.draft.start : this.draft.end);
          const ms = new Date(day.getFullYear(), day.getMonth(), day.getDate(), t.hour, t.minute).getTime();
          if (which === 'start') {
            this.setStart(ms);
          } else {
            this.setEnd(ms);
          }
        })
    }
  }

  @Builder
  Choice(c: ChoiceOf) {
    Row() {
      Text(c.label).fontSize(16).fontColor($r('app.color.text')).layoutWeight(1)
      Select(c.names.map((v: string): SelectOption => ({ value: v }))).value(c.value).selected(c.chosen)
        .font({ size: 15 }).fontColor($r('app.color.quiet')).backgroundColor(Color.Transparent)
        .onSelect((n: number) => c.choose(n))
    }.width('100%').height(52).padding({ left: 16, right: 4 })
  }

  build() {
    Column() {
      Row() {
        GlassButton({ w: 44, h: 44, corner: 22, symbol: $r('sys.symbol.xmark'), ink: $r('app.color.text'), hint: 'Close', onPress: () => this.onDone() })
        Text(this.item.id > 0 ? 'Event' : 'New event').layoutWeight(1).textAlign(TextAlign.Center).fontSize(18).fontWeight(FontWeight.Bold).fontColor($r('app.color.text'))
        GlassButton({ w: 44, h: 44, corner: 22, symbol: $r('sys.symbol.checkmark'), ink: '#FFFFFF', tint: '#E60A84FF', dim: this.busy, hint: 'Save', onPress: () => {
          this.save();
        } })
      }.width('100%').padding({ left: 16, right: 16, top: 14, bottom: 12 })

      Scroll() {
        Column({ space: 12 }) {
          if (this.wrong) {
            Text(this.wrong).fontSize(14).fontColor($r('app.color.now')).width('100%').padding({ left: 4, right: 4 })
          }
          Column() {
            TextInput({ text: this.draft.title, placeholder: 'Title' }).fontSize(18).height(54).backgroundColor(Color.Transparent).borderRadius(0)
              .fontColor($r('app.color.text')).placeholderColor($r('app.color.faint')).padding({ left: 16, right: 16 })
              .onChange((v: string) => {
                this.draft.title = v;
              })
            Divider().color($r('app.color.line')).margin({ left: 16 })
            TextInput({ text: this.draft.place, placeholder: 'Place' }).fontSize(16).height(50).backgroundColor(Color.Transparent).borderRadius(0)
              .fontColor($r('app.color.text')).placeholderColor($r('app.color.faint')).padding({ left: 16, right: 16 })
              .onChange((v: string) => {
                this.draft.place = v;
              })
          }.borderRadius(22).backgroundColor($r('app.color.card')).border({ width: 1, color: $r('app.color.edge') })

          Column() {
            Row() {
              Text('All day').fontSize(16).fontColor($r('app.color.text')).layoutWeight(1)
              Toggle({ type: ToggleType.Switch, isOn: this.draft.allDay }).selectedColor($r('app.color.accent')).onChange((on: boolean) => this.setAllDay(on))
            }.width('100%').height(52).padding({ left: 16, right: 12 })
            Divider().color($r('app.color.line')).margin({ left: 16 })
            this.When({ label: 'Starts', which: 'start', ms: this.draft.start, day: dayOf(this.draft.start) })
            this.Pickers('start')
            Divider().color($r('app.color.line')).margin({ left: 16 })
            this.When({ label: 'Ends', which: 'end', ms: this.draft.end, day: this.endDay() })
            this.Pickers('end')
          }.borderRadius(22).backgroundColor($r('app.color.card')).border({ width: 1, color: $r('app.color.edge') })

          Row({ space: 8 }) {
            ForEach(store.groups.slice(0, 4), (g: Group) => {
              Row({ space: 6 }) {
                Circle().width(10).height(10).fill(g.color)
                Text(g.name).fontSize(14).fontColor($r('app.color.text')).maxLines(1)
              }.height(40).layoutWeight(1).justifyContent(FlexAlign.Center).borderRadius(20)
              .backgroundColor($r('app.color.card')).border({ width: this.draft.group === g.id ? 2 : 1, color: this.draft.group === g.id ? g.color : $r('app.color.edge') })
              .onClick(() => {
                this.draft.group = g.id;
              })
            }, (g: Group) => `${g.id}`)
          }.width('100%')

          Column() {
            this.Choice({ label: 'Repeats', value: REPEATS[REPEAT_KINDS.indexOf(this.draft.repeat)], names: REPEATS, chosen: REPEAT_KINDS.indexOf(this.draft.repeat),
              choose: (n: number) => {
                this.draft.repeat = REPEAT_KINDS[n];
              } })
            Divider().color($r('app.color.line')).margin({ left: 16 })
            this.Choice({ label: 'Reminder',
              value: REMINDERS.includes(this.draft.reminder) ? REMINDER_NAMES[REMINDERS.indexOf(this.draft.reminder)] : `${this.draft.reminder} minutes before`,
              names: REMINDER_NAMES, chosen: Math.max(0, REMINDERS.indexOf(this.draft.reminder)), choose: (n: number) => {
                this.draft.reminder = REMINDERS[n];
              } })
          }.borderRadius(22).backgroundColor($r('app.color.card')).border({ width: 1, color: $r('app.color.edge') })

          TextArea({ text: this.draft.notes, placeholder: 'Notes' }).fontSize(16).constraintSize({ minHeight: 96 }).borderRadius(22).padding(16)
            .fontColor($r('app.color.text')).placeholderColor($r('app.color.faint')).backgroundColor($r('app.color.card')).border({ width: 1, color: $r('app.color.edge') })
            .onChange((v: string) => {
              this.draft.notes = v;
            })

          if (this.item.id > 0) {
            if (this.deleting) {
              if (this.item.repeat >= 0) {
                this.Delete('Delete only this date', () => {
                  this.remove(true);
                })
              }
              this.Delete(this.item.repeat >= 0 ? 'Delete all its dates' : 'Yes, delete it', () => {
                this.remove(false);
              })
            } else {
              this.Delete('Delete event', () => {
                this.deleting = true;
              })
            }
          }
        }.padding({ left: 16, right: 16, top: 2, bottom: this.bottom + 24 })
      }.layoutWeight(1).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring).align(Alignment.Top)
    }.width('100%').height('100%')
  }

  @Builder
  Delete(text: string, act: () => void) {
    Button(text).width('100%').height(50).fontSize(16).fontColor($r('app.color.now')).backgroundColor($r('app.color.card')).onClick(act)
  }
}
