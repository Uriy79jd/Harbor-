import { vibrator } from '@kit.SensorServiceKit';
import { pasteboard } from '@kit.BasicServicesKit';
import { Sum, Keys } from '../model/Keys';
import { Memory } from '../model/Memory';
import { GlassButton } from '../common/Glass';

const EDGE = 18, GAP = 11, BAR = 44;
const OPERATOR = '#A6FF8A1F';
const MAIN: string[][] = [['C', '()', '%', '÷'], ['7', '8', '9', '×'], ['4', '5', '6', '−'], ['1', '2', '3', '+'], ['±', '0', '.', '=']];
const MORE: string[][] = [['2nd', 'sin(', 'cos(', 'tan(', 'π'], ['√(', '²', '^', '⁻¹', 'e'], ['ln(', 'log(', '!', '(', ')']];
const SECOND: string[][] = [['2nd', 'sin⁻¹(', 'cos⁻¹(', 'tan⁻¹(', 'π'], ['∛(', '³', '^', '⁻¹', 'e'], ['ln(', 'log(', '!', '(', ')']];

function label(key: string): string {
  switch (key) {
    case '²': return 'x²';
    case '³': return 'x³';
    case '^': return 'xʸ';
    case '⁻¹': return '1/x';
    case '!': return 'x!';
    case '()': return '( )';
    default: return key.length > 1 && key.endsWith('(') ? key.substring(0, key.length - 1) : key;
  }
}

function spoken(key: string): string {
  switch (key) {
    case 'C': return 'Clear';
    case '()': return 'Brackets';
    case '÷': return 'Divided by';
    case '×': return 'Times';
    case '−': return 'Minus';
    case '+': return 'Plus';
    case '±': return 'Change sign';
    case '.': return 'Point';
    case '=': return 'Equals';
    case '^': return 'To the power of';
    default: return '';
  }
}

@Entry
@Component
struct Index {
  @State lower: string = '0';
  @State upper: string = '';               // the calculation above its result, or what it comes to so far
  @State error: string = '';
  @State more: boolean = false;
  @State second: boolean = false;
  @State degrees: boolean = true;
  @State list: boolean = false;
  @State history: Sum[] = [];
  @StorageProp('dark') dark: boolean = false;
  @StorageProp('roomTop') top: number = 44;
  @StorageProp('roomBottom') bottom: number = 48;
  @State wide: number = 0;
  @State high: number = 0;
  private keys: Keys = new Keys();
  private memory: Memory = new Memory();
  private scroller: Scroller = new Scroller();

  aboutToAppear(): void {
    const context = this.getUIContext().getHostContext();
    if (context) {
      this.memory.open(context);
    }
    this.keys.degrees = this.degrees = this.memory.degrees;
    this.history = this.memory.history;
  }

  private look(): void {
    const preview = this.keys.preview();
    this.lower = this.keys.lower();
    this.upper = this.keys.done !== undefined ? this.keys.upper() : preview === '' ? '' : `= ${preview}`;
    this.error = this.keys.error;
    setTimeout(() => this.scroller.scrollEdge(Edge.Bottom), 30);        // once the new text is laid out
  }

  private feel(): void {
    try {
      vibrator.startVibration({ type: 'preset', effectId: 'haptic.effect.soft', count: 1, intensity: 60 }, { usage: 'touch' }).catch(() => {});
    } catch (e) {
      // a device without a vibrator
    }
  }

  private hit(key: string): void {
    this.feel();
    if (key === '2nd') {
      this.second = !this.second;
      return;
    }
    if (key === 'C') {
      this.keys.clear();
    } else if (key === '=') {
      const made = this.keys.equals();
      if (made !== undefined) {
        this.memory.add(made);
        this.history = this.memory.history;
      }
    } else {
      this.keys.press(key);
    }
    this.look();
  }

  private angle(): void {
    this.feel();
    this.degrees = this.keys.degrees = this.memory.degrees = !this.degrees;
    this.memory.keep();
    this.look();
  }

