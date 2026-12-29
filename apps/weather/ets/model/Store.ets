/* What the app remembers: the places, the unit, and the last forecast of each place, which the widgets show too. */
import preferences from '@ohos.data.preferences';
import systemDateTime from '@ohos.systemDateTime';
import formProvider from '@ohos.app.form.formProvider';
import common from '@ohos.app.ability.common';
import { fetchForecast, findPlaces, Forecast, Place } from './Forecast';
import { formData } from './FormData';

const FILE: string = 'weather';
/** A forecast younger than this (seconds) is not fetched again. */
const FRESH: number = 600;

export function keyOf(p: Place): string {
  return `${p.lat.toFixed(2)} ${p.lon.toFixed(2)}`;
}

class Store {
  private p: preferences.Preferences | undefined = undefined;

  open(context: common.Context): void {
    // the widgets run in a program of their own: do not trust what this one remembers from before
    preferences.removePreferencesFromCacheSync(context, FILE);
    this.p = preferences.getPreferencesSync(context, { name: FILE });
  }

  private get<T>(key: string, or: T): T {
    try {
      const s: string = this.p?.getSync(key, '') as string;
      return s ? JSON.parse(s) as T : or;
    } catch (e) {
      return or;
    }
  }

  private put(key: string, value: string): void {
    this.p?.putSync(key, value);
    this.p?.flush().catch((): void => {});
  }

  places(): Place[] {
    return this.get<Place[]>('places', []);
  }

  setPlaces(all: Place[]): void {
    this.put('places', JSON.stringify(all));
  }

  zone(): string {
    try {
      return systemDateTime.getTimezoneSync();
    } catch (e) {
      return '';
    }
  }

  fahrenheit(): boolean {
    const usual: boolean = /^(America\/(New_York|Detroit|Chicago|Denver|Phoenix|Los_Angeles|Anchorage|Boise|Indiana|Kentucky|North_Dakota|Menominee)|Pacific\/Honolulu)/.test(this.zone());
    return this.get<string>('unit', usual ? 'f' : 'c') === 'f';
  }

  setFahrenheit(yes: boolean): void {
    this.put('unit', JSON.stringify(yes ? 'f' : 'c'));
  }

  last(p: Place): Forecast | undefined {
    return this.get<Forecast | undefined>(`forecast ${keyOf(p)}`, undefined);
  }

  /** The first place is the one the clock is set to: its zone is named after a city. */
  async firstPlace(): Promise<Place | undefined> {
    const zone: string = this.zone();
    const city: string = (zone.split('/').pop() ?? '').replace(/_/g, ' ');
    if (!zone.includes('/') || !city) {
      return undefined;
    }
    const there: Place[] = await findPlaces(city, zone);
    return there.length > 0 ? there[0] : undefined;
  }

  async forecast(p: Place, anyway: boolean = false): Promise<Forecast> {
    const old: Forecast | undefined = this.last(p);
    if (old && !anyway && Date.now() / 1000 - old.fetched < FRESH && Date.now() / 1000 >= old.fetched) {
      return old;
    }
    const f: Forecast = await fetchForecast(p);
    this.put(`forecast ${keyOf(p)}`, JSON.stringify(f));
    return f;
  }

  forget(p: Place): void {
    this.p?.deleteSync(`forecast ${keyOf(p)}`);
  }

  /* the widgets that are on the home and lock screen */
  forms(): string[] {
    return this.get<string[]>('forms', []);
  }

  addForm(id: string): void {
    this.put('forms', JSON.stringify([...this.forms().filter((f: string) => f !== id), id]));
  }

  removeForm(id: string): void {
    this.put('forms', JSON.stringify(this.forms().filter((f: string) => f !== id)));
  }

  /** Gives every widget the newest forecast of the first place. */
  tellForms(): void {
    const p: Place | undefined = this.places()[0];
    for (const id of this.forms()) {
      formProvider.updateForm(id, formData(p, p ? this.last(p) : undefined, this.fahrenheit())).catch((): void => {});
    }
  }
}

export const store: Store = new Store();
