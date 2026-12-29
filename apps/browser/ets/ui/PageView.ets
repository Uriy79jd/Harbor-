// One tab's page.
import { webview } from '@kit.ArkWeb';
import { abilityAccessCtrl, common, Permissions } from '@kit.AbilityKit';
import { pasteboard } from '@kit.BasicServicesKit';
import { asker, Question } from '../model/Ask';
import { browser, Tab } from '../model/Browser';
import { downloads } from '../model/Downloads';
import { screen } from '../model/Screen';
import { store } from '../model/Store';
import { siteOf } from '../model/Address';

const EDGE = `(() => { const see = (c) => { const m = /rgba?\\(([\\d.]+), ?([\\d.]+), ?([\\d.]+)(?:, ?([\\d.]+))?\\)/.exec(c); return m && (m[4] === undefined || +m[4] > 0.9) ? [+m[1], +m[2], +m[3]] : null; };
  let c = null; for (const e of [document.body, document.documentElement]) if (!c && e) c = see(getComputedStyle(e).backgroundColor); return (c || [255, 255, 255]).join(','); })()`;
const ELSEWHERE = /^(mailto|tel|sms|geo|market|store|intent|weixin|alipays?):/i;

export function copyText(text: string, said: string): void {
  const data = pasteboard.createData(pasteboard.MIMETYPE_TEXT_PLAIN, text);
  pasteboard.getSystemPasteboard().setData(data).then(() => asker.tell(said)).catch(() => asker.tell('Could not copy'));
}


@ComponentV2
export struct PageView {
  @Param @Require tab: Tab;
  @Event scrolled: (down: boolean) => void = () => {
  };
  @Event film: (exit: FullScreenExitHandler | undefined) => void = () => {
  };
  @Event held: (link: string, picture: string) => void = () => {
  };
  private last: number = 0;
  private moved: number = 0;

  private sync(): void {
    const tab = this.tab;
    browser.quietly(() => {
      tab.canBack = tab.controller.accessBackward();
      tab.canForward = tab.controller.accessForward();
    });
  }

