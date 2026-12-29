// What comes up from below: the menu, the library (favourites, history, downloads) and the settings.
import { common } from '@kit.AbilityKit';
import { webview } from '@kit.ArkWeb';
import { asker, Question } from '../model/Ask';
import { browser } from '../model/Browser';
import { Download, downloads, sizeText, Stage } from '../model/Downloads';
import { ENGINES, shortAddress } from '../model/Address';
import { screen } from '../model/Screen';
import { Place, store } from '../model/Store';
import { copyText } from './PageView';
import { Choice, SiteSign } from './Parts';

export enum Drawer {
  NONE = 0,
  MENU = 1,
  LIBRARY = 2,
  SETTINGS = 3,
  HELD = 4
}

class Act {
  name: string;
  symbol: Resource;
  run: () => void;
  usable: boolean;

  constructor(name: string, symbol: Resource, run: () => void, usable: boolean = true) {
    this.name = name;
    this.symbol = symbol;
    this.run = run;
    this.usable = usable;
  }
}

@ComponentV2
struct Tile {
  @Param @Require act: Act;
  @Event done: () => void = () => {
  };

  build() {
    Column({ space: 8 }) {
      SymbolGlyph(this.act.symbol).fontSize(24).fontColor([$r('app.color.text')])
      Text(this.act.name).fontSize(12).fontColor($r('app.color.text')).maxLines(2).textAlign(TextAlign.Center)
    }
    .width('100%')
    .height(84)
    .justifyContent(FlexAlign.Center)
    .borderRadius(20)
    .backgroundColor($r('app.color.card'))
    .opacity(this.act.usable ? 1 : 0.35)
    .onClick(() => {
      if (this.act.usable) {
        this.done();
        this.act.run();
      }
    })
  }
}

@ComponentV2
export struct MenuSheet {
  @Event done: () => void = () => {
  };
  @Event show: (sheet: Drawer, part: number) => void = () => {
  };
  @Event find: () => void = () => {
  };

  private acts(): Act[] {
    const tab = browser.current, page = !tab.start && tab.address !== '';
    const loved = page && store.isFavourite(tab.address);
    return [
      new Act('New tab', $r('sys.symbol.plus'), () => {
        browser.open('', false);
      }),
      new Act('Private tab', $r('sys.symbol.eyes_glasses_below_hat'), () => {
        browser.open('', true);
      }),
      new Act('Reopen tab', $r('sys.symbol.arrow_counterclockwise'), () => browser.reopen(), browser.closed.length > 0),
      new Act('Start page', $r('sys.symbol.house'), () => browser.home(), !tab.start),
      new Act(loved ? 'Remove favourite' : 'Add favourite', loved ? $r('sys.symbol.star_fill') : $r('sys.symbol.star'), () => {
        asker.tell(store.toggleFavourite(tab.title, tab.address) ? 'Added to favourites' : 'Removed from favourites');
      }, page),
      new Act('Copy address', $r('sys.symbol.link'), () => copyText(tab.address, 'Address copied'), page),
      new Act('Find in page', $r('sys.symbol.doc_text_badge_magnifyingglass'), () => this.find(), page && tab.failure === ''),
      new Act(tab.desktop ? 'Mobile site' : 'Desktop site', $r('sys.symbol.desktop'), () => browser.desktopSite(!tab.desktop), page)
    ];
  }

  build() {
    Column({ space: 12 }) {
      Grid() {
        ForEach(this.acts(), (act: Act) => {
          GridItem() {
            Tile({ act: act, done: () => this.done() })
          }
        }, (act: Act) => act.name + act.usable)
      }.columnsTemplate('1fr 1fr 1fr 1fr').rowsGap(10).columnsGap(10).height(178)

      Column() {
        this.row($r('sys.symbol.star'), 'Favourites', () => this.show(Drawer.LIBRARY, 0))
        Divider().color($r('app.color.line')).margin({ left: 50 })
        this.row($r('sys.symbol.clock'), 'History', () => this.show(Drawer.LIBRARY, 1))
        Divider().color($r('app.color.line')).margin({ left: 50 })
        this.row($r('sys.symbol.arrow_down_circle'), 'Downloads', () => this.show(Drawer.LIBRARY, 2))
        Divider().color($r('app.color.line')).margin({ left: 50 })
        this.row($r('sys.symbol.gearshape'), 'Settings', () => this.show(Drawer.SETTINGS, 0))
      }.borderRadius(20).backgroundColor($r('app.color.card'))
    }
    .width('100%')
    .padding({ left: 16, right: 16, top: 8, bottom: screen.bottom + 16 })
  }

