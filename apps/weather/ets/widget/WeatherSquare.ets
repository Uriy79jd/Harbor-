import { picture } from '../view/Icons';

const told: LocalStorage = new LocalStorage();

@Entry(told)
@Component
struct WeatherSquare {
  @LocalStorageProp('city') city: string = 'Weather';
  @LocalStorageProp('temp') temp: string = '--°';
  @LocalStorageProp('range') range: string = '';
  @LocalStorageProp('words') words: string = '';
  @LocalStorageProp('icon') icon: string = 'partly';
  @LocalStorageProp('above') above: string = '#3B79E6';
  @LocalStorageProp('below') below: string = '#7DB9FA';

  build() {
    Column() {
      Row({ space: 4 }) {
        SymbolGlyph($r('sys.symbol.local_fill')).fontSize(13).fontColor([Color.White])
        Text(this.city).fontSize(14).fontColor(Color.White).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).layoutWeight(1)
        Image(picture(this.icon)).width(26).height(26)
      }.width('100%')
      Text(this.temp).fontSize(44).fontWeight(FontWeight.Bold).fontColor(Color.White).maxLines(1).margin({ top: -4 })
      Blank()
      Text(this.words).fontSize(13).fontColor(Color.White).maxLines(1).minFontSize(9).maxFontSize(13)
      Text(this.range).fontSize(13).fontColor(Color.White).maxLines(1)
    }
    .alignItems(HorizontalAlign.Start).padding(13).width('100%').height('100%')
    .linearGradient({ angle: 180, colors: [[this.above, 0], [this.below, 1]] })
    .accessibilityGroup(true)
    .onClick(() => postCardAction(this, { action: 'router', abilityName: 'EntryAbility' }))
  }
}
