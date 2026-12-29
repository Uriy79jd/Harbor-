import * as sys from '../model/Sys'
import { bytes, Rule, Page, Pane, Row_, Slide, Switch_ } from '../parts/Parts'

@Component
export struct InternetPage {
  @State net: sys.Net = { online: false, address: '', dns: '' }

  aboutToAppear(): void { sys.net().then(n => { this.net = n }) }

  build() {
    Page({ title: 'Internet' }) {
      Column() {
        Pane({ note: 'Harbor uses the connection of your iPhone, whether that is Wi-Fi or cellular. iOS does not let an app switch networks, so choose the network in the iPhone\'s own Settings.' }) {
          Row_({ icon: $r('sys.symbol.wifi'), tint: this.net.online ? '#30B65A' : '#7B8494', title: 'iPhone\'s connection', value: this.net.online ? 'Connected' : 'Offline' })
        }
        if (this.net.address || this.net.dns) {
          Pane({ title: 'Details' }) {
            Row_({ title: 'Address', value: this.net.address || '–' })
            Rule()
            Row_({ title: 'Name servers', value: this.net.dns || '–' })
          }
        }
        Pane() {
          Row_({ title: 'VPN', tap: () => { sys.openStock('vpn_settings') } })
        }
      }
    }
  }
}

@Component
export struct BluetoothPage {
  @State on: boolean = false
  @State near: sys.Near[] = []
  @State looking: boolean = false
  private seen: Map<string, sys.Near> = new Map()
  private last: number = 0
  private gone: boolean = false

  aboutToAppear(): void {
    this.on = sys.radioOn()
    sys.onRadio(() => {
      if (!this.gone) {
        this.on = sys.radioOn()
        this.search()
      }
    })
    this.search()
  }

  aboutToDisappear(): void {
    this.gone = true
    sys.stopLooking()
  }

  search(): void {
    if (!this.on) {
      sys.stopLooking()
      this.looking = false
      this.near = []
      this.seen.clear()
      return
    }
    if (this.looking) { return }
    this.looking = sys.look((list: sys.Near[]) => {
      let fresh = false
      list.forEach(d => {
        if (d.name) {
          fresh = fresh || !this.seen.has(d.id)
          this.seen.set(d.id, d)
        }
      })
      if (fresh || Date.now() - this.last > 2000) {
        this.last = Date.now()
        this.near = Array.from(this.seen.values()).sort((a, b) => b.strength - a.strength).slice(0, 40)
      }
    })
  }

  build() {
    Page({ title: 'Bluetooth' }) {
      Column() {
        Pane({ note: 'iOS gives apps low-energy devices only: sensors, watches, trackers and the like. Headphones, speakers and keyboards connect in the iPhone\'s own Settings.' }) {
          Switch_({ icon: $r('sys.symbol.bluetooth'), tint: '#0A84FF', title: 'Bluetooth', on: this.on, change: (v: boolean) => { sys.setRadio(v) } })
        }
        if (this.on) {
          Pane({ title: this.looking ? 'Nearby, still looking' : 'Nearby' }) {
            if (this.near.length === 0) {
              Row_({ title: 'No device with a name found yet', arrow: false })
            }
            ForEach(this.near, (d: sys.Near, i: number) => {
              if (i > 0) {
                Rule()
              }
              Row_({ title: d.name, value: d.strength > -60 ? 'Close' : d.strength > -80 ? 'Near' : 'Far' })
            }, (d: sys.Near) => d.id + (d.strength > -60 ? 'c' : d.strength > -80 ? 'n' : 'f'))
          }
        }
      }
    }
  }
}

@Component
export struct HomePage {
  @State buttons: boolean = sys.navigationButtons()

  pick(on: boolean): void {
    if (sys.setNavigationButtons(on)) { this.buttons = on }
  }

