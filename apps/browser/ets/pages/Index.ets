import { common } from '@kit.AbilityKit';
import { KeyboardAvoidMode } from '@kit.ArkUI';
import { Glass, GlassStyle, veil } from '../ui/Look';
import { asker } from '../model/Ask';
import { browser, Tab } from '../model/Browser';
import { downloads } from '../model/Downloads';
import { screen } from '../model/Screen';
import { Place } from '../model/Store';
import { siteOf } from '../model/Address';
import { Bar } from '../ui/Bar';
import { Editor } from '../ui/Editor';
import { Overview } from '../ui/Overview';
import { PageView } from '../ui/PageView';
import { QuestionCard, RoundButton } from '../ui/Parts';
import { HeldSheet, Library, MenuSheet, SettingsSheet, Drawer } from '../ui/Sheets';
import { StartPage } from '../ui/StartPage';

const STRIP = 34;                   // of the page's own color, where the small bar stands: so nothing of a page is ever out of reach under it

@Entry
@ComponentV2
struct Index {
  @Local small: boolean = false;
  @Local editing: boolean = false;
  @Local overview: boolean = false;
  @Local sheet: Drawer = Drawer.NONE;
  @Local part: number = 0;
  @Local link: string = '';
  @Local picture: string = '';
  @Local finding: boolean = false;
  @Local film: boolean = false;
  private leave: FullScreenExitHandler | undefined = undefined;

  aboutToAppear(): void {
    this.getUIContext().setKeyboardAvoidMode(4 as KeyboardAvoidMode);
  }

  @Computed
  get dark(): boolean {
    const tab = browser.current;
    if (this.overview) {
      return tab.private;
    }
    return tab.start ? tab.private : tab.colorIsDark;
  }

  @Computed
  get night(): boolean {
    return screen.night;
  }

  @Monitor('dark', 'night')
  icons(): void {
    screen.icons(this.dark || (browser.current.start && screen.night));
  }

  @Computed
  get news(): number {
    return downloads.news;
  }

  @Monitor('news')
  downloadStarted(): void {
    asker.tell('Downloading ' + (downloads.list[0]?.name ?? ''));
  }

  onPageShow(): void {
    this.icons();
  }

  onBackPress(): boolean {
    if (asker.now) {
      asker.answer(false);
    } else if (this.film) {
      this.leave?.exitFullScreen();
    } else if (this.sheet !== Drawer.NONE) {
      this.sheet = Drawer.NONE;
    } else if (this.editing) {
      this.editing = false;
    } else if (this.overview) {
      this.closeOverview();
    } else if (this.finding) {
      this.endFind();
    } else {
      this.small = false;
      return browser.back();        // on the start page the system goes home
    }
    return true;
  }

  private closeOverview(): void {
    this.getUIContext().animateTo({ duration: 260, curve: Curve.EaseOut }, () => {
      this.overview = false;
    });
  }

  private endFind(): void {
    this.finding = false;
    browser.quietly(() => browser.current.controller.clearMatches());
    browser.current.found = browser.current.foundAt = 0;
  }

  private showOverview(): void {
    browser.photograph(browser.current, () => {
      this.getUIContext().animateTo({ duration: 280, curve: Curve.EaseOut }, () => {
        this.overview = true;
      });
    });
  }

