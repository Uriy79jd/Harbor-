// Days as numbers: day 0 is Thursday, 1 January 1970, in the calendar on the wall. Months are counted the same way from January 1970.
import { i18n } from '@kit.LocalizationKit';

export const HOUR: number = 3600000;
export const DAY: number = 24 * HOUR;
export const MONTHS: number = 200 * 12;       // 1970 to 2169
export const DAYS: number = Math.floor(Date.UTC(2170, 0, 1) / DAY);

export function dayOf(ms: number): number {
  const d = new Date(ms);
  return Math.floor(Date.UTC(d.getFullYear(), d.getMonth(), d.getDate()) / DAY);
}

// When a day begins here: midnight, also where the clocks change.
export function startOf(day: number): number {
  const u = new Date(day * DAY);
  return new Date(u.getUTCFullYear(), u.getUTCMonth(), u.getUTCDate()).getTime();
}

export function today(): number {
  return dayOf(Date.now());
}

export function dateNumber(day: number): number {
  return new Date(day * DAY).getUTCDate();
}

export function weekday(day: number): number {        // 0 is Sunday
  return (((day + 4) % 7) + 7) % 7;
}

export function monthOf(day: number): number {
  const u = new Date(day * DAY);
  return (u.getUTCFullYear() - 1970) * 12 + u.getUTCMonth();
}

export function yearOf(month: number): number {
  return 1970 + Math.floor(month / 12);
}

export function firstOf(month: number): number {
  return Math.floor(Date.UTC(yearOf(month), month % 12, 1) / DAY);
}

let first: number = -1;

export function firstWeekday(): number {              // 0 is Sunday, as the region of the system has it
  if (first < 0) {
    try {
      first = i18n.getCalendar(i18n.System.getSystemLocale()).getFirstDayOfWeek() - 1;
    } catch (e) {
      first = 0;
    }
    first = first >= 0 && first < 7 ? first : 0;
  }
  return first;
}

export function weekStart(day: number): number {
  return day - (weekday(day) - firstWeekday() + 7) % 7;
}

export function gridStart(month: number): number {    // the first day in the first row of a month
  return weekStart(firstOf(month));
}

export function rowsOf(month: number): number {
  return Math.ceil((firstOf(month + 1) - gridStart(month)) / 7);
}

const kept: Map<string, Intl.DateTimeFormat> = new Map();

function format(kind: string, options: Intl.DateTimeFormatOptions): Intl.DateTimeFormat {
  let f = kept.get(kind);
  if (!f) {
    f = new Intl.DateTimeFormat(i18n.System.getSystemLocale(), options);
    kept.set(kind, f);
  }
  return f;
}

export function monthName(month: number): string {
  return format('month', { month: 'long' }).format(new Date(startOf(firstOf(month))));
}

export function shortMonthName(month: number): string {
  return format('mon', { month: 'short' }).format(new Date(startOf(firstOf(month))));
}

export function longDay(day: number): string {        // Monday, December 28
  return format('long', { weekday: 'long', month: 'long', day: 'numeric' }).format(new Date(startOf(day)));
}

export function mediumDay(day: number): string {      // Mon, Dec 28, 2026
  return format('medium', { weekday: 'short', month: 'short', day: 'numeric', year: 'numeric' }).format(new Date(startOf(day)));
}

export function narrowWeekday(n: number): string {    // 4 January 1970 was a Sunday
  return format('narrow', { weekday: 'narrow' }).format(new Date(startOf(3 + n)));
}

export function clock(ms: number): string {
  const h12 = !i18n.System.is24HourClock();
  return format(h12 ? '12' : '24', { hour: h12 ? 'numeric' : '2-digit', minute: '2-digit', hour12: h12 }).format(new Date(ms));
}

export function hourName(h: number): string {
  if (i18n.System.is24HourClock()) {
    return `${h < 10 ? '0' : ''}${h}:00`;
  }
  return `${h % 12 === 0 ? 12 : h % 12} ${h < 12 ? 'AM' : 'PM'}`;
}
