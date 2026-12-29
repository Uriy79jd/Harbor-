// What is in the calendar. It lives in OpenHarmony's own calendar data (Calendar Kit), so other apps see the same events and the system itself
// sends the reminders, also while this app is closed.
import { calendarManager } from '@kit.CalendarKit';
import { abilityAccessCtrl, common, Permissions } from '@kit.AbilityKit';
import { i18n } from '@kit.LocalizationKit';
import { DAY, dayOf, startOf } from './Days';

export interface Group {                              // one calendar: what the person sees as a kind of event, with its colour
  id: number;
  name: string;
  color: string;
}

export interface Item {                               // one event on one date
  id: number;
  group: number;
  color: string;
  title: string;
  place: string;
  notes: string;
  start: number;
  end: number;
  allDay: boolean;
  repeat: number;                                     // -1 never, else calendarManager.RecurrenceFrequency
  reminder: number;                                   // minutes before, -1 none
  whole: calendarManager.Event | undefined;           // as the system has it
}

interface Preset {
  name: string;
  show: string;
  color: string;
}

const PRESETS: Preset[] = [
  { name: 'harbor.personal', show: 'Personal', color: '#FF0A84FF' },
  { name: 'harbor.work', show: 'Work', color: '#FFFF9F0A' },
  { name: 'harbor.family', show: 'Family', color: '#FF30B65C' },
  { name: 'harbor.other', show: 'Other', color: '#FFBF5AF2' }
];
// Asked for by name, because what is asked for without names comes without the repeats and the reminder.
const KEYS: (keyof calendarManager.Event)[] = ['id', 'type', 'title', 'location', 'startTime', 'endTime', 'isAllDay', 'timeZone', 'reminderTime', 'recurrenceRule', 'description'];
const INSTANCE_KEYS: (keyof calendarManager.Event)[] = KEYS.concat(['instanceStartTime', 'instanceEndTime']);
const RIGHTS: Permissions[] = ['ohos.permission.READ_CALENDAR', 'ohos.permission.WRITE_CALENDAR'];
export const CHANGED: string = 'eventsChanged';       // in AppStorage: a number that grows with every change

export function lastDay(i: Item): number {            // an event that ends at midnight is not on the day that begins then
  return Math.max(dayOf(i.start), dayOf(i.end - 1));
}

function hex(c: number | string | undefined): string {
  if (typeof c === 'number') {
    return '#FF' + (c & 0xFFFFFF).toString(16).padStart(6, '0').toUpperCase();
  }
  return c ? c : '#FF0A84FF';
}

// Dates that were taken out of an event that repeats, as the system gives them back: an object with numbers as names rather than an array, and each
// off by the time zone, because it keeps them in UTC and reads them as local time. Put right they begin at the event's own time of day.
function goneDates(from: number[], start: number): number[] {
  const at = new Date(start), gone: number[] = [];
  for (const v of Object.values(from)) {
    const d = new Date(Number(v));
    const right = d.getHours() === at.getHours() && d.getMinutes() === at.getMinutes();
    gone.push(right ? Number(v) : Date.UTC(d.getFullYear(), d.getMonth(), d.getDate(), d.getHours(), d.getMinutes(), d.getSeconds()));
  }
  return gone;
}

class Store {
  groups: Group[] = [];
  trouble: string = '';                               // why there are no events, for the screen
  private calendars: Map<number, calendarManager.Calendar> = new Map();
  private kept: Map<number, Item[]> = new Map();      // by the first day of a stretch of 7 weeks or less
  private opening: Promise<boolean> | undefined = undefined;

  open(context: common.UIAbilityContext): Promise<boolean> {
    if (!this.opening) {
      this.opening = this.reallyOpen(context).then((ok: boolean) => {
        if (!ok) {
          this.opening = undefined;
        }
        this.changed();
        return ok;
      });
    }
    return this.opening;
  }