  build() {
    Page({ title: 'Home screen & navigation' }) {
      Column() {
        Pane({ title: 'Getting around', note: 'On an iPhone the buttons work best: a swipe up from the edge belongs to iOS and opens its app switcher.' }) {
          Row_({ title: 'Three buttons', note: 'Back, home and recent apps', picked: this.buttons, arrow: false, tap: () => this.pick(true) })
          Rule()
          Row_({ title: 'Gestures', note: 'Swipe in from an edge', picked: !this.buttons, arrow: false, tap: () => this.pick(false) })
        }
        Pane() {
          Row_({ title: 'Wallpaper & style', tap: () => { sys.openStock('theme_settings') } })
        }
      }
    }
  }
}

const SLEEPS: number[] = [15000, 30000, 60000, 120000, 300000, 600000]

function span(ms: number): string {
  return ms < 60000 ? `${ms / 1000} seconds` : ms === 60000 ? '1 minute' : `${ms / 60000} minutes`
}

@Component
export struct DisplayPage {
  @State dark: boolean = sys.isDark()
  @State light: number = sys.light()
  @State letters: number = sys.fontScale()
  @State bold: boolean = sys.fontWeight() > 1
  @State sleep: number = sys.sleepAfter()

  build() {
    Page({ title: 'Display & text' }) {
      Column() {
        Pane({ title: 'Brightness' }) {
          Slide({ low: $r('sys.symbol.sun_min'), high: $r('sys.symbol.sun_max'), at: this.light, least: sys.LIGHT_LOW, most: sys.LIGHT_HIGH, change: (v: number) => { sys.setLight(v) } })
        }
        Pane() {
          Switch_({ icon: $r('sys.symbol.moon_fill'), tint: '#5B5BD6', title: 'Dark mode', on: this.dark, change: (v: boolean) => { sys.setDark(v) } })
        }
        Pane({ title: 'Text' }) {
          Slide({ low: $r('sys.symbol.textformat'), high: $r('sys.symbol.textformat_size_square'), title: 'Size', at: this.letters, least: 0.85, most: 1.45, step: 0.15, live: false,
            change: (v: number) => { sys.setFontScale(Math.round(v * 100) / 100) } })
          Rule()
          Switch_({ title: 'Bold text', on: this.bold, change: (v: boolean) => { sys.setFontWeight(v ? 1.25 : 1) } })
        }
        Pane({ title: 'Screen off after' }) {
          ForEach(SLEEPS, (ms: number, i: number) => {
            if (i > 0) {
              Rule()
            }
            Row_({ title: span(ms), picked: this.sleep === ms, arrow: false, tap: () => { if (sys.setSleepAfter(ms)) { this.sleep = ms } } })
          }, (ms: number) => `${ms}`)
        }
      }
    }
  }
}

interface Voice { kind: number; title: string }
const VOICES: Voice[] = [{ kind: 3, title: 'Music and video' }, { kind: 2, title: 'Ringtone and notifications' }, { kind: 4, title: 'Alarm' }]

@Component
export struct SoundPage {
  @State loud: sys.Loud[] = []
  @State mode: number = 2

  aboutToAppear(): void { this.load() }

  load(): void {
    sys.loudness(VOICES.map((v): number => v.kind)).then(l => { this.loud = l })
    sys.ringer().then(m => { this.mode = m })
  }

  pick(m: number): void {
    sys.setRinger(m).then(ok => { if (ok) { this.mode = m; this.load() } })
  }

