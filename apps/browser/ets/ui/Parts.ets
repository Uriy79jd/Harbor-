// Small parts that the browser's surfaces are made of.
import { screen } from '../model/Screen';
import { Glass, GlassStyle, veil } from './Look';
import { siteOf } from '../model/Address';
import { asker, Question } from '../model/Ask';

/** A round glass button with a symbol. */
@ComponentV2
export struct RoundButton {
  @Param @Require symbol: Resource;
  @Param name: string = '';
  @Param side: number = 48;
  @Param glyph: number = 22;
  @Param usable: boolean = true;
  @Param badge: string = '';
  @Param light: boolean = false;    // on dark ground
  @Param over: boolean = false;     // over a page, not a calm ground
  @Event press: () => void = () => {
  };

  build() {
    Stack() {
      if (this.badge === '') {
        SymbolGlyph(this.symbol).fontSize(this.glyph).fontColor([this.light ? Color.White : $r('app.color.text')])
      } else {
        Text(this.badge)
          .fontSize(this.badge.length > 2 ? 10 : 12)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.light ? Color.White : $r('app.color.text'))
          .textAlign(TextAlign.Center)
          .width(23)
          .height(23)
          .borderRadius(7)
          .borderWidth(1.8)
          .borderColor(this.light ? Color.White : $r('app.color.text'))
      }
    }
    .width(this.side)
    .height(this.side)
    .borderRadius(this.side / 2)
    .opacity(this.usable ? 1 : 0.4)
    .attributeModifier(new Glass({ style: GlassStyle.THIN, tint: this.over ? veil(this.light || screen.night) : '' }))
    .accessibilityText(this.name)
    .accessibilityRole(AccessibilityRoleType.BUTTON)
    .onClick(() => {
      if (this.usable) {
        this.press();
      }
    })
  }
}

/** Two or three words, of which one is chosen. */
@ComponentV2
export struct Choice {
  @Param @Require words: string[];
  @Param @Require chosen: number;
  @Param light: boolean = false;
  @Event choose: (index: number) => void = () => {
  };

  build() {
    Row() {
      ForEach(this.words, (word: string, i: number) => {
        Text(word)
          .fontSize(14)
          .fontWeight(i === this.chosen ? FontWeight.Medium : FontWeight.Regular)
          .fontColor(this.light ? Color.White : $r('app.color.text'))
          .textAlign(TextAlign.Center)
          .layoutWeight(1)
          .height(36)
          .borderRadius(18)
          .backgroundColor(i === this.chosen ? (this.light ? '#40FFFFFF' : $r('app.color.card')) : Color.Transparent)
          .animation({ curve: Curve.Friction, duration: 220 })
          .onClick(() => this.choose(i))
      }, (word: string) => word)
    }
    .padding(4)
    .height(44)
    .borderRadius(22)
    .attributeModifier(new Glass({ style: GlassStyle.THIN }))
  }
}

/** A site's sign: its own icon if there is one, otherwise its first letter on a color that is always the same for it. */
@ComponentV2
export struct SiteSign {
  @Param @Require address: string;
  @Param side: number = 36;

  private shades: string[] = ['#0A59F7', '#E0483E', '#0F9D6C', '#8A4FE0', '#E07C1F', '#1590B8', '#C23D83', '#5B6B82'];

  private shade(): string {
    const site = siteOf(this.address);
    let sum = 0;
    for (let i = 0; i < site.length; i++) {
      sum = (sum * 31 + site.charCodeAt(i)) % 9973;
    }
    return this.shades[sum % this.shades.length];
  }

  build() {
    Text((siteOf(this.address).replace(/^m\./, '')[0] ?? '?').toUpperCase())
      .fontSize(this.side * 0.46)
      .fontWeight(FontWeight.Bold)
      .fontColor(Color.White)
      .textAlign(TextAlign.Center)
      .width(this.side)
      .height(this.side)
      .borderRadius(this.side * 0.28)
      .linearGradient({ angle: 160, colors: [[Color.White, -1.4], [this.shade(), 0.75]] })
  }
}

/** The question that is open, over everything. */
@ComponentV2
export struct QuestionCard {
  @Param @Require question: Question;
  @Local first: string = '';
  @Local second: string = '';

  aboutToAppear(): void {
    this.first = this.question.first ?? '';
    this.second = this.question.second ?? '';
  }

  build() {
    Stack() {
      Column({ space: 12 }) {
        Text(this.question.title).fontSize(18).fontWeight(FontWeight.Bold).fontColor($r('app.color.text')).textAlign(TextAlign.Center)
        if (this.question.text !== '') {
          Scroll() {
            Text(this.question.text).fontSize(15).fontColor($r('app.color.text')).textAlign(TextAlign.Center).copyOption(CopyOptions.LocalDevice)
          }.constraintSize({ maxHeight: 240 })
        }
        if (this.question.first !== undefined) {
          TextInput({ text: this.first, placeholder: this.question.firstHint })
            .onChange((v: string) => {
              this.first = v;
            }).height(44).borderRadius(14).backgroundColor($r('app.color.card'))
        }
        if (this.question.second !== undefined) {
          TextInput({ text: this.second, placeholder: this.question.secondHint }).type(InputType.Password)
            .onChange((v: string) => {
              this.second = v;
            }).height(44).borderRadius(14).backgroundColor($r('app.color.card'))
        }
        Row({ space: 10 }) {
          if (this.question.no !== '') {
            Button(this.question.no).layoutWeight(1).height(44).fontColor($r('app.color.text')).backgroundColor($r('app.color.card'))
              .onClick(() => asker.answer(false))
          }
          Button(this.question.yes).layoutWeight(1).height(44).fontColor(Color.White)
            .backgroundColor(this.question.serious ? $r('app.color.warning') : $r('app.color.accent'))
            .onClick(() => asker.answer(true, this.first, this.second))
        }.margin({ top: 4 })
      }
      .padding(20)
      .width('84%')
      .constraintSize({ maxWidth: 380 })
      .borderRadius(28)
      .attributeModifier(new Glass({ style: GlassStyle.THICK, tint: veil(screen.night, true), lively: false }))
    }
    .width('100%')
    .height('100%')
    .backgroundColor('#33000000')
    .onClick(() => {
    })
  }
}
