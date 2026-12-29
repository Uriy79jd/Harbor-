import { picture } from '../view/Icons';

// For the top of the home screen: the time, and the day with its weather, on nothing but the wallpaper.
const told: LocalStorage = new LocalStorage();

@Entry(told)
@Component
struct ClockWeather {
  @LocalStorageProp('temp') temp: string = '--°';
  @LocalStorageProp('icon') icon: string = 'partly';

  build() {
    Column() {
      TextClock().format('HH:mm').fontSize(84).fontWeight(FontWeight.Bold).fontColor(Color.White).textShadow({ radius: 12, color: '#33000000', offsetY: 2 })
      Row({ space: 6 }) {
        TextClock().format('MMMM d EEEE').fontSize(16).fontColor(Color.White).textShadow({ radius: 6, color: '#4D000000', offsetY: 1 })
        if (this.temp !== '--°') {
          Text(this.temp).fontSize(16).fontColor(Color.White).textShadow({ radius: 6, color: '#4D000000', offsetY: 1 })
          Image(picture(this.icon)).width(20).height(20)
        }
      }
    }
    .justifyContent(FlexAlign.Center).width('100%').height('100%').backgroundColor(Color.Transparent)
    .accessibilityGroup(true)
    .onClick(() => postCardAction(this, { action: 'router', abilityName: 'EntryAbility' }))
  }
}