  private copy(): void {
    pasteboard.getSystemPasteboard().setData(pasteboard.createData(pasteboard.MIMETYPE_TEXT_PLAIN, this.lower.replace(/,/g, ''))).then(() => {
      this.getUIContext().getPromptAction().showToast({ message: 'Copied' });
    }).catch(() => {});
  }

  /* On a dark ground, clear glass alone is hardly to be seen. */
  private veil(): string {
    return this.dark ? '#26FFFFFF' : '';
  }

  /* The keys get what they need to be round, less where the screen is low; what is left is the display's. */
  private each(columns: number): number {
    return (this.wide - 2 * EDGE - (columns - 1) * GAP) / columns;
  }

  private row(): number {
    const room = this.high - BAR - 3 * GAP - (this.more ? 3 * (38 + 8) + GAP + 110 : 150);
    return Math.max(34, Math.min(this.each(4), (room - 4 * GAP) / 5));
  }

  private big(): number {
    const n = this.lower.length;
    const most = this.more ? 48 : 68;
    return n <= 8 ? most : n <= 12 ? Math.min(most, 52) : n <= 18 ? 38 : 28;
  }

  /* Color for the glass to bend; gradients rather than a blur, which would be worked out again with every key pressed. */
  @Builder
  backdrop() {
    Stack() {
      Column().width('100%').height('100%').radialGradient({ center: ['15%', '5%'], radius: '75%', colors: [[$r('app.color.blob_c'), 0], [$r('app.color.blob_c0'), 1]] })
      Column().width('100%').height('100%').radialGradient({ center: ['0%', '80%'], radius: '85%', colors: [[$r('app.color.blob_b'), 0], [$r('app.color.blob_b0'), 1]] })
      Column().width('100%').height('100%').radialGradient({ center: ['100%', '65%'], radius: '80%', colors: [[$r('app.color.blob_a'), 0], [$r('app.color.blob_a0'), 1]] })
    }
    .width('100%').height('100%').backgroundColor($r('app.color.back'))
    .hitTestBehavior(HitTestMode.None)
  }