  @Builder
  failed(tab: Tab) {
    Column({ space: 14 }) {
      SymbolGlyph(tab.failure === 'NOT_SAFE' ? $r('sys.symbol.exclamationmark_shield_fill') : $r('sys.symbol.exclamationmark_triangle')).fontSize(52).fontColor([$r('app.color.warning')])
      Text(tab.failure === 'NOT_SAFE' ? 'This connection is not safe' : 'This page can\'t be opened').fontSize(21).fontWeight(FontWeight.Bold).fontColor($r('app.color.text')).textAlign(TextAlign.Center)
      Text(tab.failure === 'NOT_SAFE' ? `${siteOf(tab.address)} could not prove that it is the real site. Someone may be trying to read what you enter, so the page was not opened.` :
        `${siteOf(tab.address)}\n${tab.failure}`).fontSize(15).lineHeight(22).fontColor($r('app.color.text_quiet')).textAlign(TextAlign.Center)
      Row({ space: 10 }) {
        Button('Go back').height(44).fontColor($r('app.color.text')).backgroundColor($r('app.color.card')).onClick(() => {
          browser.back();
        })
        Button('Try again').height(44).fontColor(Color.White).backgroundColor($r('app.color.accent')).onClick(() => browser.load(tab.address))
      }.margin({ top: 8 })
    }
    .width('100%')
    .height('100%')
    .justifyContent(FlexAlign.Center)
    .padding({ left: 32, right: 32, bottom: 80 })
    .backgroundColor($r('app.color.page'))
  }

  @Builder
  findBar() {
    Row({ space: 8 }) {
      Row() {
        TextInput({ placeholder: 'Find in page' }).layoutWeight(1).height(48).backgroundColor(Color.Transparent).fontColor($r('app.color.text')).defaultFocus(true).id('find')
          .onAppear(() => {
            setTimeout(() => this.getUIContext().getFocusController().requestFocus('find'), 60);
          })
          .enterKeyType(EnterKeyType.Search)
          .onChange((v: string) => {
            if (v === '') {
              browser.quietly(() => browser.current.controller.clearMatches());
              browser.current.found = browser.current.foundAt = 0;
            } else {
              browser.quietly(() => browser.current.controller.searchAllAsync(v));
            }
          })
        Text(`${browser.current.foundAt}/${browser.current.found}`).fontSize(13).fontColor($r('app.color.text_quiet')).margin({ right: 14 })
      }.layoutWeight(1).height(48).borderRadius(24).attributeModifier(new Glass({ style: GlassStyle.THICK, tint: veil(screen.night, true), lively: false }))
      RoundButton({ symbol: $r('sys.symbol.chevron_up'), name: 'Previous', over: true, press: () => browser.quietly(() => browser.current.controller.searchNext(false)) })
      RoundButton({ symbol: $r('sys.symbol.chevron_down'), name: 'Next', over: true, press: () => browser.quietly(() => browser.current.controller.searchNext(true)) })
      RoundButton({ symbol: $r('sys.symbol.xmark'), name: 'Close', over: true, press: () => this.endFind() })
    }.width('100%').constraintSize({ maxWidth: 640 }).padding({ left: 12, right: 12 }).margin({ bottom: Math.max(screen.bottom, screen.keyboard) + 8 })
  }

  @Builder
  sheets() {
    Column() {
      if (this.sheet === Drawer.MENU) {
        MenuSheet({
          done: () => {
            this.sheet = Drawer.NONE;
          },
          show: (sheet: Drawer, part: number) => {
            this.part = part;
            this.sheet = sheet;
          },
          find: () => {
            this.finding = true;
          }
        })
      } else if (this.sheet === Drawer.LIBRARY) {
        Library({
          first: this.part, done: () => {
            this.sheet = Drawer.NONE;
          }
        })
      } else if (this.sheet === Drawer.SETTINGS) {
        SettingsSheet({
          done: () => {
            this.sheet = Drawer.NONE;
          }
        })
      } else if (this.sheet === Drawer.HELD) {
        HeldSheet({
          link: this.link, picture: this.picture, done: () => {
            this.sheet = Drawer.NONE;
          }
        })
      }
    }.width('100%')
  }

