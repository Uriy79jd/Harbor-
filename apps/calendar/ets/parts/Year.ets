// Twelve small months, to get far quickly.
import { dateNumber, gridStart, rowsOf, shortMonthName, today, monthOf } from '../model/Days';

@Component
struct SmallMonth {
  @Prop month: number;
  @Prop chosen: number;
  private pen: CanvasRenderingContext2D = new CanvasRenderingContext2D(new RenderingContextSettings(true));

  draw(): void {
    const w = this.pen.width / 7, h = 14, first = gridStart(this.month), now = today();
    const ink = this.getUIContext().getHostContext()!.resourceManager.getColorByNameSync('text') & 0xFFFFFF;
    this.pen.clearRect(0, 0, this.pen.width, this.pen.height);
    this.pen.font = '10vp sans-serif';
    this.pen.textAlign = 'center';
    this.pen.textBaseline = 'middle';
    for (let n = 0; n < rowsOf(this.month) * 7; n++) {
      if (monthOf(first + n) !== this.month) {
        continue;
      }
      const x = (n % 7 + 0.5) * w, y = (Math.floor(n / 7) + 0.5) * h;
      if (first + n === now) {
        this.pen.fillStyle = '#0A84FF';
        this.pen.beginPath();
        this.pen.arc(x, y, 7, 0, 2 * Math.PI);
        this.pen.fill();
      }
      this.pen.fillStyle = first + n === now ? '#FFFFFF' : '#' + ink.toString(16).padStart(6, '0');
      this.pen.fillText(`${dateNumber(first + n)}`, x, y);
    }
  }

  build() {
    Column({ space: 4 }) {
      Text(shortMonthName(this.month)).fontSize(16).fontWeight(FontWeight.Bold).width('100%').padding({ left: 4 })
        .fontColor(this.month === this.chosen ? $r('app.color.accent') : $r('app.color.text'))
      Canvas(this.pen).width('100%').height(84).onReady(() => this.draw())
    }
  }
}

@Component
export struct Year {
  @State year: number = 2026;
  @Prop chosen: number;
  onChoose: (month: number) => void = () => {};

  @Builder
  Turn(symbol: Resource, by: number, what: string) {
    Button({ type: ButtonType.Circle }) {
      SymbolGlyph(symbol).fontSize(20).fontColor([$r('app.color.text')])
    }.width(44).height(44).backgroundColor($r('app.color.field')).accessibilityText(what).onClick(() => {
      this.year = Math.min(2169, Math.max(1970, this.year + by));
    })
  }

  build() {
    Column({ space: 14 }) {
      Row() {
        this.Turn($r('sys.symbol.chevron_left'), -1, 'Previous year')
        Text(`${this.year}`).layoutWeight(1).textAlign(TextAlign.Center).fontSize(24).fontWeight(FontWeight.Bold).fontColor($r('app.color.text'))
        this.Turn($r('sys.symbol.chevron_right'), 1, 'Next year')
      }.width('100%')
      ForEach([0, 3, 6, 9].map((n: number) => (this.year - 1970) * 12 + n), (m: number) => {
        Row({ space: 16 }) {
          ForEach([m, m + 1, m + 2], (one: number) => {
            Column() {
              SmallMonth({ month: one, chosen: this.chosen })
            }.layoutWeight(1).onClick(() => this.onChoose(one))
          }, (one: number) => `${one}`)
        }.width('100%').alignItems(VerticalAlign.Top)
      }, (m: number) => `${m}`)
    }.width('100%').padding({ left: 18, right: 18, top: 18, bottom: 38 })          // clear of the three buttons, which are higher than the line the sheet knows
  }
}