  @Builder
  display() {
    Column() {
      Scroll(this.scroller) {
        Text(this.lower).id('lower').fontSize(this.big()).fontWeight(FontWeight.Regular).fontColor($r('app.color.text'))
          .textAlign(TextAlign.End).wordBreak(WordBreak.BREAK_ALL).width('100%')
          .gesture(LongPressGesture().onAction(() => this.copy()))
      }
      .constraintSize({ maxHeight: '75%' }).scrollBar(BarState.Off).align(Alignment.BottomEnd)

      Text(this.error !== '' ? this.error : this.upper).id('upper').fontSize(22).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis })
        .fontColor(this.error !== '' ? $r('app.color.wrong') : $r('app.color.faint')).height(32).textAlign(TextAlign.End).width('100%')
    }
    .width('100%').layoutWeight(1).justifyContent(FlexAlign.End).padding({ left: EDGE + 8, right: EDGE + 8, bottom: 6 })
  }

  @Builder
  bar() {
    Row({ space: GAP }) {
      GlassButton({ symbol: $r('sys.symbol.arrow_counterclockwise_clock'), hint: 'History', w: 56, h: BAR, corner: BAR / 2, textSize: 22, ink: $r('app.color.text'), tint: this.veil(), onPress: () => {
        this.feel();
        this.list = true;
      } })
      GlassButton({ label: 'ƒ(x)', hint: 'Scientific', w: 64, h: BAR, corner: BAR / 2, textSize: 18, ink: $r('app.color.text'), tint: this.more ? '' : this.veil(),
        selected: this.more, onPress: () => {
        this.feel();
        this.getUIContext().animateTo({ duration: 260, curve: Curve.EaseOut }, () => {
          this.more = !this.more;
        });
      } })
      if (this.more) {
        GlassButton({ label: this.degrees ? 'Deg' : 'Rad', hint: this.degrees ? 'Degrees' : 'Radians', w: 64, h: BAR, corner: BAR / 2,
          textSize: 17, ink: $r('app.color.text'), tint: this.veil(), onPress: () => this.angle() })
      }
      Blank()
      GlassButton({ symbol: $r('sys.symbol.delete_left'), hint: 'Delete', w: 64, h: BAR, corner: BAR / 2, textSize: 24, ink: $r('app.color.text'), tint: this.veil(), quick: true, onPress: () => {
        this.feel();
        this.keys.back();
        this.look();
      }, onHold: () => this.hit('C') })
    }
    .width('100%').padding({ left: EDGE, right: EDGE })
  }

  @Builder
  past() {
    Column() {
      Row() {
        Text('History').fontSize(22).fontWeight(FontWeight.Bold).fontColor($r('app.color.text'))
        Blank()
        if (this.history.length > 0) {
          GlassButton({ symbol: $r('sys.symbol.trash'), hint: 'Clear history', w: BAR, h: BAR, corner: BAR / 2, textSize: 20, ink: $r('app.color.text'), tint: this.veil(), onPress: () => {
            this.feel();
            this.memory.clear();
            this.history = [];
          } })
        }
      }
      .width('100%').height(BAR + 16).padding({ left: 24, right: 24 })

      if (this.history.length === 0) {
        Text('Nothing calculated yet').fontSize(17).fontColor($r('app.color.faint')).margin({ top: 48 })
      } else {
        List() {
          ForEach(this.history, (entry: Sum) => {
            ListItem() {
              Column({ space: 4 }) {
                Text(entry.text).fontSize(16).fontColor($r('app.color.faint')).maxLines(2).textOverflow({ overflow: TextOverflow.Ellipsis })
                Text(entry.result).fontSize(24).fontColor($r('app.color.text')).maxLines(1)
              }
              .width('100%').alignItems(HorizontalAlign.End).padding({ top: 10, bottom: 10, left: 24, right: 24 })
            }
            .onClick(() => {
              this.keys.use(entry);
              this.look();
              this.list = false;
            })
          }, (entry: Sum, i: number) => `${this.history.length - i} ${entry.text}`)
        }
        .width('100%').layoutWeight(1).contentEndOffset(this.bottom).divider({ strokeWidth: 0.5, color: $r('app.color.glass'), startMargin: 24, endMargin: 24 })
      }
    }
    .width('100%').height('100%')
  }

  build() {
    Stack() {
      this.backdrop()
      Column() {
        Column({ space: GAP }) {
          this.display()
          this.bar()
          if (this.more) {
            Column({ space: 8 }) {
              ForEach(this.second ? SECOND : MORE, (row: string[]) => {
                Row({ space: GAP }) {
                  ForEach(row, (key: string) => {
                    GlassButton({ label: label(key), hint: spoken(key), w: this.each(5), h: 38, corner: 19, textSize: 17, ink: $r('app.color.text'),
                      tint: key === '2nd' && this.second ? '' : this.veil(), selected: key === '2nd' && this.second, quick: true, onPress: () => this.hit(key) })
                  }, (key: string) => key)
                }
              }, (row: string[]) => row.join(' '))
            }.transition(TransitionEffect.OPACITY)
          }
          Column({ space: GAP }) {
            ForEach(MAIN, (row: string[], n: number) => {
              Row({ space: GAP }) {
                ForEach(row, (key: string, at: number) => {
                  GlassButton({ label: label(key), hint: spoken(key), w: this.each(4), h: this.row(), corner: this.row() / 2, textSize: this.more ? 24 : 30,
                    ink: at === 3 ? Color.White : $r('app.color.text'), tint: at === 3 ? OPERATOR : this.veil(), quick: true, onPress: () => this.hit(key) })
                }, (key: string) => key)
              }
            }, (row: string[]) => row.join(' '))
          }
        }
        .width('100%').layoutWeight(1).padding({ bottom: GAP })
        .onSizeChange((_: SizeOptions, now: SizeOptions) => {
          this.wide = now.width as number;
          this.high = now.height as number;
        })
      }
      .width('100%').height('100%').padding({ top: this.top, bottom: this.bottom })
    }
    .width('100%').height('100%')
    .bindSheet($$this.list, this.past(), { height: SheetSize.MEDIUM, detents: [SheetSize.MEDIUM, SheetSize.LARGE], dragBar: true, showClose: false,
      blurStyle: BlurStyle.COMPONENT_THICK, backgroundColor: Color.Transparent })
  }
}