  build() {
    Stack({ alignContent: Alignment.Bottom }) {
      // The pages. All that have a view stay in the tree, so that they are there at once when they are chosen again.
      Stack() {
        ForEach(browser.tabs.filter((t: Tab) => t.view > 0), (tab: Tab) => {
          PageView({
            tab: tab,
            scrolled: (down: boolean) => {
              if (tab === browser.current && this.small !== down && !this.finding) {
                this.getUIContext().animateTo({ duration: 260, curve: Curve.EaseOut }, () => {
                  this.small = down;
                });
              }
            },
            film: (exit: FullScreenExitHandler | undefined) => {
              this.leave = exit;
              this.film = exit !== undefined;
            },
            held: (link: string, picture: string) => {
              this.link = link;
              this.picture = picture;
              this.sheet = Drawer.HELD;
            }
          }).visibility(tab === browser.current && !tab.start && tab.failure === '' ? Visibility.Visible : Visibility.Hidden)
        }, (tab: Tab) => `${tab.id} ${tab.view}`)
        if (!browser.current.start && browser.current.failure !== '') {
          this.failed(browser.current)
        }
      }
      .width('100%')
      .height('100%')
      .padding(this.film ? 0 : { top: screen.top, bottom: screen.bottom + STRIP })
      .backgroundColor(this.film ? Color.Black : browser.current.color === '' ? $r('app.color.page') : browser.current.color)

      if (browser.current.start) {
        StartPage({
          tab: browser.current,
          search: () => {
            this.editing = true;
          },
          hold: (place: Place) => {
            this.link = place.address;
            this.picture = '';
            this.sheet = Drawer.HELD;
          }
        }).transition(TransitionEffect.OPACITY.animation({ duration: 200 }))
      }

      if (this.finding) {
        this.findBar()
      } else if (!this.film && !this.editing && !this.overview && (screen.keyboard === 0 || asker.now !== undefined)) {
        Bar({
          tab: browser.current,
          small: this.small && !browser.current.start,
          edit: () => {
            this.editing = true;
          },
          overview: () => this.showOverview(),
          more: () => {
            this.sheet = Drawer.MENU;
          },
          grow: () => {
            this.getUIContext().animateTo({ duration: 260, curve: Curve.EaseOut }, () => {
              this.small = false;
            });
          }
        })
      }

      if (this.overview) {
        Overview({ done: () => this.closeOverview() })
          .transition(TransitionEffect.OPACITY.combine(TransitionEffect.scale({ x: 1.12, y: 1.12 })))
      }
      if (this.editing) {
        Column().width('100%').height('100%').backgroundColor($r('app.color.veil')).backdropBlur(24).transition(TransitionEffect.OPACITY.animation({ duration: 200 }))
          .onClick(() => {
            this.editing = false;
          })
        Editor({
          done: () => {
            this.editing = false;
          }
        }).transition(TransitionEffect.OPACITY.combine(TransitionEffect.translate({ y: 40 })).animation({ duration: 240, curve: Curve.EaseOut }))
      }
      if (asker.now) {
        QuestionCard({ question: asker.now }).transition(TransitionEffect.OPACITY.animation({ duration: 180 }))
      }
      if (asker.note !== '') {
        Text(asker.note).fontSize(14).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).fontColor($r('app.color.text')).padding({ left: 18, right: 18 }).height(40)
          .constraintSize({ maxWidth: '86%' })
          .borderRadius(20).attributeModifier(new Glass({ style: GlassStyle.THICK, tint: veil(screen.night, true), lively: false })).margin({ bottom: screen.bottom + 72 })
          .transition(TransitionEffect.OPACITY.combine(TransitionEffect.translate({ y: 16 })).animation({ duration: 220 }))
          .hitTestBehavior(HitTestMode.None)
      }
    }
    .width('100%')
    .height('100%')
    .bindSheet(this.sheet !== Drawer.NONE, this.sheets(), {
      height: this.sheet === Drawer.LIBRARY || this.sheet === Drawer.SETTINGS ? SheetSize.LARGE : SheetSize.FIT_CONTENT,
      dragBar: true,
      showClose: false,
      backgroundColor: Color.Transparent,
      blurStyle: BlurStyle.COMPONENT_THICK,
      maskColor: '#26000000',
      onWillDisappear: () => {
        this.sheet = Drawer.NONE;
      }
    })
  }
}
