// Typing an address or a search: the field stands above the keyboard, what fits stands above the field.
import { Glass, GlassStyle, veil } from './Look';
import { ENGINES, searchIn, shortAddress } from '../model/Address';
import { browser } from '../model/Browser';
import { screen } from '../model/Screen';
import { Place, store } from '../model/Store';
import { copyText } from './PageView';
import { RoundButton, SiteSign } from './Parts';

@ComponentV2
export struct Editor {
  @Local text: string = '';
  @Event done: () => void = () => {
  };
  private touched: boolean = false;

  aboutToAppear(): void {
    const tab = browser.current;
    this.text = tab.start ? '' : (searchIn(tab.address) || tab.address);
  }

  @Computed
  get fits(): Place[] {
    return this.touched && this.text.trim() !== '' ? store.matching(this.text, 6) : store.favourites.slice(0, 6);
  }

  private go(text: string): void {
    if (text.trim() !== '') {
      this.done();
      browser.go(text);
    }
  }

  @Builder
  line(sign: Resource | undefined, address: string, title: string, below: string) {
    Row({ space: 12 }) {
      if (sign) {
        SymbolGlyph(sign).fontSize(20).fontColor([$r('app.color.accent')]).width(34)
      } else {
        SiteSign({ address: address, side: 34 })
      }
      Column({ space: 2 }) {
        Text(title).fontSize(16).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).fontColor($r('app.color.text'))
        if (below !== '') {
          Text(below).fontSize(12).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).fontColor($r('app.color.text_quiet'))
        }
      }.alignItems(HorizontalAlign.Start).layoutWeight(1)
    }.width('100%').height(56)
  }

  build() {
    Column({ space: 12 }) {
      Blank().layoutWeight(1).onClick(() => this.done())
      Column() {
        if (this.text.trim() !== '' && (this.touched || browser.current.start)) {
          Column() {
            this.line($r('sys.symbol.magnifyingglass'), '', this.text.trim(), `${ENGINES[store.settings.engine]?.name ?? 'Web'} search`)
          }.onClick(() => {
            this.done();
            browser.load((ENGINES[store.settings.engine] ?? ENGINES[0]).query + encodeURIComponent(this.text.trim()));
          })
        } else if (!browser.current.start) {
          Column() {
            this.line($r('sys.symbol.link'), '', 'Copy this address', shortAddress(browser.current.address))
          }.onClick(() => {
            copyText(browser.current.address, 'Address copied');
            this.done();
          })
        }
        ForEach(this.fits, (p: Place) => {
          Divider().color($r('app.color.line')).margin({ left: 46 })
          Column() {
            this.line(undefined, p.address, p.title, shortAddress(p.address))
          }.onClick(() => {
            this.done();
            browser.load(p.address);
          })
        }, (p: Place) => p.address + p.title)
      }
      .padding({ left: 16, right: 16, top: 6, bottom: 6 })
      .borderRadius(28)
      .attributeModifier(new Glass({ style: GlassStyle.THICK, tint: veil(screen.night, true), lively: false }))

      Row({ space: 8 }) {
        TextInput({ text: this.text, placeholder: 'Search or enter a website' })
          .layoutWeight(1)
          .height(52)
          .borderRadius(26)
          .padding({ left: 20, right: 12 })
          .fontSize(17)
          .fontColor($r('app.color.text'))
          .placeholderColor($r('app.color.text_quiet'))
          .caretColor($r('app.color.accent'))
          .backgroundColor(Color.Transparent)
          .type(InputType.URL)
          .enterKeyType(EnterKeyType.Go)
          .selectAll(true)
          .defaultFocus(true)
          .cancelButton({ style: CancelButtonStyle.INPUT })
          .attributeModifier(new Glass({ style: GlassStyle.REGULAR, lively: false }))
          .id('address')
          .onAppear(() => {
            setTimeout(() => this.getUIContext().getFocusController().requestFocus('address'), 60);
          })
          .onChange((v: string) => {
            if (v !== this.text) {
              this.touched = true;
              this.text = v;
            }
          })
          .onSubmit(() => this.go(this.text))
        RoundButton({ symbol: $r('sys.symbol.xmark'), name: 'Close', side: 52, press: () => this.done() })
      }
    }
    .width('100%')
    .height('100%')
    .constraintSize({ maxWidth: 640 })
    .padding({ left: 12, right: 12, top: screen.top, bottom: Math.max(screen.keyboard, screen.bottom) + 8 })
    .animation({ duration: 200, curve: Curve.EaseOut })
  }
}