  @Builder
  row(symbol: Resource, name: string, run: () => void) {
    Row({ space: 14 }) {
      SymbolGlyph(symbol).fontSize(22).fontColor([$r('app.color.accent')])
      Text(name).fontSize(16).fontColor($r('app.color.text')).layoutWeight(1)
      SymbolGlyph($r('sys.symbol.chevron_right')).fontSize(16).fontColor([$r('app.color.text_quiet')])
    }.width('100%').height(52).padding({ left: 14, right: 14 }).onClick(run)
  }
}

/** For a link or a picture on which a finger was held, or a favourite. */
@ComponentV2
export struct HeldSheet {
  @Param @Require link: string;
  @Param @Require picture: string;
  @Event done: () => void = () => {
  };

  private acts(): Act[] {
    const acts: Act[] = [], link = this.link, picture = this.picture;
    if (link !== '') {
      acts.push(new Act('Open', $r('sys.symbol.arrow_right'), () => browser.load(link)));
      acts.push(new Act('New tab', $r('sys.symbol.plus_square_on_square'), () => {
        browser.open(link, browser.current.private);
      }));
      acts.push(new Act('Private tab', $r('sys.symbol.eyes_glasses_below_hat'), () => {
        browser.open(link, true);
      }));
      acts.push(new Act('Copy link', $r('sys.symbol.link'), () => copyText(link, 'Link copied')));
      if (store.isFavourite(link)) {
        acts.push(new Act('Remove favourite', $r('sys.symbol.star_fill'), () => {
          store.toggleFavourite('', link);
        }));
      }
    }
    if (picture !== '') {
      acts.push(new Act('Open picture', $r('sys.symbol.picture'), () => {
        browser.open(picture, browser.current.private);
      }));
      acts.push(new Act('Save picture', $r('sys.symbol.arrow_down_circle'), () => browser.quietly(() => browser.current.controller.startDownload(picture))));
    }
    return acts;
  }

  build() {
    Column({ space: 14 }) {
      Text(shortAddress(this.link || this.picture)).fontSize(14).maxLines(2).textOverflow({ overflow: TextOverflow.Ellipsis }).fontColor($r('app.color.text_quiet')).width('100%')
      Grid() {
        ForEach(this.acts(), (act: Act) => {
          GridItem() {
            Tile({ act: act, done: () => this.done() })
          }
        }, (act: Act) => act.name)
      }.columnsTemplate('1fr 1fr 1fr 1fr').rowsGap(10).columnsGap(10).height(this.acts().length > 4 ? 178 : 84)
    }.width('100%').padding({ left: 16, right: 16, top: 8, bottom: screen.bottom + 16 })
  }
}

class Day {
  name: string;
  places: Place[] = [];

  constructor(name: string) {
    this.name = name;
  }
}

@ComponentV2
export struct Library {
  @Param first: number = 0;
  @Local part: number = 0;
  @Local typed: string = '';
  @Event done: () => void = () => {
  };

  aboutToAppear(): void {
    this.part = this.first;
  }

  @Computed
  get days(): Day[] {
    const days: Day[] = [], today = new Date().setHours(0, 0, 0, 0), word = this.typed.trim().toLowerCase();
    for (const p of store.history) {
      if (word !== '' && !(p.title + ' ' + p.address).toLowerCase().includes(word)) {
        continue;
      }
      const ago = Math.round((today - new Date(p.time).setHours(0, 0, 0, 0)) / 86400000);
      const name = ago <= 0 ? 'Today' : ago === 1 ? 'Yesterday' : new Date(p.time).toLocaleDateString('en-US', { weekday: 'long', month: 'long', day: 'numeric' });
      if (days.length === 0 || days[days.length - 1].name !== name) {
        days.push(new Day(name));
      }
      days[days.length - 1].places.push(p);
    }
    return days;
  }

