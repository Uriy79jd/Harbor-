// The glass bar at the lower edge: back, the address, tabs, more. While a page is read downwards it shrinks to the site's name.
import { Glass, GlassStyle, veil } from './Look';
import { searchIn, siteOf } from '../model/Address';
import { browser, Tab } from '../model/Browser';
import { screen } from '../model/Screen';
import { curves } from '@kit.ArkUI';
import { RoundButton } from './Parts';

export const BAR = 50;
export const SMALL = 28;

@ComponentV2
export struct Bar {
  @Param @Require tab: Tab;
  @Param small: boolean = false;
  @Event edit: () => void = () => {
  };
  @Event overview: () => void = () => {
  };
  @Event more: () => void = () => {
  };
  @Event grow: () => void = () => {
  };
  @Local pull: number = 0;

  @Computed
  get light(): boolean {
    return this.tab.start ? this.tab.private : (this.tab.private || this.tab.colorIsDark);
  }

  @Computed
  get veil(): string {
    return this.tab.start ? '' : veil(this.light || screen.night);
  }

  @Computed
  get label(): string {
    return this.tab.start || this.tab.address === '' ? 'Search or address' : (searchIn(this.tab.address) || siteOf(this.tab.address));
  }

  @Computed
  get sign(): Resource {
    if (this.tab.start || searchIn(this.tab.address) !== '') {
      return $r('sys.symbol.magnifyingglass');
    }
    return this.tab.failure === 'NOT_SAFE' || !this.tab.secure ? $r('sys.symbol.exclamationmark_triangle') : $r('sys.symbol.lock_fill');
  }

  @Builder
  address() {
    Stack({ alignContent: Alignment.Bottom }) {
      Row({ space: 8 }) {
        SymbolGlyph(this.sign).fontSize(15).fontColor([this.light ? '#CCFFFFFF' : $r('app.color.text_quiet')])
        Text(this.label).fontSize(16).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).layoutWeight(1)
          .fontColor(this.tab.start ? (this.light ? '#CCFFFFFF' : $r('app.color.text_quiet')) : (this.light ? Color.White : $r('app.color.text')))
        if (!this.tab.start) {
          SymbolGlyph(this.tab.progress < 100 ? $r('sys.symbol.xmark') : $r('sys.symbol.arrow_clockwise'))
            .fontSize(18)
            .fontColor([this.light ? Color.White : $r('app.color.text')])
            .padding(10)
            .accessibilityText(this.tab.progress < 100 ? 'Stop' : 'Reload')
            .onClick(() => browser.reload())
        }
      }
      .width('100%')
      .height('100%')
      .padding({ left: 16, right: this.tab.start ? 16 : 6 })
      if (!this.tab.start && this.tab.progress < 100) {
        Row() {
          Row().height(3).borderRadius(1.5).backgroundColor($r('app.color.accent')).width(`${Math.max(4, this.tab.progress)}%`)
            .animation({ duration: 250, curve: Curve.EaseOut })
        }.width('100%').padding({ left: 22, right: 22 }).margin({ bottom: 2 })
      }
    }
    .layoutWeight(1)
    .height(BAR)
    .borderRadius(BAR / 2)
    .clip(false)
    .translate({ x: this.pull })
    .attributeModifier(new Glass({ style: GlassStyle.THIN, tint: this.veil }))
    .accessibilityText('Address: ' + this.label)
    .onClick(() => this.edit())
    .gesture(PanGesture({ direction: PanDirection.All, distance: 12 })
      .onActionUpdate((e: GestureEvent) => {
        this.pull = e.offsetX * 0.35;
      })
      .onActionEnd((e: GestureEvent) => {
        const list = browser.tabs, at = list.indexOf(this.tab);
        this.getUIContext().animateTo({ curve: curves.springMotion(0.4, 0.7) }, () => {
          this.pull = 0;
        });
        if (e.offsetY < -36 && Math.abs(e.offsetY) > Math.abs(e.offsetX)) {
          this.overview();
        } else if (e.offsetX < -70 && at < list.length - 1) {
          browser.select(list[at + 1]);
        } else if (e.offsetX > 70 && at > 0) {
          browser.select(list[at - 1]);
        }
      })
      .onActionCancel(() => {
        this.pull = 0;
      }))
  }

  build() {
    Column() {
      if (this.small) {
        Row({ space: 5 }) {
          SymbolGlyph(this.sign).fontSize(11).fontColor([this.light ? '#CCFFFFFF' : $r('app.color.text_quiet')])
          Text(this.label).fontSize(12).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).constraintSize({ maxWidth: 200 })
            .fontColor(this.light ? Color.White : $r('app.color.text'))
        }
        .height(SMALL)
        .padding({ left: 14, right: 14 })
        .borderRadius(SMALL / 2)
        .attributeModifier(new Glass({ style: GlassStyle.THIN, tint: this.veil }))
        .onClick(() => this.grow())
        .transition(TransitionEffect.OPACITY.combine(TransitionEffect.scale({ x: 1.5, y: 1.5 })).animation({ duration: 220, curve: Curve.EaseOut }))
      } else {
        Row({ space: 8 }) {
          RoundButton({
            symbol: $r('sys.symbol.chevron_left'), name: 'Back', side: BAR, light: this.light, over: !this.tab.start, usable: !this.tab.start,
            press: () => {
              browser.back();
            }
          })
          if (this.tab.canForward || (this.tab.start && this.tab.address !== '')) {
            RoundButton({ symbol: $r('sys.symbol.chevron_right'), name: 'Forward', side: BAR, light: this.light, over: !this.tab.start, press: () => browser.forward() })
          }
          this.address()
          RoundButton({ symbol: $r('sys.symbol.plus_square_on_square'), badge: `${browser.tabs.length}`, name: 'Tabs', side: BAR, light: this.light, over: !this.tab.start, press: () => this.overview() })
          RoundButton({ symbol: $r('sys.symbol.line_3_horizontal'), name: 'More', side: BAR, light: this.light, over: !this.tab.start, press: () => this.more() })
        }
        .width('100%')
        .constraintSize({ maxWidth: 640 })
        .padding({ left: 12, right: 12 })
        .transition(TransitionEffect.OPACITY.combine(TransitionEffect.scale({ x: 0.7, y: 0.6 })).combine(TransitionEffect.translate({ y: 14 })).animation({ duration: 260, curve: Curve.EaseOut }))
      }
    }
    .width('100%')
    .justifyContent(FlexAlign.End)
    .margin({ bottom: screen.bottom + (this.small ? 3 : 4) })
    .hitTestBehavior(HitTestMode.Transparent)
  }
}
