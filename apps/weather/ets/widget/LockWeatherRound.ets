import { picture } from '../view/Icons';

// The lock screen itself draws the glass behind this, 6 vp smaller on every side.
// It draws widgets in one color, where any backgroundColor, a transparent one too, comes out as a dark 30%: so none may be set here.
const told: LocalStorage = new LocalStorage();

@Entry(told)
@Component
struct LockWeatherRound {
  @LocalStorageProp('temp') temp: string = '--°';
  @LocalStorageProp('icon') icon: string = 'partly';

  build() {
    Column({ space: 1 }) {
      Image(picture(this.icon)).width('40%').aspectRatio(1)
      Text(this.temp).fontSize(18).fontWeight(FontWeight.Medium).fontColor(Color.White).maxLines(1).minFontSize(10).maxFontSize(18)
    }
    .justifyContent(FlexAlign.Center).padding(9).width('100%').height('100%')
    .accessibilityGroup(true)
    .onClick(() => postCardAction(this, { action: 'router', abilityName: 'EntryAbility' }))
  }
}
