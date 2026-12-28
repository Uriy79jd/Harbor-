import UIAbility from '@ohos.app.ability.UIAbility'
import AbilityConstant from '@ohos.app.ability.AbilityConstant'
import Want from '@ohos.app.ability.Want'
import window from '@ohos.window'
import { hold, navigationButtons } from '../model/Sys'
import { pageOf } from '../model/Map'

/* The three buttons of the navigation bar take this much, whatever the window is told (system/buttons.py). */
const BUTTONS = 48

export default class MainAbility extends UIAbility {
  private main?: window.Window

  onCreate(want: Want, param: AbilityConstant.LaunchParam): void {
    hold(this.context)
    this.wanted(want)
  }

  onNewWant(want: Want, param: AbilityConstant.LaunchParam): void {
    this.wanted(want)
  }

  /* Another app, or the control center, asks for one page; what is not ours the stock pages show. */
  private wanted(want: Want): void {
    const uri = want.uri ? want.uri : (want.parameters?.['shortcutUri'] as string | undefined)
    if (uri) {
      AppStorage.setOrCreate('wanted', pageOf(uri))
    }
  }

  onWindowStageCreate(stage: window.WindowStage): void {
    AppStorage.setOrCreate('top', 40)
    AppStorage.setOrCreate('bottom', BUTTONS)
    stage.loadContent('pages/Index', () => {
      this.main = stage.getMainWindowSync()
      this.main.setWindowLayoutFullScreen(true).catch(() => {})
      this.room()
      this.main.on('avoidAreaChange', () => this.room())
    })
  }

  onForeground(): void {
    this.room()
    AppStorage.setOrCreate('shown', Date.now())
  }

  private room(): void {
    if (!this.main) {
      return
    }
    try {
      const ui = this.main.getUIContext()
      const top = this.main.getWindowAvoidArea(window.AvoidAreaType.TYPE_SYSTEM)
      const low = this.main.getWindowAvoidArea(window.AvoidAreaType.TYPE_NAVIGATION_INDICATOR)
      const bar = Math.max(ui.px2vp(low.bottomRect.height), ui.px2vp(top.bottomRect.height))
      AppStorage.setOrCreate('top', Math.max(ui.px2vp(top.topRect.height), 24))
      AppStorage.setOrCreate('bottom', navigationButtons() ? Math.max(bar, BUTTONS) : Math.max(bar, 20))
    } catch (e) {
    }
  }
}