  @Builder
  place(p: Place, time: boolean) {
    Row({ space: 12 }) {
      SiteSign({ address: p.address, side: 34 })
      Column({ space: 2 }) {
        Text(p.title).fontSize(15).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).fontColor($r('app.color.text'))
        Text(shortAddress(p.address)).fontSize(12).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).fontColor($r('app.color.text_quiet'))
      }.alignItems(HorizontalAlign.Start).layoutWeight(1)
      if (time) {
        Text(new Date(p.time).toLocaleTimeString('en-US', { hour: 'numeric', minute: '2-digit' })).fontSize(12).fontColor($r('app.color.text_quiet'))
      }
    }.width('100%').height(60).padding({ left: 14, right: 14 })
    .onClick(() => {
      this.done();
      browser.load(p.address);
    })
  }

  @Builder
  remove(run: () => void) {
    Row() {
      SymbolGlyph($r('sys.symbol.trash')).fontSize(20).fontColor([Color.White])
    }.width(60).height(60).justifyContent(FlexAlign.Center).backgroundColor($r('app.color.warning')).onClick(run)
  }

  @Builder
  nothing(symbol: Resource, text: string) {
    ListItem() {
      Column({ space: 12 }) {
        SymbolGlyph(symbol).fontSize(44).fontColor([$r('app.color.text_quiet')])
        Text(text).fontSize(15).fontColor($r('app.color.text_quiet'))
      }.width('100%').padding({ top: 56, bottom: 56 })
    }
  }

  @Builder
  dayName(name: string) {
    Text(name).fontSize(14).fontWeight(FontWeight.Medium).fontColor($r('app.color.text_quiet')).padding({ left: 4, top: 14, bottom: 8 })
  }

  private status(d: Download): string {
    switch (d.stage) {
      case Stage.DONE:
        return sizeText(d.total);
      case Stage.FAILED:
        return 'Did not finish';
      case Stage.PAUSED:
        return `Paused at ${sizeText(d.received)}`;
      default:
        return d.total > 0 ? `${sizeText(d.received)} of ${sizeText(d.total)}` : sizeText(d.received);
    }
  }

  @Builder
  file(d: Download) {
    Row({ space: 12 }) {
      SymbolGlyph($r('sys.symbol.doc')).fontSize(24).fontColor([$r('app.color.accent')]).width(34)
      Column({ space: 4 }) {
        Text(d.name).fontSize(15).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).fontColor($r('app.color.text'))
        if ((d.stage === Stage.RUNNING || d.stage === Stage.PAUSED) && d.total > 0) {
          Progress({ value: d.received, total: d.total, type: ProgressType.Capsule }).height(4).color($r('app.color.accent'))
        }
        Text(this.status(d)).fontSize(12).fontColor(d.stage === Stage.FAILED ? $r('app.color.warning') : $r('app.color.text_quiet'))
      }.alignItems(HorizontalAlign.Start).layoutWeight(1)
      if (d.stage === Stage.DONE) {
        SymbolGlyph($r('sys.symbol.share')).fontSize(20).fontColor([$r('app.color.accent')]).padding(10).accessibilityText('Save to Files')
          .onClick(() => {
            downloads.saveToFiles(this.getUIContext().getHostContext() as common.UIAbilityContext, d).then((saved: boolean) => {
              if (saved) {
                asker.tell('Saved to Files');
              }
            }).catch(() => asker.tell('Could not save the file'));
          })
      } else if (d.stage !== Stage.FAILED) {
        SymbolGlyph(d.stage === Stage.PAUSED ? $r('sys.symbol.play_fill') : $r('sys.symbol.pause')).fontSize(20).fontColor([$r('app.color.accent')]).padding(10)
          .onClick(() => downloads.pauseOrGoOn(d))
      }
    }.width('100%').height(68).padding({ left: 14, right: 8 })
    .onClick(() => {
      if (d.stage === Stage.DONE && /\.(html?|txt|pdf|png|jpe?g|gif|webp|svg|json|xml|mp4|webm|mp3)$/i.test(d.name)) {
        this.done();
        browser.open('file://' + encodeURI(downloads.path(d)).replace(/#/g, '%23').replace(/\?/g, '%3F'), false);
      }
    })
  }

  build() {
    Column({ space: 12 }) {
      Choice({
        words: ['Favourites', 'History', 'Downloads'], chosen: this.part,
        choose: (i: number) => {
          this.part = i;
        }
      }).margin({ left: 16, right: 16 })
      if (this.part === 1 && store.history.length > 0) {
        Row({ space: 8 }) {
          Search({ placeholder: 'Search history' }).layoutWeight(1).height(40).backgroundColor($r('app.color.card'))
            .onChange((v: string) => {
              this.typed = v;
            })
          Button('Clear').height(40).fontColor($r('app.color.warning')).backgroundColor($r('app.color.card')).onClick(() => {
            const q = new Question('Clear history?', 'All visited pages are removed from the list.', 'Clear', 'Cancel', (yes: boolean) => {
              if (yes) {
                store.forgetAll();
              }
            });
            q.serious = true;
            this.done();
            asker.ask(q);
          })
        }.padding({ left: 16, right: 16 })
      }
      List({ space: 0 }) {
        if (this.part === 0) {
          if (store.favourites.length === 0) {
            this.nothing($r('sys.symbol.star'), 'Add pages you like from the menu')
          } else {
            ListItemGroup() {
              ForEach(store.favourites, (p: Place) => {
                ListItem() {
                  this.place(p, false)
                }.swipeAction({
                  end: () => {
                    this.remove(() => {
                      store.toggleFavourite(p.title, p.address);
                    })
                  }
                })
              }, (p: Place) => p.address)
            }.borderRadius(20).clip(true).backgroundColor($r('app.color.card')).divider({ strokeWidth: 0.5, color: $r('app.color.line'), startMargin: 60 })
          }
        } else if (this.part === 1) {
          if (this.days.length === 0) {
            this.nothing($r('sys.symbol.clock'), this.typed === '' ? 'Pages you visit appear here' : 'Nothing found')
          }
          ForEach(this.days, (day: Day) => {
            ListItemGroup({ header: this.dayName(day.name) }) {
              ForEach(day.places, (p: Place) => {
                ListItem() {
                  this.place(p, true)
                }.swipeAction({
                  end: () => {
                    this.remove(() => store.forget(p))
                  }
                })
              }, (p: Place) => p.address + p.time)
            }.divider({ strokeWidth: 0.5, color: $r('app.color.line'), startMargin: 60 })
          }, (day: Day) => day.name + day.places.length)
        } else {
          if (downloads.list.length === 0) {
            this.nothing($r('sys.symbol.arrow_down_circle'), 'Files you download appear here')
          }
          ForEach(downloads.list, (d: Download) => {
            ListItem() {
              this.file(d)
            }.borderRadius(20).backgroundColor($r('app.color.card')).margin({ bottom: 8 }).clip(true)
            .swipeAction({
              end: () => {
                this.remove(() => downloads.remove(d))
              }
            })
          }, (d: Download) => d.name)
        }
      }
      .layoutWeight(1)
      .width('100%')
      .padding({ left: 16, right: 16, bottom: screen.bottom + 16 })
      .scrollBar(BarState.Off)
      .edgeEffect(EdgeEffect.Spring, { alwaysEnabled: true })
    }.width('100%').height('100%').padding({ top: 8 })
  }
}

