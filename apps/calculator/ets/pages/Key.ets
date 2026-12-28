/* One key: a piece of glass with a sign on it. It counts when the finger comes down, so fast typing loses nothing; held, ⌫ goes on by itself. */
import { uiMaterial } from '@kit.ArkUI';

const CLEAR = new uiMaterial.ImmersiveMaterial({ style: uiMaterial.ImmersiveStyle.ULTRA_THIN, interactive: true, applyShadow: false, lightEffect: { color: '#99FFFFFF' } });

@Component
export struct Key {
  @Prop label: string = '';
  @Prop on: boolean = false;
  @Prop wide: number = 0;
  @Prop high: number = 0;
  @Prop letters: number = 28;
  strong: boolean = false;                 // an operator
  symbol: Resource | undefined = undefined;
  spoken: string = '';
  repeats: boolean = false;
  press: () => void = () => {};
  private timer: number = -1;

  aboutToDisappear(): void {
    this.release();
  }

  private release(): void {
    clearTimeout(this.timer);
    this.timer = -1;
  }

  private again(after: number): void {
    this.timer = setTimeout(() => {
      this.press();
      this.again(70);
    }, after);
  }

  build() {
    Stack() {
      if (this.symbol !== undefined) {
        SymbolGlyph(this.symbol).fontSize(this.letters).fontColor([$r('app.color.text')])
      } else {
        Text(this.label).fontSize(this.letters).fontWeight(FontWeight.Medium).maxLines(1)
          .fontColor(this.strong ? Color.White : $r('app.color.text'))
      }
    }
    .width(this.wide).height(this.high).borderRadius(Math.min(this.wide, this.high) / 2)
    .backgroundColor(this.strong ? $r('app.color.operator') : this.on ? $r('app.color.on') : $r('app.color.glass'))
    .systemMaterial(CLEAR)
    .accessibilityText(this.spoken !== '' ? this.spoken : this.label).accessibilityRole(AccessibilityRoleType.BUTTON)
    .accessibilityGroup(true)
    .onTouch((event: TouchEvent) => {
      if (event.type === TouchType.Down) {
        this.press();
        if (this.repeats) {
          this.release();
          this.again(450);
        }
      } else if (event.type === TouchType.Up || event.type === TouchType.Cancel) {
        this.release();
      }
    })
  }
}
