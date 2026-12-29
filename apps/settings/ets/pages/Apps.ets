import * as sys from '../model/Sys'
import { bytes, Rule, Page, Pane, Row_, Switch_ } from '../parts/Parts'

@Component
export struct AppsPage {
  notifications: boolean = false
  @State apps: sys.App[] = []
  @State loading: boolean = true
  @State all: boolean = false
  @State on: Record<string, boolean> = {}
  @Consume('stack') stack: NavPathStack
  @StorageLink('changed') @Watch('load') changed: number = 0

  aboutToAppear(): void { this.load() }

  load(): void {
    sys.apps().then(l => {
      this.apps = l
      this.loading = false
      if (this.notifications) {
        l.filter(a => a.launches).forEach(a => { sys.notifies(a).then(v => { this.on[a.bundle] = v }) })
      }
    })
  }

  build() {
    Page({ title: this.notifications ? 'Notifications' : 'Apps' }) {
      Column() {
        if (this.loading) {
          LoadingProgress().width(44).color($r('app.color.soft')).margin(32)
        } else {
          Pane({ note: this.notifications ? 'Turn off an app to keep it quiet.' : '' }) {
            ForEach(this.apps.filter(a => a.launches || (this.all && !this.notifications)), (a: sys.App, i: number) => {
              if (i > 0) {
                Rule({ indent: 68 })
              }
              if (this.notifications) {
                Row() {
                  Image(a.icon).width(38).height(38).borderRadius(10).margin({ left: 16 })
                  Switch_({ title: a.label, on: this.on[a.bundle] ?? false, change: (v: boolean) => { this.on[a.bundle] = v; sys.setNotifies(a, v) } }).layoutWeight(1)
                }.width('100%')
              } else {
                Row_({ picture: a.icon, title: a.label, note: a.launches ? '' : a.bundle, tap: () => { this.stack.pushPathByName('app', a) } })
              }
            }, (a: sys.App) => a.bundle)
          }
          if (!this.notifications) {
            Pane() {
              Switch_({ title: 'Show parts of the system', on: this.all, change: (v: boolean) => { this.all = v } })
            }
          }
        }
      }
    }
  }
}

@Component
export struct AppPage {
  app: sys.App = { bundle: '', label: '', icon: '', version: '', system: false, removable: false, uid: 0, launches: false }
  @State takes: sys.Size = { app: 0, cache: 0, data: 0 }
  @State tells: boolean = false
  @Consume('stack') stack: NavPathStack

  aboutToAppear(): void { this.load() }

  load(): void {
    sys.sizeOf(this.app.bundle).then(s => { this.takes = s })
    sys.notifies(this.app).then(v => { this.tells = v })
  }

  sure(title: string, message: string, button: string, then: () => Promise<boolean>): void {
    this.getUIContext().showAlertDialog({
      title: title, message: message, autoCancel: true,
      primaryButton: { value: 'Cancel', action: () => {} },
      secondaryButton: {
        value: button, fontColor: $r('app.color.alarm'), action: () => {
          then().then(ok => {
            this.getUIContext().getPromptAction().showToast({ message: ok ? 'Done' : 'The system did not allow that' })
            this.load()
          })
        }
      }
    })
  }

  build() {
    Page({ title: this.app.label }) {
      Column() {
        Pane() {
          Row_({ picture: this.app.icon, title: this.app.label, note: `Version ${this.app.version}` })
          if (this.app.launches) {
            Rule()
            Row_({ title: 'Open', arrow: false, tap: () => { sys.openApp(this.app.bundle) } })
          }
        }
        Pane() {
          Switch_({ title: 'Notifications', on: this.tells, change: (v: boolean) => { this.tells = v; sys.setNotifies(this.app, v) } })
          Rule()
          Row_({ title: 'Permissions', tap: () => { sys.openPermissions(this.app.bundle) } })
        }
        Pane({ title: 'Storage' }) {
          Row_({ title: 'App', value: bytes(this.takes.app) })
          Rule()
          Row_({ title: 'Data', value: bytes(this.takes.data) })
          Rule()
          Row_({ title: 'Cache', value: bytes(this.takes.cache) })
          Rule()
          Row_({ title: 'Clear cache', arrow: false, tap: () => { sys.clearCache(this.app.bundle).then(() => this.load()) } })
          Rule()
          Row_({ title: 'Clear all data', alarm: true, arrow: false,
            tap: () => this.sure('Clear all data?', `Everything ${this.app.label} has saved is deleted for good.`, 'Clear', () => sys.clearData(this.app.bundle)) })
        }
        Pane() {
          Row_({ title: 'Force stop', alarm: true, arrow: false, tap: () => this.sure('Force stop?', `${this.app.label} may lose what it has not saved.`, 'Stop', () => sys.stopApp(this.app.bundle)) })
          if (this.app.removable) {
            Rule()
            Row_({ title: 'Uninstall', alarm: true, arrow: false,
              tap: () => this.sure(`Uninstall ${this.app.label}?`, 'The app and everything it has saved are deleted for good.', 'Uninstall', async () => {
                const ok = await sys.uninstall(this.app.bundle)
                if (ok) {
                  AppStorage.setOrCreate('changed', Date.now())
                  this.stack.pop()
                }
                return ok
              }) })
          }
        }
      }
    }
  }
}