  private async reallyOpen(context: common.UIAbilityContext): Promise<boolean> {
    try {
      const answer = await abilityAccessCtrl.createAtManager().requestPermissionsFromUser(context, RIGHTS);
      if (answer.authResults.some((r: number) => r !== 0)) {
        this.trouble = 'Calendar may not read your events. You can allow it in Settings.';
        return false;
      }
      const manager = calendarManager.getCalendarManager(context);
      let all = await manager.getAllCalendars();
      const names = all.map((c: calendarManager.Calendar) => c.getAccount().name);
      for (const p of PRESETS) {
        if (!names.includes(p.name)) {
          const c = await manager.createCalendar({ name: p.name, type: calendarManager.CalendarType.LOCAL, displayName: p.show });
          await c.setConfig({ enableReminder: true, color: p.color });
        }
      }
      all = await manager.getAllCalendars();
      this.calendars.clear();
      this.groups = [];
      for (const c of all) {
        const account = c.getAccount();
        const preset = PRESETS.find((p: Preset) => p.name === account.name);
        this.calendars.set(c.id, c);
        this.groups.push({
          id: c.id,
          name: preset ? preset.show : (account.displayName ? account.displayName : account.name),
          color: preset ? preset.color : hex(c.getConfig().color)
        });
      }
      const order = (g: Group): number => {
        const n = PRESETS.findIndex((p: Preset) => p.show === g.name);
        return n < 0 ? 99 : n;
      };
      this.groups.sort((a: Group, b: Group) => order(a) - order(b));
      this.trouble = '';
      return true;
    } catch (e) {
      this.trouble = `The calendar data did not open (${JSON.stringify(e)}).`;
      console.error('HarborCalendar', this.trouble);
      return false;
    }
  }

  changed(): void {
    this.kept.clear();
    AppStorage.setOrCreate(CHANGED, (AppStorage.get<number>(CHANGED) ?? 0) + 1);
  }

  // Events that touch the days from first on, sorted by their start.
  async days(first: number, count: number): Promise<Item[]> {
    if (!this.opening || !(await this.opening)) {
      return [];
    }
    const key = first * 1000 + count;
    const have = this.kept.get(key);
    if (have) {
      return have;
    }
    const from = startOf(first), to = startOf(first + count);
    const items: Item[] = [];
    for (const g of this.groups) {
      try {
        const found = await this.calendars.get(g.id)!.queryEventInstances(from, to - 1, undefined, INSTANCE_KEYS);
        for (const e of found) {
          items.push(this.item(e, g));
        }
      } catch (e) {
        console.error('HarborCalendar', `events of ${g.name}: ${JSON.stringify(e)}`);
      }
    }
    items.sort((a: Item, b: Item) => a.start === b.start ? b.end - a.end : a.start - b.start);
    if (this.kept.size > 60) {
      this.kept.clear();
    }
    this.kept.set(key, items);
    return items;
  }

  private item(e: calendarManager.Event, g: Group): Item {
    const start = e.instanceStartTime ? e.instanceStartTime : e.startTime;
    const end = e.instanceEndTime ? e.instanceEndTime : start + (e.endTime - e.startTime);
    return {
      id: e.id ?? 0, group: g.id, color: g.color, title: e.title ? e.title : 'New event', place: e.location?.location ?? '', notes: e.description ?? '',
      start: start, end: Math.max(end, start), allDay: e.isAllDay ?? false,
      repeat: e.recurrenceRule ? e.recurrenceRule.recurrenceFrequency : -1,
      reminder: e.reminderTime && e.reminderTime.length > 0 ? e.reminderTime[0] : -1, whole: e
    };
  }

  // The same event with all that the system keeps of it: a list of dates comes without the reminder, and a save would lose it.
  async full(i: Item): Promise<Item> {
    const found = await this.calendars.get(i.group)!.getEvents(calendarManager.EventFilter.filterById([i.id]), KEYS);
    if (found.length === 0) {
      return i;
    }
    const e = found[0];
    if (e.recurrenceRule?.excludedDates) {
      e.recurrenceRule.excludedDates = goneDates(e.recurrenceRule.excludedDates, e.startTime);
    }
    i.whole = e;
    i.notes = e.description ?? '';
    i.reminder = e.reminderTime && e.reminderTime.length > 0 ? e.reminderTime[0] : -1;
    i.repeat = e.recurrenceRule ? e.recurrenceRule.recurrenceFrequency : -1;
    console.info('HarborCalendar', `event ${i.id}: reminders ${JSON.stringify(e.reminderTime)}, rule ${JSON.stringify(e.recurrenceRule)}, ${e.startTime} to ${e.endTime}`);
    return i;
  }