@ComponentV2
export struct SettingsSheet {
  @Event done: () => void = () => {
  };

  @Builder
  toggle(name: string, below: string, on: boolean, change: (on: boolean) => void) {
    Row({ space: 12 }) {
      Column({ space: 2 }) {
        Text(name).fontSize(16).fontColor($r('app.color.text'))
        if (below !== '') {
          Text(below).fontSize(12).fontColor($r('app.color.text_quiet'))
        }
      }.alignItems(HorizontalAlign.Start).layoutWeight(1)
      Toggle({ type: ToggleType.Switch, isOn: on }).selectedColor($r('app.color.accent')).onChange((v: boolean) => {
        if (v !== on) {
          change(v);
          browser.settingsChanged();
        }
      })
    }.width('100%').padding({ left: 14, right: 14, top: 12, bottom: 12 })
  }

  build() {
    Scroll() {
      Column({ space: 14 }) {
        Text('Settings').fontSize(22).fontWeight(FontWeight.Bold).fontColor($r('app.color.text')).width('100%').padding({ left: 4 })
        Column() {
          Row() {
            Text('Search engine').fontSize(16).fontColor($r('app.color.text')).layoutWeight(1)
            Select(ENGINES.map((e): SelectOption => {
              const option: SelectOption = { value: e.name };
              return option;
            }))
              .selected(store.settings.engine)
              .value(ENGINES[store.settings.engine]?.name ?? '')
              .fontColor($r('app.color.accent'))
              .backgroundColor(Color.Transparent)
              .onSelect((i: number) => {
                store.settings.engine = i;
                browser.settingsChanged();
              })
          }.width('100%').height(52).padding({ left: 14, right: 6 })
          Divider().color($r('app.color.line')).margin({ left: 14 })
          Column() {
            Row() {
              Text('Text size').fontSize(16).fontColor($r('app.color.text')).layoutWeight(1)
              Text(`${store.settings.zoom}%`).fontSize(14).fontColor($r('app.color.text_quiet'))
            }
            Slider({ value: store.settings.zoom, min: 50, max: 200, step: 10 }).selectedColor($r('app.color.accent')).onChange((v: number, mode: SliderChangeMode) => {
              if (mode === SliderChangeMode.End || mode === SliderChangeMode.Click) {
                store.settings.zoom = Math.round(v);
                browser.settingsChanged();
              }
            })
          }.padding({ left: 14, right: 14, top: 12, bottom: 4 })
        }.borderRadius(20).backgroundColor($r('app.color.card'))

        Column() {
          this.toggle('Block ads and trackers', 'Pages load faster and follow you less', store.settings.blockAds, (on: boolean) => {
            store.settings.blockAds = on;
          })
          Divider().color($r('app.color.line')).margin({ left: 14 })
          this.toggle('Dark pages', 'When the system is dark, pages without a dark look get one', store.settings.darkPages, (on: boolean) => {
            store.settings.darkPages = on;
          })
          Divider().color($r('app.color.line')).margin({ left: 14 })
          this.toggle('JavaScript', 'Most pages need it', store.settings.scripts, (on: boolean) => {
            store.settings.scripts = on;
          })
          Divider().color($r('app.color.line')).margin({ left: 14 })
          this.toggle('Keep tabs', 'Open tabs are there again at the next start', store.settings.keepTabs, (on: boolean) => {
            store.settings.keepTabs = on;
          })
        }.borderRadius(20).backgroundColor($r('app.color.card'))

        Button('Clear history, cookies and cache').width('100%').height(50).fontColor($r('app.color.warning')).backgroundColor($r('app.color.card')).onClick(() => {
          const q = new Question('Clear browsing data?', 'You will be signed out of websites. Favourites and downloads stay.', 'Clear', 'Cancel', (yes: boolean) => {
            if (yes) {
              store.forgetAll();
              browser.quietly(() => webview.WebCookieManager.clearAllCookiesSync());
              browser.quietly(() => webview.WebStorage.deleteAllData());
              browser.quietly(() => webview.WebviewController.removeAllCache(true));
              asker.tell('Browsing data cleared');
            }
          });
          q.serious = true;
          this.done();
          asker.ask(q);
        })
      }.padding({ left: 16, right: 16, top: 8, bottom: screen.bottom + 16 })
    }.width('100%').height('100%').align(Alignment.Top).scrollBar(BarState.Off)
  }
}
