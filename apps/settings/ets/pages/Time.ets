import * as sys from '../model/Sys'
import { Backdrop, Page, Pane, Rule, Round, Row_, Switch_ } from '../parts/Parts'

@Component
export struct TimePage {
  @State day: boolean = sys.is24()
  @State zone: string = sys.zone()
  @Consume('stack') stack: NavPathStack

  build() {
    Page({ title: 'Date & time', back: () => { this.zone = sys.zone() } }) {
      Column() {
        Pane() {
          Switch_({ title: '24-hour time', on: this.day, change: (v: boolean) => { this.day = v; sys.set24(v) } })
          Rule()
          Row_({ title: 'Time zone', value: this.zone.replace(/_/g, ' '), tap: () => { this.stack.pushPathByName('zone', null) } })
        }
        Pane({ note: 'The time itself comes from your iPhone.' }) {
          TextClock({ timeZoneOffset: undefined }).format(this.day ? 'HH:mm:ss' : 'hh:mm:ss a').fontSize(34).fontWeight(FontWeight.Bold).fontColor($r('app.color.ink')).padding(16)
        }
      }
    }
  }
}

class Source implements IDataSource {
  private list: sys.Choice[] = []
  private ears: DataChangeListener[] = []

  put(list: sys.Choice[]): void {
    this.list = list
    this.ears.forEach(e => e.onDataReloaded())
  }
  totalCount(): number { return this.list.length }
  getData(i: number): sys.Choice { return this.list[i] }
  registerDataChangeListener(l: DataChangeListener): void { if (this.ears.indexOf(l) < 0) { this.ears.push(l) } }
  unregisterDataChangeListener(l: DataChangeListener): void { this.ears = this.ears.filter(e => e !== l) }
}

/* A long list to choose one from, with a search. */
@Component
struct Chooser {
  title: string = ''
  all: sys.Choice[] = []
  @State now: string = ''
  pick: (id: string) => void = () => {}
  private source: Source = new Source()
  @Consume('stack') stack: NavPathStack
  @StorageProp('roomTop') top: number = 40
  @StorageProp('roomBottom') bottom: number = 48

  aboutToAppear(): void { this.filter('') }

  filter(text: string): void {
    const t = text.trim().toLowerCase()
    const some = this.all.filter(c => !t || `${c.name} ${c.note} ${c.id}`.toLowerCase().includes(t))
    this.source.put(t ? some : some.filter(c => c.id === this.now).concat(some.filter(c => c.id !== this.now)))
  }

  build() {
    NavDestination() {
      Stack({ alignContent: Alignment.TopStart }) {
        Backdrop()
        Column() {
          Row({ space: 12 }) {
            Round({ name: 'Back', tap: () => { this.stack.pop() } })
            Text(this.title).fontSize(22).fontWeight(FontWeight.Bold).fontColor($r('app.color.ink'))
          }.width('100%').margin({ bottom: 12 })
          Search({ placeholder: 'Search' }).height(44).borderRadius(22).backgroundColor($r('app.color.field')).margin({ bottom: 12 }).onChange((v: string) => this.filter(v))
          Column() { Pane() {
            List() {
              LazyForEach(this.source, (c: sys.Choice) => {
                ListItem() {
                  Row_({ title: c.name, note: c.note, picked: this.now === c.id, arrow: false, tap: () => { this.now = c.id; this.pick(c.id) } })
                }
              }, (c: sys.Choice) => c.id)
            }.width('100%').height('100%').scrollBar(BarState.Off).cachedCount(6).divider({ strokeWidth: 0.6, color: $r('app.color.line'), startMargin: 20, endMargin: 20 })
          } }.layoutWeight(1)
        }.width('100%').height('100%').padding({ left: 16, right: 16, top: this.top + 8, bottom: this.bottom })
      }.width('100%').height('100%')
    }.hideTitleBar(true)
  }
}

@Component
export struct ZonePage {
  build() {
    Chooser({ title: 'Time zone', all: sys.zones(), now: sys.zone(), pick: (id: string) => { sys.setZone(id) } })
  }
}

@Component
export struct RegionPage {
  build() {
    Chooser({ title: 'Region', all: sys.regions(), now: sys.region(), pick: (id: string) => { sys.setRegion(id) } })
  }
}

@Component
export struct LanguagePage {
  @State now: string = sys.language()
  @State region: string = sys.region()
  private all: sys.Choice[] = sys.languages()
  @Consume('stack') stack: NavPathStack

  build() {
    Page({ title: 'Language & region', back: () => { this.region = sys.region() } }) {
      Column() {
        Pane() {
          Row_({ title: 'Region', value: sys.regionName(this.region), tap: () => { this.stack.pushPathByName('region', null) } })
        }
        Pane({ title: 'Language', note: 'Harbor\'s new Settings itself is in English for now.' }) {
          ForEach(this.all, (c: sys.Choice, i: number) => {
            if (i > 0) {
              Rule()
            }
            Row_({ title: c.name, note: c.note === c.name ? '' : c.note, picked: sys.sameLanguage(this.now, c.id), arrow: false, tap: () => { if (sys.setLanguage(c.id)) { this.now = c.id } } })
          }, (c: sys.Choice) => c.id)
        }
      }
    }
  }
}