  fresh(start: number): Item {
    return {
      id: 0, group: this.groups.length > 0 ? this.groups[0].id : 0, color: '', title: '', place: '', notes: '', start: start, end: start + 3600000,
      allDay: false, repeat: -1, reminder: 15, whole: undefined
    };
  }

  // Keep what the person wrote. "before" is the date as it was opened: with an event that repeats, all its dates move by as much as this one did.
  async save(i: Item, before: Item): Promise<void> {
    let start = i.start, end = i.end;
    const old = before.whole;
    if (old && old.recurrenceRule && i.repeat >= 0) {
      start = old.startTime + (i.start - before.start);
      end = start + (i.end - i.start);
    }
    const event: calendarManager.Event = {
      timeZone: i18n.getTimeZone().getID(),           // without it repeats are counted in UTC, and an evening's event lands a day early
      type: calendarManager.EventType.NORMAL, title: i.title.trim() ? i.title.trim() : 'New event', startTime: start, endTime: end, isAllDay: i.allDay,
      description: i.notes, location: { location: i.place }, reminderTime: i.reminder >= 0 ? [i.reminder] : []
    };
    if (i.repeat >= 0) {
      const kept = old && old.recurrenceRule && old.recurrenceRule.recurrenceFrequency === i.repeat && dayOf(old.startTime) === dayOf(start);
      event.recurrenceRule = kept ? old.recurrenceRule : { recurrenceFrequency: i.repeat };     // the system adds the weekday or date itself
    }
    const to = this.calendars.get(i.group);
    if (!to) {
      throw new Error('There is no calendar to keep it in.');
    }
    const stays = i.id > 0 && before.group === i.group && !(old && old.recurrenceRule && i.repeat < 0);
    if (stays) {
      event.id = i.id;
      await to.updateEvent(event);
    } else {
      await to.addEvent(event);
      if (i.id > 0) {
        await this.calendars.get(before.group)!.deleteEvent(i.id);
      }
    }
    this.changed();
  }

  async remove(i: Item, onlyThisDate: boolean): Promise<void> {
    const from = this.calendars.get(i.group)!;
    const e = i.whole;
    if (onlyThisDate && e && e.recurrenceRule) {
      const rule = e.recurrenceRule;
      rule.excludedDates = (rule.excludedDates ?? []).concat([i.start]);
      e.recurrenceRule = rule;
      await from.updateEvent(e);
    } else {
      await from.deleteEvent(i.id);
    }
    this.changed();
  }

  async search(words: string): Promise<Item[]> {
    const w = words.trim().toLowerCase();
    const found: Item[] = [];
    if (!w || !this.opening || !(await this.opening)) {
      return found;
    }
    const now = Date.now(), seen: Set<number> = new Set();
    // The next date of each event that fits, or the last one if all are over.
    const all = (await this.days(dayOf(now - 366 * DAY), 2 * 366 + 1));
    const fits = all.filter((i: Item) => i.title.toLowerCase().includes(w) || i.place.toLowerCase().includes(w) || i.notes.toLowerCase().includes(w));
    for (const i of fits.filter((x: Item) => x.end >= now).concat(fits.filter((x: Item) => x.end < now).reverse())) {
      if (!seen.has(i.id)) {
        seen.add(i.id);
        found.push(i);
      }
    }
    return found;
  }
}

export const store: Store = new Store();

export function onDay(items: Item[], day: number): Item[] {
  return items.filter((i: Item) => dayOf(i.start) <= day && lastDay(i) >= day);
}
