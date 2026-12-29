// The tabs, and what can be done with them. A page's view costs an iPhone a lot of memory, so only the tabs used last keep theirs (LIVE of them);
// the others remember where they were and come back when they are chosen.
import { webview } from '@kit.ArkWeb';
import { image } from '@kit.ImageKit';
import { addressFor, siteOf } from './Address';
import { SavedTab, SavedTabs, say, store } from './Store';

const LIVE = 3;
const DESKTOP = 'Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/132.0.0.0 Safari/537.36';

let count = 0;

@ObservedV2
export class Tab {
  id: number = ++count;
  private: boolean;
  @Trace address: string = '';
  @Trace title: string = '';
  @Trace progress: number = 100;
  @Trace canBack: boolean = false;
  @Trace canForward: boolean = false;
  @Trace start: boolean = true;     // the start page lies over it
  @Trace view: number = 0;          // which view it has; 0 for none
  @Trace failure: string = '';
  @Trace secure: boolean = true;
  @Trace picture: image.PixelMap | undefined = undefined;
  @Trace icon: image.PixelMap | undefined = undefined;
  @Trace color: string = '';        // of the page's edge
  @Trace colorIsDark: boolean = false;
  @Trace desktop: boolean = false;
  @Trace found: number = 0;
  @Trace foundAt: number = 0;
  controller: webview.WebviewController = new webview.WebviewController();
  used: number = 0;
  wanted: string = '';              // to load as soon as there is a view
  typed: boolean = false;           // https:// was our guess, not what someone wrote
  state: Uint8Array | undefined = undefined;
  ready: boolean = false;

  constructor(isPrivate: boolean) {
    this.private = isPrivate;
  }

  name(): string {
    return this.address === '' ? 'Start page' : (this.title || siteOf(this.address));
  }
}

@ObservedV2
export class Browser {
  @Trace tabs: Tab[] = [];
  @Trace current: Tab = new Tab(false);
  @Trace closed: SavedTab[] = [];
  private clock: number = 0;

  begin(address: string): void {
    const saved = store.settings.keepTabs ? store.tabs() : undefined;
    for (const t of saved?.tabs ?? []) {
      const tab = new Tab(false);
      tab.address = tab.wanted = t.address;
      tab.title = t.title;
      tab.start = t.address === '';
      this.tabs.push(tab);
    }
    if (address !== '' || this.tabs.length === 0) {
      this.open(address, false);
    } else {
      this.select(this.tabs[Math.min(Math.max(saved?.current ?? 0, 0), this.tabs.length - 1)]);
    }
  }

  open(address: string, isPrivate: boolean, behind: boolean = false): Tab {
    const tab = new Tab(isPrivate);
    const at = this.tabs.indexOf(this.current);
    this.tabs.splice(at < 0 ? this.tabs.length : at + 1, 0, tab);
    if (address !== '') {
      tab.start = false;
      tab.address = tab.wanted = address;
    }
    if (behind) {
      this.keep();                  // it loads when it is chosen
    } else {
      this.select(tab);
    }
    return tab;
  }

  select(tab: Tab): void {
    const before = this.current;
    if (before !== tab && before.view > 0) {
      this.quietly(() => before.controller.onInactive());
    }
    this.current = tab;
    tab.used = ++this.clock;
    if (!tab.start && tab.view === 0) {
      this.giveView(tab);
    } else if (tab.view > 0 && tab.ready) {
      this.quietly(() => tab.controller.onActive());
    }
    this.keep();
  }

  close(tab: Tab): void {
    const at = this.tabs.indexOf(tab);
    if (at < 0) {
      return;
    }
    if (!tab.private && tab.address !== '') {
      const saved: SavedTab = { title: tab.name(), address: tab.address };
      this.closed = [saved, ...this.closed].slice(0, 20);
    }
    this.tabs.splice(at, 1);
    if (tab === this.current) {
      const next = this.tabs.filter((t: Tab) => t.private === tab.private);
      if (next.length > 0) {
        this.select(next.find((t: Tab) => this.tabs.indexOf(t) >= at) ?? next[next.length - 1]);
      } else if (this.tabs.length > 0) {
        this.select(this.tabs[this.tabs.length - 1]);
      } else {
        this.open('', false);
      }
    }
    if (tab.private && !this.tabs.some((t: Tab) => t.private)) {
      this.quietly(() => webview.WebCookieManager.clearAllCookiesSync(true));       // the last private tab takes its traces along
      this.quietly(() => webview.WebStorage.deleteAllData(true));
    }
    this.keep();
  }

  reopen(): void {
    const last = this.closed[0];
    if (last) {
      this.closed = this.closed.slice(1);
      this.open(last.address, false);
    }
  }

  /** A new view for a tab, and none any more for the one that was used longest ago. */
  giveView(tab: Tab): void {
    const others = this.tabs.filter((t: Tab) => t !== tab && t.view > 0).sort((a: Tab, b: Tab) => b.used - a.used);
    for (const old of others.slice(LIVE - 1)) {
      this.rest(old);
    }
    tab.controller = new webview.WebviewController();
    tab.ready = false;
    tab.view = ++this.clock;
  }

