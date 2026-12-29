/* OpenHarmony's own pages, opened from ours, lie on top of its old list of settings. Going back from one would show that list, a second Settings
 * inside this one; and some, like Reset, lie on another page of it. Both run in one process, so ours can see it coming: when what was asked for is
 * left backwards, the stock part closes, and the page that opened it is there again. */
// @ts-nocheck
import uiObserver from '@ohos.arkui.observer'

const STOCK = 'com.ohos.settings.StockAbility'
let asked = 0
let floor = -1         // how deep in the stock pages the one that was asked for lies; -1 while that is not known

/** A stock page is about to open: until it is there, the list below it may be seen for a moment. */
export function opening(): void {
  asked = Date.now()
  floor = -1
}

export function watchStock(app: any): void {
  try {
    app.on('abilityLifecycle', new Proxy({
      onWindowStageCreate(ability: any, stage: any): void {
        if (ability.context.abilityInfo.name === STOCK) {
          asked = Date.now()
          listen(ability, stage, 100)
        }
      }
    }, { get: (o, name) => o[name] ?? (() => {}) }))
  } catch (e) {
    console.error(`HarborSettings watching: ${e?.code} ${e?.message}`)
  }
}

function listen(ability: any, stage: any, tries: number): void {
  try {
    uiObserver.on('navDestinationSwitch', stage.getMainWindowSync().getUIContext(), (s: any) => {
      const depth = (page: any) => typeof page === 'string' ? -1 : page?.index ?? 0
      const from = depth(s.from), to = depth(s.to)
      if (from < 0 || Date.now() - asked < 1500) {
        floor = to                                              // still opening
        return
      }
      if (floor < 0) {                                          // it was open before we listened
        floor = from
      }
      if (to < floor) {
        ability.context.terminateSelf()
      }
    })
    console.info('HarborSettings watches the stock pages')
  } catch (e) {                                                 // its page is not loaded yet
    if (tries > 0) {
      setTimeout(() => listen(ability, stage, tries - 1), 100)
    } else {
      console.error(`HarborSettings watching: ${e?.code} ${e?.message}`)
    }
  }
}