  build() {
    Page({ title: 'Sound & vibration' }) {
      Column() {
        Pane({ title: 'Mode' }) {
          Row_({ icon: $r('sys.symbol.bell_fill'), tint: '#0A84FF', title: 'Sound', picked: this.mode === 2, arrow: false, tap: () => this.pick(2) })
          Rule({ indent: 64 })
          Row_({ icon: $r('sys.symbol.rectangle_portrait_wave_2_fill'), tint: '#FF8A1F', title: 'Vibrate', picked: this.mode === 1, arrow: false, tap: () => this.pick(1) })
          Rule({ indent: 64 })
          Row_({ icon: $r('sys.symbol.bell_slash_fill'), tint: '#7B8494', title: 'Silent', picked: this.mode === 0, arrow: false, tap: () => this.pick(0) })
        }
        if (this.loud.length) {
          Pane({ title: 'Volume' }) {
            ForEach(this.loud, (l: sys.Loud, i: number) => {
              Slide({ title: VOICES[i].title, low: $r('sys.symbol.speaker_fill'), high: $r('sys.symbol.speaker_wave_3_fill'), at: l.now, least: l.least, most: l.most, change: (v: number) => { sys.setLoudness(l.kind, v) } })
            }, (l: sys.Loud) => `${l.kind} ${l.now}`)
          }
        }
        Pane() {
          Row_({ title: 'Ringtones and more', tap: () => { sys.openStock('volume_settings') } })
        }
      }
    }
  }
}

interface Part { name: string; size: number; color: string }

@Component
export struct StoragePage {
  @State s: sys.Space = { total: 0, free: 0, apps: 0, pictures: 0, videos: 0, sounds: 0, files: 0 }
  @Consume('stack') stack: NavPathStack

  aboutToAppear(): void { sys.space().then(s => { this.s = s }) }

  parts(): Part[] {
    const s = this.s, known = s.apps + s.pictures + s.videos + s.sounds + s.files
    const all: Part[] = [{ name: 'Apps and their data', size: s.apps, color: '#0A84FF' }, { name: 'Pictures', size: s.pictures, color: '#FF8A1F' }, { name: 'Videos', size: s.videos, color: '#8E5CF6' },
      { name: 'Sound', size: s.sounds, color: '#F2528D' }, { name: 'Files', size: s.files, color: '#30B65A' }, { name: 'System and other', size: Math.max(0, s.total - s.free - known), color: '#7B8494' }]
    return all.filter(p => p.size > 0)
  }

  build() {
    Page({ title: 'Storage' }) {
      Column() {
        if (this.s.total > 0) {
          Pane({ note: 'This is the storage of your iPhone, so what iOS and its apps use counts as other.' }) {
            Column() {
              Row() {
                Text(bytes(this.s.free)).fontSize(28).fontWeight(FontWeight.Bold).fontColor($r('app.color.ink'))
                Text(` free of ${bytes(this.s.total)}`).fontSize(16).fontColor($r('app.color.soft'))
              }.alignItems(VerticalAlign.Bottom).width('100%')
              Row() {
                ForEach(this.parts(), (p: Part) => {
                  Column().height('100%').width(`${p.size / this.s.total * 100}%`).backgroundColor(p.color)
                }, (p: Part) => `${p.name}${p.size}`)
              }.width('100%').height(16).borderRadius(8).clip(true).backgroundColor($r('app.color.line')).margin({ top: 12 })
            }.padding(16)
            ForEach(this.parts(), (p: Part) => {
              Row() {
                Circle({ width: 10, height: 10 }).fill(p.color).margin({ right: 12 })
                Text(p.name).fontSize(16).fontColor($r('app.color.ink')).layoutWeight(1)
                Text(bytes(p.size)).fontSize(15).fontColor($r('app.color.soft'))
              }.padding({ left: 16, right: 16 }).height(44)
            }, (p: Part) => `${p.name}${p.size}`)
          }
        }
        Pane() {
          Row_({ title: 'Apps', note: 'See what each one takes, clear or remove it', tap: () => { this.stack.pushPathByName('apps', null) } })
        }
      }
    }
  }
}

@Component
export struct BatteryPage {
  @State charge: number = sys.charge()
  @State plugged: boolean = sys.charging()
  @State saving: boolean = sys.saving()
  private timer: number = 0

  aboutToAppear(): void { this.timer = setInterval(() => { this.charge = sys.charge(); this.plugged = sys.charging() }, 10000) }