  private rest(tab: Tab): void {
    this.quietly(() => {
      tab.state = tab.private ? undefined : tab.controller.serializeWebState();
    });
    tab.wanted = tab.address;
    tab.view = 0;
    tab.ready = false;
    tab.progress = 100;
  }

  /** A tab's view has come up. */
  attached(tab: Tab): void {
    tab.ready = true;
    this.quietly(() => tab.controller.enableAdsBlock(store.settings.blockAds));
    if (tab.desktop) {
      this.quietly(() => tab.controller.setCustomUserAgent(DESKTOP));
    }
    if (tab.state) {
      const state = tab.state;
      tab.state = undefined;
      try {
        tab.controller.restoreWebState(state);
        tab.wanted = '';
        return;
      } catch (e) {
        say('a tab does not come back as it was: ' + JSON.stringify(e));
      }
    }
    if (tab.wanted !== '') {
      const address = tab.wanted;
      tab.wanted = '';
      this.quietly(() => tab.controller.loadUrl(address));
    }
  }

  load(address: string, typed: string = ''): void {
    const tab = this.current;
    tab.failure = '';
    tab.start = false;
    tab.address = address;
    tab.secure = !address.startsWith('http://');
    tab.title = '';
    tab.typed = address.startsWith('https://') && typed !== '' && !typed.includes('://');
    tab.wanted = address;
    if (tab.view === 0) {
      tab.state = undefined;
      this.giveView(tab);
    } else if (tab.ready) {
      tab.wanted = '';
      this.quietly(() => tab.controller.loadUrl(address));
    }
  }

  go(typed: string): void {
    if (typed.trim() !== '') {
      this.load(addressFor(typed, store.settings.engine), typed);
    }
  }

  back(): boolean {
    const tab = this.current;
    if (tab.start) {
      return false;
    }
    tab.failure = '';
    if (tab.view > 0 && tab.canBack) {
      this.quietly(() => tab.controller.backward());
    } else {
      this.quietly(() => tab.controller.stop());
      tab.start = true;
    }
    return true;
  }

  forward(): void {
    const tab = this.current;
    if (tab.start && tab.address !== '') {
      tab.start = false;
      if (tab.view === 0) {
        this.giveView(tab);
      }
    } else if (tab.canForward) {
      this.quietly(() => tab.controller.forward());
    }
  }

  reload(): void {
    const tab = this.current;
    if (tab.start) {
      return;
    }
    if (tab.progress < 100) {
      this.quietly(() => tab.controller.stop());
      tab.progress = 100;
    } else if (tab.failure !== '' || tab.view === 0) {
      this.load(tab.address);
    } else {
      this.quietly(() => tab.controller.refresh());
    }
  }

  home(): void {
    this.current.start = true;
  }

  desktopSite(on: boolean): void {
    const tab = this.current;
    tab.desktop = on;
    this.quietly(() => tab.controller.setCustomUserAgent(on ? DESKTOP : ''));
    this.quietly(() => tab.controller.refresh());
  }

  /** The page's process is gone. */
  lost(tab: Tab): void {
    tab.view = 0;
    tab.ready = false;
    tab.progress = 100;
    tab.failure = 'This page stopped working';
  }

  /** What is behind the picture in the overview of tabs. */
  photograph(tab: Tab, then: () => void): void {
    if (tab.view === 0 || !tab.ready || tab.start || tab.failure !== '') {
      then();
      return;
    }
    let told = false;
    const once = () => {
      if (!told) {
        told = true;
        then();
      }
    };
    setTimeout(once, 250);          // a slow page does not hold the overview up; its picture comes later
    try {
      tab.controller.webPageSnapshot({ id: 'tab' + tab.id, size: { width: 360, height: 640 } }, (error, result) => {
        if (!error && result?.imagePixelMap) {
          tab.picture = result.imagePixelMap;
        }
        once();
      });
    } catch (e) {
      once();
    }
  }

  settingsChanged(): void {
    for (const tab of this.tabs) {
      if (tab.view > 0 && tab.ready) {
        this.quietly(() => tab.controller.enableAdsBlock(store.settings.blockAds));
      }
    }
    store.keepSettings();
  }

  /** The tabs as they are, for the next start. Private ones are not written down. */
  keep(): void {
    const open = this.tabs.filter((t: Tab) => !t.private);
    const saved: SavedTabs = {
      tabs: open.map((t: Tab): SavedTab => {
        const s: SavedTab = { title: t.title, address: t.address };
        return s;
      }),
      current: Math.max(0, open.indexOf(this.current))
    };
    store.keepTabs(saved);
  }

  quietly(what: () => void): void {
    try {
      what();
    } catch (e) {
      say('page: ' + JSON.stringify(e));
    }
  }
}

export const browser: Browser = new Browser();