  private edge(): void {
    const tab = this.tab;
    browser.quietly(() => {
      tab.controller.runJavaScript(EDGE).then((said: string) => {
        const c = said.replace(/"/g, '').split(',').map((n: string) => Math.round(Number(n)));
        if (c.length === 3 && c.every((n: number) => n >= 0 && n <= 255)) {
          tab.color = '#' + c.map((n: number) => n.toString(16).padStart(2, '0')).join('');
          tab.colorIsDark = c[0] * 0.3 + c[1] * 0.59 + c[2] * 0.11 < 128;
        }
      }).catch(() => {
      });
    });
  }

  private permission(request: PermissionRequest): void {
    const wanted = request.getAccessibleResource();
    const camera = wanted.includes(ProtectedResourceType.VIDEO_CAPTURE), mic = wanted.includes(ProtectedResourceType.AUDIO_CAPTURE);
    if (!camera && !mic) {
      request.deny();
      return;
    }
    const what = camera && mic ? 'camera and microphone' : camera ? 'camera' : 'microphone';
    asker.ask(new Question(`Use your ${what}?`, `${siteOf(request.getOrigin())} would like to use the ${what}.`, 'Allow', 'Don\'t allow', (yes: boolean) => {
      if (!yes) {
        request.deny();
        return;
      }
      const rights: Permissions[] = [];
      if (camera) {
        rights.push('ohos.permission.CAMERA');
      }
      if (mic) {
        rights.push('ohos.permission.MICROPHONE');
      }
      abilityAccessCtrl.createAtManager().requestPermissionsFromUser(this.getUIContext().getHostContext() as common.UIAbilityContext, rights).then((result) => {
        if (result.authResults.every((r: number) => r === 0)) {
          request.grant(wanted);
        } else {
          request.deny();
        }
      }).catch(() => request.deny());
    }));
  }

  build() {
    Web({ src: '', controller: this.tab.controller, incognitoMode: this.tab.private })
      .width('100%')
      .height('100%')
      .javaScriptAccess(store.settings.scripts)
      .domStorageAccess(true)
      .databaseAccess(true)
      .fileAccess(this.tab.address.startsWith('file://'))
      .geolocationAccess(false)
      .mixedMode(MixedMode.None)
      .multiWindowAccess(true)
      .allowWindowOpenMethod(false)
      .zoomAccess(true)
      .overviewModeAccess(true)
      .mediaPlayGestureAccess(true)
      .textZoomRatio(store.settings.zoom)
      .darkMode(WebDarkMode.Auto)
      .forceDarkAccess(store.settings.darkPages)
      .overScrollMode(OverScrollMode.ALWAYS)
      .backgroundColor(this.tab.color === '' ? $r('app.color.page') : this.tab.color)
      .onControllerAttached(() => {
        browser.quietly(() => this.tab.controller.setDownloadDelegate(downloads.delegate()));
        browser.attached(this.tab);
      })
      .onLoadStarted((e) => {
        this.tab.failure = '';
        this.tab.progress = 5;
        if (e.url !== '' && e.url !== 'about:blank') {
          this.tab.address = e.url;
        }
        this.last = 0;
        this.scrolled(false);
      })
      .onProgressChange((e) => {
        this.tab.progress = e.newProgress;
      })
      .onTitleReceive((e) => {
        if (e.isRealTitle !== false && e.title !== '' && e.title !== 'about:blank') {
          this.tab.title = e.title;
          if (!this.tab.private) {
            store.named(e.title, this.tab.address);
          }
          browser.keep();
        }
      })
      .onFaviconReceived((e) => {
        this.tab.icon = e.favicon;
      })
      .onNavigationEntryCommitted((e) => {
        if (!e.isMainFrame || e.url === '' || e.url === 'about:blank') {
          return;
        }
        const tab = this.tab;
        tab.address = e.url;
        tab.secure = !e.url.startsWith('http://');
        if (!e.isSameDocument) {
          tab.icon = undefined;
          tab.title = '';
          this.edge();
        }
        if (!tab.private && /^https?:/.test(e.url)) {
          store.visited(tab.title, e.url);
        }
        this.sync();
        browser.keep();
      })
      .onPageEnd(() => {
        this.tab.progress = 100;
        this.sync();
        this.edge();
      })
      .onErrorReceive((e) => {
        const tab = this.tab;
        if (!e.request.isMainFrame() || e.error.getErrorCode() === -3) {              // -3: it was stopped, or became a download
          return;
        }
        const address = e.request.getRequestUrl();
        if (tab.typed && address.startsWith('https://')) {
          tab.typed = false;                                                          // only our guess: the old way then
          browser.quietly(() => tab.controller.loadUrl('http://' + address.substring(8)));
          return;
        }
        tab.address = address;
        tab.progress = 100;
        tab.failure = e.error.getErrorInfo() || 'No answer';
      })
      .onSslErrorEvent((e) => {
        e.handler.handleCancel(true);
        if (e.isMainFrame) {
          this.tab.typed = false;
          this.tab.address = e.url;
          this.tab.progress = 100;
          this.tab.failure = 'NOT_SAFE';
        }
      })
      .onRenderExited(() => browser.lost(this.tab))
      .onLoadIntercept((e) => {
        const address = e.data.getRequestUrl();
        if (ELSEWHERE.test(address)) {
          const context = this.getUIContext().getHostContext() as common.UIAbilityContext;
          asker.ask(new Question('Open another app?', address.substring(0, 200), 'Open', 'Cancel', (yes: boolean) => {
            if (yes) {
              context.startAbility({ action: 'ohos.want.action.viewData', uri: address }).catch(() => asker.tell('No app can open this'));
            }
          }));
          return true;
        }
        return address.startsWith('file:') && !decodeURI(address).startsWith('file://' + downloads.folder + '/');
      })
      .onWindowNew((e) => {
        if (!e.isUserTrigger) {
          e.handler.setWebController(null);
          asker.tell('A pop-up was blocked');
          return;
        }
        const tab = browser.open('', this.tab.private);
        tab.start = false;
        tab.address = e.targetUrl;
        browser.giveView(tab);
        e.handler.setWebController(tab.controller);
      })
      .onWindowExit(() => browser.close(this.tab))
      .onAlert((e) => {
        asker.ask(new Question(siteOf(e.url), e.message, 'OK', '', () => e.result.handleConfirm()));
        return true;
      })
      .onConfirm((e) => {
        asker.ask(new Question(siteOf(e.url), e.message, 'OK', 'Cancel', (yes: boolean) => yes ? e.result.handleConfirm() : e.result.handleCancel()));
        return true;
      })
      .onPrompt((e) => {
        const q = new Question(siteOf(e.url), e.message, 'OK', 'Cancel', (yes: boolean, text: string) => yes ? e.result.handlePromptConfirm(text) : e.result.handleCancel());
        q.first = e.value;
        asker.ask(q);
        return true;
      })
      .onBeforeUnload((e) => {
        asker.ask(new Question('Leave this page?', 'What you entered may be lost.', 'Leave', 'Stay', (yes: boolean) => yes ? e.result.handleConfirm() : e.result.handleCancel()));
        return true;
      })
      .onHttpAuthRequest((e) => {
        const q = new Question('Sign in', `${e.host} asks for a name and a password.`, 'Sign in', 'Cancel',
          (yes: boolean, name: string, password: string) => {
            if (yes) {
              e.handler.confirm(name, password);
            } else {
              e.handler.cancel();
            }
          });
        q.first = '';
        q.firstHint = 'Name';
        q.second = '';
        q.secondHint = 'Password';
        asker.ask(q);
        return true;
      })
      .onPermissionRequest((e) => this.permission(e.request))
      .onContextMenuShow((e) => {
        const link = e.param.getLinkUrl(), picture = e.param.existsImageContents() ? e.param.getSourceUrl() : '';
        if (link === '' && picture === '') {
          return false;             // chosen text gets the system's own menu
        }
        e.result.closeContextMenu();
        this.held(link, picture);
        return true;
      })
      .onSearchResultReceive((e) => {
        this.tab.found = e.numberOfMatches;
        this.tab.foundAt = e.numberOfMatches > 0 ? e.activeMatchOrdinal + 1 : 0;
      })
      .onScroll((e) => {
        const by = e.yOffset - this.last;
        this.last = e.yOffset;
        this.moved = by * this.moved > 0 ? this.moved + by : by;
        if (e.yOffset <= 4 || this.moved < -24) {
          this.scrolled(false);
        } else if (this.moved > 24) {
          this.scrolled(true);
        }
      })
      .onFullScreenEnter((e) => {
        screen.bars(false);
        this.film(e.handler);
      })
      .onFullScreenExit(() => {
        screen.bars(true);
        this.film(undefined);
      })
  }
}
