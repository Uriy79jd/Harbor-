import { ABOUT, DEVELOPING, Item, find, GROUPS } from '../model/Map'
import { DEVELOPER, deviceName, openStock, radioOn, net } from '../model/Sys'
import { Backdrop, Foot, Rule, Pane, Row_, Veil } from '../parts/Parts'
import { AboutPage, AccessibilityPage, BatteryPage, BluetoothPage, DisplayPage, HomePage, InternetPage, SoundPage, StoragePage } from './Device'
import { LanguagePage, RegionPage, TimePage, ZonePage } from './Time'
import { AppPage, AppsPage } from './Apps'

@Entry
@Component
struct Index {
  @Provide('stack') stack: NavPathStack = new NavPathStack()
  @State text: string = ''
  @State results: Item[] = []
  @State name: string = ''
  @State online: string = ''
  @State radio: string = ''
  @StorageProp('roomTop') top: number = 40
  @StorageProp('roomBottom') bottom: number = 48
  @State under: boolean = false
  private scroller: Scroller = new Scroller()
  @StorageLink('wanted') @Watch('goWanted') wanted: string = ''
  @StorageProp('shown') @Watch('load') shown: number = 0

  aboutToAppear(): void {
    this.load()
    this.goWanted()
  }

  load(): void {
    this.name = deviceName()
    this.radio = radioOn() ? 'On' : 'Off'
    net().then(n => { this.online = n.online ? 'Connected' : 'Offline' })
  }

  goWanted(): void {
    const page = this.wanted
    if (page) {
      this.wanted = ''
      this.stack.clear(false)
      this.go(page)
    }
  }

  go(page: string): void {
    if (page.startsWith('stock:')) {
      openStock(page.substring(6))
    } else {
      this.stack.pushPathByName(page, null)
    }
  }

  worth(page: string): string {
    return page === 'internet' ? this.online : page === 'bluetooth' ? this.radio : ''
  }

  @Builder
  destination(name: string, param: Object) {
    if (name === 'internet') {
      InternetPage()
    } else if (name === 'bluetooth') {
      BluetoothPage()
    } else if (name === 'home') {
      HomePage()
    } else if (name === 'display') {
      DisplayPage()
    } else if (name === 'sound') {
      SoundPage()
    } else if (name === 'notifications') {
      AppsPage({ notifications: true })
    } else if (name === 'apps') {
      AppsPage()
    } else if (name === 'app') {
      AppPage({ app: param as ESObject })
    } else if (name === 'storage') {
      StoragePage()
    } else if (name === 'battery') {
      BatteryPage()
    } else if (name === 'time') {
      TimePage()
    } else if (name === 'zone') {
      ZonePage()
    } else if (name === 'language') {
      LanguagePage()
    } else if (name === 'region') {
      RegionPage()
    } else if (name === 'accessibility') {
      AccessibilityPage()
    } else {
      AboutPage()
    }
  }

  @Builder
  rows(list: Item[]) {
    ForEach(list, (e: Item, i: number) => {
      if (i > 0) {
        Rule({ indent: 64 })
      }
      Row_({ icon: e.icon, tint: e.tint, title: e.title, value: this.worth(e.page), tap: () => this.go(e.page) })
    }, (e: Item) => e.page + this.worth(e.page))
  }

  build() {
    Navigation(this.stack) {
      Stack({ alignContent: Alignment.TopStart }) {
        Backdrop()
        Scroll(this.scroller) {
          Column() {
            Text('Settings').fontSize(34).fontWeight(FontWeight.Bold).fontColor($r('app.color.ink')).width('100%').padding({ left: 8, bottom: 14 })
            Search({ value: $$this.text, placeholder: 'Search' }).height(48).borderRadius(24).backgroundColor($r('app.color.field')).margin({ bottom: 20 })
              .textFont({ size: 17 }).placeholderFont({ size: 17 }).onChange((v: string) => { this.results = v.trim() ? find(v).filter(i => DEVELOPER || i.page !== DEVELOPING) : [] })
            if (this.text.trim()) {
              if (this.results.length) {
                ForEach([this.results], (list: Item[]) => {        // a new pane for other results: rows() is given its list by value
                  Pane() { this.rows(list) }
                }, (list: Item[]) => list.map((i): string => i.page).join())
              } else {
                Text(`Nothing found for “${this.text.trim()}”`).fontSize(16).fontColor($r('app.color.soft')).padding(24)
              }
            } else {
              Pane() {
                Row_({ icon: $r('sys.symbol.info_rectangle_portrait_fill'), tint: '#3A6BFF', title: this.name, note: 'OpenHarmony 7 on Harbor', tap: () => this.go('about') })
              }
              ForEach(GROUPS, (g: Item[]) => {
                Pane() { this.rows(g.filter(i => DEVELOPER || i.page !== DEVELOPING)) }
              }, (g: Item[]) => g[0].page)
            }
          }.width('100%').padding({ left: 16, right: 16, top: this.top + 24, bottom: this.bottom + 16 })
        }
        .width('100%').height('100%').align(Alignment.Top).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring)
        .onDidScroll(() => { this.under = this.scroller.currentOffset().yOffset > 30 })
        Veil({ title: 'Settings', tall: this.top + 56, shown: this.under })
        Column() { Foot() }.width('100%').height('100%').justifyContent(FlexAlign.End).hitTestBehavior(HitTestMode.None)
      }.width('100%').height('100%')
    }
    .mode(NavigationMode.Stack).hideTitleBar(true).hideToolBar(true).navDestination(this.destination).width('100%').height('100%')
    .expandSafeArea([SafeAreaType.SYSTEM], [SafeAreaEdge.TOP, SafeAreaEdge.BOTTOM])
  }
}
