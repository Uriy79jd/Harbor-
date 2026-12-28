import { picture } from '../view/Icons';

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
    .justifyContent(FlexAlign.Center).width('100%').height('100%').borderRadius('50%').backgroundColor('#33FFFFFF')
    .accessibilityGroup(true)
    .onClick(() => postCardAction(this, { action: 'router', abilityName: 'EntryAbility' }))
  }
}
