// All tabs, side by side, with a picture of each.
import { Glass, GlassStyle } from './Look';
import { browser, Tab } from '../model/Browser';
import { screen } from '../model/Screen';
import { Choice, RoundButton, SiteSign } from './Parts';

@ComponentV2
export struct Overview {
  @Local hidden: boolean = browser.current.private;
  @Event done: () => void = () => {
  };

  @Computed
  get tabs(): Tab[] {
    return browser.tabs.filter((t: Tab) => t.private === this.hidden);
  }

  @Builder
  card(tab: Tab) {
    Column() {
      Row({ space: 6 }) {
        if (tab.icon) {
          Image(tab.icon).width(16).height(16).borderRadius(4)
        }
        Text(tab.name()).fontSize(13).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).layoutWeight(1)
          .fontColor(this.hidden ? Color.White : $r('app.color.text'))
        SymbolGlyph($r('sys.symbol.xmark')).fontSize(14).fontColor([this.hidden ? Color.White : $r('app.color.text')]).padding(9)
          .accessibilityText('Close ' + tab.name())
          .onClick(() => this.getUIContext().animateTo({ duration: 250, curve: Curve.Friction }, () => browser.close(tab)))
      }.height(38).padding({ left: 12, right: 3 })
      Stack() {
        if (tab.picture && !tab.start) {
          Image(tab.picture).width('100%').height('100%').objectFit(ImageFit.Cover).draggable(false)
        } else if (tab.address === '' || tab.start) {
          SymbolGlyph($r('sys.symbol.star_fill')).fontSize(40).fontColor([this.hidden ? '#66FFFFFF' : $r('app.color.accent')])
        } else {
          SiteSign({ address: tab.address, side: 60 })
        }
      }
      .width('100%')
      .layoutWeight(1)
      .backgroundColor(tab.picture && !tab.start ? Color.White : $r('app.color.card'))
      .borderRadius(18)
      .clip(true)
    }
    .width('100%')
    .height(230)
    .padding(4)
    .borderRadius(22)
    .attributeModifier(new Glass({ style: GlassStyle.THIN }))
    .outline({ width: tab === browser.current ? 2.5 : 0, color: $r('app.color.accent'), radius: 24 })
    .onClick(() => {
      browser.select(tab);
      this.done();
    })
  }

  build() {
    Stack({ alignContent: Alignment.Bottom }) {
      Grid() {
        ForEach(this.tabs, (tab: Tab) => {
          GridItem() {
            this.card(tab)
          }
          .transition(TransitionEffect.OPACITY.combine(TransitionEffect.scale({ x: 0.8, y: 0.8 })))
        }, (tab: Tab) => `${tab.id}`)
      }
      .columnsTemplate(screen.top > 0 ? '1fr 1fr' : '1fr 1fr 1fr')
      .rowsGap(14)
      .columnsGap(14)
      .width('100%')
      .height('100%')
      .scrollBar(BarState.Off)
      .edgeEffect(EdgeEffect.Spring, { alwaysEnabled: true })
      .padding({ left: 14, right: 14, top: screen.top + 12, bottom: screen.bottom + 80 })

      if (this.tabs.length === 0) {
        Text(this.hidden ? 'No private tabs' : 'No tabs').fontSize(17).fontColor(this.hidden ? '#CCFFFFFF' : $r('app.color.text_quiet')).height('100%')
          .hitTestBehavior(HitTestMode.None)
      }

      Row({ space: 10 }) {
        RoundButton({
          symbol: $r('sys.symbol.plus'), name: 'New tab', side: 50, light: this.hidden,
          press: () => {
            browser.open('', this.hidden);
            this.done();
          }
        })
        Choice({
          words: ['Tabs', 'Private'], chosen: this.hidden ? 1 : 0, light: this.hidden,
          choose: (i: number) => {
            this.getUIContext().animateTo({ duration: 250 }, () => {
              this.hidden = i === 1;
            });
          }
        }).layoutWeight(1)
        RoundButton({ symbol: $r('sys.symbol.checkmark'), name: 'Done', side: 50, light: this.hidden, press: () => this.done() })
      }
      .constraintSize({ maxWidth: 640 })
      .padding({ left: 14, right: 14 })
      .margin({ bottom: screen.bottom + 8 })
    }
    .width('100%')
    .height('100%')
    .linearGradient({
      angle: 170,
      colors: this.hidden ? [[$r('app.color.private_top'), 0], [$r('app.color.private_bottom'), 1]] :
        [[$r('app.color.sky_top'), 0], [$r('app.color.sky_middle'), 0.55], [$r('app.color.sky_bottom'), 1]]
    })
  }
}
