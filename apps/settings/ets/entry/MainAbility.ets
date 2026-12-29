import UIAbility from '@ohos.app.ability.UIAbility'
import AbilityConstant from '@ohos.app.ability.AbilityConstant'
import Want from '@ohos.app.ability.Want'
import window from '@ohos.window'
import { Room } from '../common/Room'
import { hold } from '../model/Sys'
import { watchStock } from '../model/Stock'
import { pageOf } from '../model/Map'

export default class MainAbility extends UIAbility {
  onCreate(want: Want, param: AbilityConstant.LaunchParam): void {
    hold(this.context)
    watchStock(this.context.getApplicationContext())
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
    Room.watch(stage)
    stage.loadContent('pages/Index')
  }

  onForeground(): void {
    AppStorage.setOrCreate('shown', Date.now())
  }
}
