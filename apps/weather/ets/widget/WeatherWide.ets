import { picture } from '../view/Icons';

const told: LocalStorage = new LocalStorage();

@Entry(told)
@Component
struct WeatherWide {
  @LocalStorageProp('city') city: string = 'Weather';
  @LocalStorageProp('temp') temp: string = '--°';
  @LocalStorageProp('range') range: string = '';
  @LocalStorageProp('words') words: string = '';
  @LocalStorageProp('above') above: string = '#3B79E6';
  @LocalStorageProp('below') below: string = '#7DB9FA';
  @LocalStorageProp('times') times: string[] = [];
  @LocalStorageProp('temps') temps: string[] = [];
  @LocalStorageProp('icons') icons: string[] = [];

  build() {
    Column() {
      Row() {
        Column() {
          Row({ space: 4 }) {
            SymbolGlyph($r('sys.symbol.local_fill')).fontSize(13).fontColor([Color.White])
            Text(this.city).fontSize(14).fontColor(Color.White).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis })
          }
          Text(this.temp).fontSize(38).fontWeight(FontWeight.Bold).fontColor(Color.White).maxLines(1).margin({ top: -2 })
        }.alignItems(HorizontalAlign.Start).layoutWeight(1)
        Column({ space: 2 }) {
          Text(this.words).fontSize(13).fontColor(Color.White).maxLines(1)
          Text(this.range).fontSize(13).fontColor(Color.White).maxLines(1)
        }.alignItems(HorizontalAlign.End).margin({ top: 2 })
      }.width('100%').alignItems(VerticalAlign.Top)
      Blank()
      Row() {
        ForEach(this.times, (time: string, i: number) => {
          Column({ space: 2 }) {
            Text(time).fontSize(11).fontColor('#CCFFFFFF').maxLines(1)
            Image(picture(this.icons[i])).width(22).height(22)
            Text(this.temps[i]).fontSize(12).fontWeight(FontWeight.Medium).fontColor(Color.White).maxLines(1)
          }
        }, (time: string, i: number) => `${time} ${this.icons[i]} ${this.temps[i]}`)
      }.width('100%').justifyContent(FlexAlign.SpaceBetween)
    }
    .padding(13).width('100%').height('100%')
    .linearGradient({ angle: 180, colors: [[this.above, 0], [this.below, 1]] })
    .accessibilityGroup(true)
    .onClick(() => postCardAction(this, { action: 'router', abilityName: 'EntryAbility' }))
  }
}