  aboutToDisappear(): void { clearInterval(this.timer) }

  build() {
    Page({ title: 'Battery' }) {
      Column() {
        Pane() {
          Column() {
            Row() {
              Text(`${this.charge}%`).fontSize(34).fontWeight(FontWeight.Bold).fontColor($r('app.color.ink')).layoutWeight(1)
              if (this.plugged) {
                SymbolGlyph($r('sys.symbol.battery_bolt_fill')).fontSize(26).fontColor(['#30B65A'])
                Text('Charging').fontSize(15).fontColor($r('app.color.soft')).margin({ left: 6 })
              }
            }.width('100%')
            Progress({ value: this.charge, total: 100, type: ProgressType.Capsule }).width('100%').height(20).color(this.charge <= 20 ? '#FF453A' : '#30B65A').style({ borderWidth: 0 }).backgroundColor($r('app.color.line')).margin({ top: 10 })
          }.padding(16)
        }
        Pane({ note: 'OpenHarmony holds back what apps do in the background. The iPhone\'s own Low Power Mode is separate.' }) {
          Switch_({ icon: $r('sys.symbol.battery_leaf_fill'), tint: '#30B65A', title: 'Power saving', on: this.saving,
            change: (v: boolean) => { this.saving = v; sys.setSaving(v).then(() => { this.saving = sys.saving() }) } })
        }
      }
    }
  }
}

interface Aid { name: string; title: string; note: string }
const AIDS: Aid[] = [{ name: 'highContrastText', title: 'High-contrast text', note: 'Outlines text so that it stands out' }, { name: 'invertColor', title: 'Invert colors', note: '' },
  { name: 'animationOff', title: 'Reduce animations', note: 'Moves less when things open and close' }, { name: 'audioMono', title: 'Mono audio', note: 'The same sound on both sides' }]

@Component
export struct AccessibilityPage {
  @State on: boolean[] = [false, false, false, false]

  aboutToAppear(): void { Promise.all(AIDS.map((a): Promise<boolean> => sys.aid(a.name))).then(v => { this.on = v }) }

  build() {
    Page({ title: 'Accessibility' }) {
      Column() {
        Pane() {
          ForEach(AIDS, (a: Aid, i: number) => {
            if (i > 0) {
              Rule()
            }
            Switch_({ title: a.title, note: a.note, on: this.on[i], change: (v: boolean) => { this.on[i] = v; sys.setAid(a.name, v) } })
          }, (a: Aid) => a.name)
        }
        Pane() {
          Row_({ title: 'More accessibility', note: 'Screen reader, shortcut, color correction', tap: () => { sys.openStock('accessibility_feature') } })
        }
      }
    }
  }
}

@Component
export struct AboutPage {
  @State name: string = sys.deviceName()
  private facts: sys.Fact[] = sys.facts()

  build() {
    Page({ title: 'About this phone' }) {
      Column() {
        Pane({ title: 'Name' }) {
          TextInput({ text: this.name }).fontSize(17).backgroundColor(Color.Transparent).height(52).maxLength(32).enterKeyType(EnterKeyType.Done).fontColor($r('app.color.ink'))
            .onChange((v: string) => { this.name = v }).onEditChange((editing: boolean) => { if (!editing && this.name.trim()) { sys.setDeviceName(this.name.trim()) } })
        }
        Pane() {
          ForEach(this.facts, (f: sys.Fact, i: number) => {
            if (i > 0) {
              Rule()
            }
            Row_({ title: f.name, value: f.text || '–' })
          }, (f: sys.Fact) => f.name)
        }
        Pane({ note: 'Harbor\'s own settings and its report open when you shake the phone or hold three fingers on the screen.' }) {
          Row_({ title: 'Open-source licenses and legal', tap: () => { sys.openStock('about_device') } })
        }
      }
    }
  }
}
