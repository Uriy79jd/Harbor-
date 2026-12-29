// What a new tab shows: a field to search in, the favourites, and what was open lately.
import { Glass, GlassStyle } from './Look';
import { shortAddress } from '../model/Address';
import { browser, Tab } from '../model/Browser';
import { screen } from '../model/Screen';
import { Place, store } from '../model/Store';
import { SiteSign } from './Parts';

@ComponentV2
export struct StartPage {
  @Param @Require tab: Tab;
  @Event search: () => void = () => {
  };
  @Event hold: (place: Place) => void = () => {
  };

  @Computed
  get lately(): Place[] {
    return store.history.slice(0, 5);
  }

  private hello(): string {
    const hour = new Date().getHours();
    return hour < 5 ? 'Good night' : hour < 12 ? 'Good morning' : hour < 18 ? 'Good afternoon' : 'Good evening';
  }

  @Builder
  privatePart() {
    Column({ space: 14 }) {
      SymbolGlyph($r('sys.symbol.eyes_glasses_below_hat_filled')).fontSize(56).fontColor([Color.White])
      Text('Private tab').fontSize(24).fontWeight(FontWeight.Bold).fontColor(Color.White)
      Text('Pages you open here are left out of your history, and their cookies are deleted when the last private tab closes. Websites and your network can still see your visits.')
        .fontSize(15).lineHeight(22).fontColor('#CCFFFFFF').textAlign(TextAlign.Center)
    }
    .width('100%')
    .padding(24)
    .margin({ top: 24 })
    .borderRadius(28)
    .attributeModifier(new Glass({ style: GlassStyle.THIN, tint: '#22FFFFFF', lively: false }))
  }

  @Builder
  heading(text: string) {
    Text(text).fontSize(18).fontWeight(FontWeight.Bold).fontColor($r('app.color.text')).width('100%').margin({ top: 28, bottom: 12 })
  }

  build() {
    Scroll() {
      Column() {
        Text(this.tab.private ? 'Browse privately' : this.hello())
          .fontSize(32).fontWeight(FontWeight.Bold)
          .fontColor(this.tab.private ? Color.White : $r('app.color.text'))
          .width('100%').margin({ top: 36, bottom: 18 })
        Row({ space: 10 }) {
          SymbolGlyph($r('sys.symbol.magnifyingglass')).fontSize(20).fontColor([this.tab.private ? '#CCFFFFFF' : $r('app.color.text_quiet')])
          Text('Search or enter a website').fontSize(17).fontColor(this.tab.private ? '#CCFFFFFF' : $r('app.color.text_quiet'))
        }
        .width('100%')
        .height(54)
        .padding({ left: 18, right: 18 })
        .borderRadius(27)
        .attributeModifier(new Glass({ style: GlassStyle.THIN }))
        .accessibilityText('Search or enter a website')
        .onClick(() => this.search())

        if (this.tab.private) {
          this.privatePart()
        } else {
          if (store.favourites.length > 0) {
            this.heading('Favourites')
            Grid() {
              ForEach(store.favourites, (place: Place) => {
                GridItem() {
                  Column({ space: 8 }) {
                    SiteSign({ address: place.address, side: 58 })
                    Text(place.title).fontSize(12).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).fontColor($r('app.color.text'))
                  }
                  .width('100%')
                  .onClick(() => browser.load(place.address))
                  .gesture(LongPressGesture().onAction(() => this.hold(place)))
                }
              }, (place: Place) => place.address + place.title)
            }
            .columnsTemplate('1fr 1fr 1fr 1fr')
            .rowsGap(18)
            .columnsGap(8)
            .padding({ top: 18, bottom: 18, left: 8, right: 8 })
            .borderRadius(28)
            .height(Math.ceil(store.favourites.length / 4) * 98 + 18)
            .scrollBar(BarState.Off)
            .enableScrollInteraction(false)
            .attributeModifier(new Glass({ style: GlassStyle.THIN, lively: false }))
          }
          if (this.lately.length > 0) {
            this.heading('Lately')
            Column() {
              ForEach(this.lately, (place: Place, i: number) => {
                Row({ space: 12 }) {
                  SiteSign({ address: place.address, side: 34 })
                  Column({ space: 2 }) {
                    Text(place.title).fontSize(15).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).fontColor($r('app.color.text'))
                    Text(shortAddress(place.address)).fontSize(12).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).fontColor($r('app.color.text_quiet'))
                  }.alignItems(HorizontalAlign.Start).layoutWeight(1)
                }
                .width('100%')
                .height(58)
                .onClick(() => browser.load(place.address))
                if (i < this.lately.length - 1) {
                  Divider().color($r('app.color.line')).margin({ left: 46 })
                }
              }, (place: Place) => place.address + place.title)
            }
            .padding({ left: 16, right: 16, top: 4, bottom: 4 })
            .borderRadius(28)
            .attributeModifier(new Glass({ style: GlassStyle.THIN, lively: false }))
          }
        }
      }
      .padding({ left: 20, right: 20, top: screen.top, bottom: screen.bottom + 84 })
      .constraintSize({ minHeight: '100%', maxWidth: 640 })
    }
    .width('100%')
    .height('100%')
    .align(Alignment.Top)
    .scrollBar(BarState.Off)
    .edgeEffect(EdgeEffect.Spring, { alwaysEnabled: true })
    .linearGradient({
      angle: 170,
      colors: this.tab.private ? [[$r('app.color.private_top'), 0], [$r('app.color.private_bottom'), 1]] :
        [[$r('app.color.sky_top'), 0], [$r('app.color.sky_middle'), 0.55], [$r('app.color.sky_bottom'), 1]]
    })
  }
}
