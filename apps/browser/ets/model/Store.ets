// What the browser remembers: settings, favourites, history and the open tabs. One JSON file each in the app's own folder.
import { fileIo } from '@kit.CoreFileKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { samePage } from './Address';

const MOST = 2000;                  // pages in the history

export function say(what: string): void {
  hilog.info(0x4842, 'Browser', '%{public}s', what);
}

@ObservedV2
export class Place {
  title: string;
  address: string;
  time: number;
  visits: number;

  constructor(title: string, address: string, time: number = Date.now(), visits: number = 1) {
    this.title = title;
    this.address = address;
    this.time = time;
    this.visits = visits;
  }
}

/** As a place stands in a file. */
interface Entry {
  title: string;
  address: string;
  time: number;
  visits: number;
}

interface SavedSettings {
  engine: number;
  blockAds: boolean;
  scripts: boolean;
  darkPages: boolean;
  zoom: number;
  keepTabs: boolean;
}

export interface SavedTab {
  title: string;
  address: string;
}

export interface SavedTabs {
  tabs: SavedTab[];
  current: number;
}

@ObservedV2
export class Settings {
  @Trace engine: number = 0;
  @Trace blockAds: boolean = true;
  @Trace scripts: boolean = true;
  @Trace darkPages: boolean = false;
  @Trace zoom: number = 100;
  @Trace keepTabs: boolean = true;
}

@ObservedV2
export class Store {
  settings: Settings = new Settings();
  @Trace favourites: Place[] = [];
  @Trace history: Place[] = [];
  private folder: string = '';
  private waiting: Map<string, number> = new Map();

  open(folder: string): void {
    this.folder = folder;
    const s = this.read('settings.json') as SavedSettings | undefined;
    if (s) {
      this.settings.engine = s.engine ?? 0;
      this.settings.blockAds = s.blockAds ?? true;
      this.settings.scripts = s.scripts ?? true;
      this.settings.darkPages = s.darkPages ?? false;
      this.settings.zoom = s.zoom ?? 100;
      this.settings.keepTabs = s.keepTabs ?? true;
    }
    const known = this.places('favourites.json');
    this.favourites = known ?? [
      new Place('Wikipedia', 'https://www.wikipedia.org/'),
      new Place('OpenHarmony', 'https://www.openharmony.cn/'),
      new Place('GitHub', 'https://github.com/'),
      new Place('BBC News', 'https://www.bbc.com/news'),
      new Place('YouTube', 'https://m.youtube.com/')
    ];
    this.history = this.places('history.json') ?? [];
  }

  private read(name: string): Object | undefined {
    try {
      return JSON.parse(fileIo.readTextSync(this.folder + '/' + name)) as Object;
    } catch (e) {
      return undefined;             // the first start
    }
  }

  private places(name: string): Place[] | undefined {
    const found = this.read(name) as Entry[] | undefined;
    return Array.isArray(found) ? found.map((e: Entry) => new Place(e.title, e.address, e.time, e.visits)) : undefined;
  }

  private write(name: string, text: string): void {
    try {
      // First beside it, then in its place: a program that is ended while it writes loses nothing.
      const path = this.folder + '/' + name;
      const file = fileIo.openSync(path + '.new', fileIo.OpenMode.READ_WRITE | fileIo.OpenMode.CREATE | fileIo.OpenMode.TRUNC);
      fileIo.writeSync(file.fd, text);
      fileIo.closeSync(file);
      fileIo.renameSync(path + '.new', path);
    } catch (e) {
      say('could not keep ' + name + ': ' + JSON.stringify(e));
    }
  }

  private soon(name: string, text: () => string): void {
    const before = this.waiting.get(name);
    if (before !== undefined) {
      clearTimeout(before);
    }
    this.waiting.set(name, setTimeout(() => {
      this.waiting.delete(name);
      this.write(name, text());
    }, 600));
  }

  keepSettings(): void {
    const s = this.settings;
    this.soon('settings.json', () => {
      const saved: SavedSettings = { engine: s.engine, blockAds: s.blockAds, scripts: s.scripts, darkPages: s.darkPages, zoom: s.zoom, keepTabs: s.keepTabs };
      return JSON.stringify(saved);
    });
  }

  private keepPlaces(name: string, list: () => Place[]): void {
    this.soon(name, () => JSON.stringify(list().map((p: Place): Entry => {
      const e: Entry = { title: p.title, address: p.address, time: p.time, visits: p.visits };
      return e;
    })));
  }

  keepTabs(tabs: SavedTabs): void {
    this.soon('tabs.json', () => JSON.stringify(tabs));
  }

  tabs(): SavedTabs | undefined {
    return this.read('tabs.json') as SavedTabs | undefined;
  }

  isFavourite(address: string): boolean {
    return this.favourites.some((p: Place) => samePage(p.address, address));
  }

  toggleFavourite(title: string, address: string): boolean {
    const was = this.isFavourite(address);
    this.favourites = was ? this.favourites.filter((p: Place) => !samePage(p.address, address)) : [...this.favourites, new Place(title || address, address)];
    this.keepPlaces('favourites.json', () => this.favourites);
    return !was;
  }

  /** A page was opened. The newest comes first, and each page stands there once. */
  visited(title: string, address: string): void {
    const before = this.history.find((p: Place) => p.address === address);
    const rest = this.history.filter((p: Place) => p.address !== address);
    this.history = [new Place(title || before?.title || address, address, Date.now(), (before?.visits ?? 0) + 1), ...rest].slice(0, MOST);
    this.keepPlaces('history.json', () => this.history);
  }

  named(title: string, address: string): void {
    if (this.history.length > 0 && this.history[0].address === address && this.history[0].title !== title) {
      const first = this.history[0];
      this.history = [new Place(title, address, first.time, first.visits), ...this.history.slice(1)];
      this.keepPlaces('history.json', () => this.history);
    }
  }

  forget(place: Place): void {
    this.history = this.history.filter((p: Place) => p !== place);
    this.keepPlaces('history.json', () => this.history);
  }

  forgetAll(): void {
    this.history = [];
    this.keepPlaces('history.json', () => this.history);
  }

  /** Favourites and visited pages that fit what is being typed, the most visited first. */
  matching(typed: string, most: number): Place[] {
    const words = typed.trim().toLowerCase().split(/\s+/).filter((w: string) => w.length > 0);
    if (words.length === 0) {
      return [];
    }
    const fits = (p: Place): boolean => {
      const text = (p.title + ' ' + p.address).toLowerCase();
      return words.every((w: string) => text.includes(w));
    };
    const favourites = this.favourites.filter(fits);
    const seen = this.history.filter((p: Place) => fits(p) && !favourites.some((f: Place) => samePage(f.address, p.address)));
    seen.sort((a: Place, b: Place) => b.visits - a.visits || b.time - a.time);
    return [...favourites, ...seen].slice(0, most);
  }
}

export const store: Store = new Store();
