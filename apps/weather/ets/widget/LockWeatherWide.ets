import { picture } from '../view/Icons';

// The lock screen itself draws the glass behind this, 6 vp smaller on every side.
// It draws widgets in one color, where any backgroundColor, a transparent one too, comes out as a dark 30%: so none may be set here.
const told: LocalStorage = new LocalStorage();

@Entry(told)
@Component
struct LockWeatherWide {
  @LocalStorageProp('temp') temp: string = '--°';
  @LocalStorageProp('range') range: string = '';
  @LocalStorageProp('words') words: string = '';
  @LocalStorageProp('icon') icon: string = 'partly';

  build() {
    Row() {
      Column() {
        Text(this.temp).fontSize(24).fontWeight(FontWeight.Medium).fontColor(Color.White).maxLines(1)
        Text(`${this.range} ${this.words.split(' | ')[0]}`).fontColor(Color.White).maxLines(1).minFontSize(8).maxFontSize(12)
      }.alignItems(HorizontalAlign.Start).layoutWeight(1)
      Image(picture(this.icon)).height('52%').aspectRatio(1)
    }
    .padding({ left: 24, right: 20, top: 8, bottom: 8 }).width('100%').height('100%')
    .accessibilityGroup(true)
    .onClick(() => postCardAction(this, { action: 'router', abilityName: 'EntryAbility' }))
  }
}
