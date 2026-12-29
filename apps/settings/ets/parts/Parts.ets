import { GlassButton, GlassPanel, GlassSlider, GlassSwitch } from '../common/Glass'

/* The pieces every page of Settings is made of, on the glass that all of Harbor's apps share. */
const FADE: number = 24

export type Do = () => void
export type Change<T> = (v: T) => void

/* What shines through: soft light in three colours, drawn once. */
@Component
export struct Backdrop {
  build() {
    Stack() {
      Column().width('130%').aspectRatio(1).position({ x: '-55%', y: '-18%' })
        .radialGradient({ center: ['50%', '50%'], radius: '50%', colors: [[$r('app.color.blob_a'), 0], [$r('app.color.blob_a0'), 1]] })
      Column().width('120%').aspectRatio(1).position({ x: '35%', y: '22%' })
        .radialGradient({ center: ['50%', '50%'], radius: '50%', colors: [[$r('app.color.blob_b'), 0], [$r('app.color.blob_b0'), 1]] })
      Column().width('130%').aspectRatio(1).position({ x: '-45%', y: '58%' })
        .radialGradient({ center: ['50%', '50%'], radius: '50%', colors: [[$r('app.color.blob_c'), 0], [$r('app.color.blob_c0'), 1]] })
    }
    .width('100%').height('100%').clip(true)
    .linearGradient({ angle: 180, colors: [[$r('app.color.back_top'), 0], [$r('app.color.back_low'), 1]] })
    .hitTestBehavior(HitTestMode.None)
  }
}

/* Over the top of a page once it is scrolled, so that nothing runs into the clock: the background's colour, and the page's name small. */
@Component
export struct Veil {
  title: string = ''
  @Prop tall: number = 0
  low: number = 22               // how far the name stands above its end
  @Prop shown: boolean = false

  build() {
    Row() {
      Text(this.title).fontSize(17).fontWeight(FontWeight.Medium).fontColor($r('app.color.ink')).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis })
    }
    .width('100%').height(this.tall).alignItems(VerticalAlign.Bottom).justifyContent(FlexAlign.Center).padding({ left: 72, right: 72, bottom: this.low })
    .linearGradient({ angle: 180, colors: [[$r('app.color.back_top'), 0], [$r('app.color.back_top'), 0.78], [$r('app.color.back_top0'), 1]] })
    .opacity(this.shown ? 1 : 0).animation({ duration: 180 })
    .hitTestBehavior(HitTestMode.None)
  }
}

/* Over the foot of a page: what is longer than the screen fades out above the three buttons instead of running behind them. */
@Component
export struct Foot {
  @StorageProp('roomBottom') bottom: number = 48

  build() {
    Row().width('100%').height(this.bottom + FADE).hitTestBehavior(HitTestMode.None)
      .linearGradient({ angle: 180, colors: [[$r('app.color.back_low0'), 0], [$r('app.color.back_low'), FADE / (this.bottom + FADE)], [$r('app.color.back_low'), 1]] })
  }
}

/* One pane of glass with rows in it. */
@Component
export struct Pane {
  title: string = ''
  @Prop note: string = ''
  @BuilderParam content: () => void

  @Builder
  inside() {
    Column() {
      this.content()
    }.width('100%').padding({ top: 4, bottom: 4 }).backgroundColor($r('app.color.pane')).border({ width: 0.6, color: $r('app.color.rim'), radius: 28 }).clip(true)
  }

  build() {
    Column() {
      if (this.title) {
        Text(this.title).fontSize(14).fontWeight(FontWeight.Medium).fontColor($r('app.color.soft')).width('100%').padding({ left: 20, right: 20, bottom: 8 })
      }
      GlassPanel({ inset: 0, content: () => { this.inside() } })
      if (this.note) {
        Text(this.note).fontSize(13).lineHeight(18).fontColor($r('app.color.soft')).width('100%').padding({ left: 20, right: 20, top: 8 })
      }
    }
    .width('100%').margin({ bottom: 20 })
  }
}

@Component
export struct Rule {
  indent: number = 20

  build() {
    Divider().strokeWidth(0.6).color($r('app.color.line')).margin({ left: this.indent, right: 20 })
  }
}

@Component
export struct Mark {
  icon: Resource = $r('sys.symbol.gearshape_fill')
  @Prop tint: string = '#7B8494'

  build() {
    Stack() {
      SymbolGlyph(this.icon).fontSize(20).fontColor([Color.White])
    }
    .width(34).height(34).borderRadius(10).linearGradient({ angle: 160, colors: [['#59FFFFFF', 0], ['#00FFFFFF', 0.7]] }).backgroundColor(this.tint)
      .border({ width: 0.6, color: '#59FFFFFF' })
  }
}

@Component
export struct Row_ {
  icon?: Resource
  @Prop tint: string = ''
  picture: string = ''
  @Prop title: string = ''
  @Prop note: string = ''
  @Prop value: string = ''
  @Prop alarm: boolean = false
  @Prop picked: boolean = false
  arrow: boolean = true
  tap?: Do

  build() {
    Row() {
      if (this.icon) {
        Mark({ icon: this.icon, tint: this.tint }).margin({ right: 14 })
      } else if (this.picture) {
        Image(this.picture).width(38).height(38).borderRadius(10).margin({ right: 14 }).autoResize(true)
      }
      Column() {
        Text(this.title).fontSize(17).fontColor(this.alarm ? $r('app.color.alarm') : $r('app.color.ink')).maxLines(2).textOverflow({ overflow: TextOverflow.Ellipsis })
        if (this.note) {
          Text(this.note).fontSize(13).fontColor($r('app.color.soft')).margin({ top: 2 }).maxLines(3).textOverflow({ overflow: TextOverflow.Ellipsis })
        }
      }.alignItems(HorizontalAlign.Start).layoutWeight(1)
      if (this.value) {
        Text(this.value).fontSize(15).fontColor($r('app.color.soft')).margin({ left: 12 }).constraintSize({ maxWidth: '45%' }).textAlign(TextAlign.End)
          .copyOption(this.tap ? CopyOptions.None : CopyOptions.LocalDevice)
      }
      if (this.picked) {
        SymbolGlyph($r('sys.symbol.checkmark')).fontSize(20).fontColor([$r('app.color.accent')]).margin({ left: 8 })
      } else if (this.tap && this.arrow) {
        SymbolGlyph($r('sys.symbol.chevron_right')).fontSize(16).fontColor([$r('app.color.faint')]).margin({ left: 6 })
      }
    }
    .width('100%').constraintSize({ minHeight: 56 }).padding({ left: 16, right: 16, top: 9, bottom: 9 })
    .stateStyles({ normal: { .backgroundColor(Color.Transparent) }, pressed: { .backgroundColor($r('app.color.line')) } })
    .onClick(() => { this.tap?.() }).enabled(this.tap !== undefined || this.value.length > 0)
    .accessibilityGroup(true)
  }
}

@Component
export struct Switch_ {
  icon?: Resource
  tint: string = ''
  @Prop title: string = ''
  @Prop note: string = ''
  @Prop on: boolean = false
  change: Change<boolean> = () => {}

  build() {
    Row() {
      if (this.icon) {
        Mark({ icon: this.icon, tint: this.tint }).margin({ right: 14 })
      }
      Column() {
        Text(this.title).fontSize(17).fontColor($r('app.color.ink'))
        if (this.note) {
          Text(this.note).fontSize(13).fontColor($r('app.color.soft')).margin({ top: 2 })
        }
      }.alignItems(HorizontalAlign.Start).layoutWeight(1)
      GlassSwitch({ on: this.on, onTurn: (v: boolean) => this.change(v) }).margin({ left: 12 })
    }
    .width('100%').constraintSize({ minHeight: 56 }).padding({ left: 16, right: 16, top: 9, bottom: 9 })
  }
}

@Component
export struct Slide {
  low?: Resource
  high?: Resource
  title: string = ''
  at: number = 0
  least: number = 0
  most: number = 100
  step: number = 1
  live: boolean = true
  change: Change<number> = () => {}
  @State part: number = 0
  private told: number = -1

  aboutToAppear(): void {
    this.part = (this.at - this.least) / Math.max(this.most - this.least, 0.001)
    this.told = this.at
  }

  slid(part: number, done: boolean): void {
    const v = this.least + Math.round(part * (this.most - this.least) / this.step) * this.step
    if (done) {
      this.part = (v - this.least) / Math.max(this.most - this.least, 0.001)
    }
    if (v !== this.told && (this.live || done)) {
      this.told = v
      this.change(v)
    }
  }

  build() {
    Column() {
      if (this.title) {
        Text(this.title).fontSize(17).fontColor($r('app.color.ink')).width('100%').margin({ bottom: 2 })
      }
      Row() {
        if (this.low) {
          SymbolGlyph(this.low).fontSize(20).fontColor([$r('app.color.soft')])
        }
        GlassSlider({ value: this.part, h: 32, fill: '#D90A84FF', onSlide: (v: number, done: boolean) => this.slid(v, done) }).layoutWeight(1).margin({ left: 12, right: 12 })
          .backgroundColor($r('app.color.track')).borderRadius(16)
        if (this.high) {
          SymbolGlyph(this.high).fontSize(20).fontColor([$r('app.color.soft')])
        }
      }.width('100%')
    }.width('100%').padding({ left: 16, right: 16, top: 10, bottom: 8 })
  }
}

@Component
export struct Round {
  name: string = ''
  tap: Do = () => {}

  build() {
    Stack() {
      Circle({ width: 44, height: 44 }).fill($r('app.color.pane')).stroke($r('app.color.rim')).strokeWidth(0.6)
      GlassButton({ w: 44, h: 44, corner: 22, textSize: 22, symbol: $r('sys.symbol.chevron_left'), hint: this.name, onPress: () => this.tap() })
    }
  }
}

/* A page: light behind, a title that scrolls, room for the status bar and for the three buttons, behind which nothing ever lies. */
@Component
export struct Page {
  title: string = ''
  back: Do = () => {}           // the page is seen, again too after one above it closed
  @BuilderParam content: () => void
  @Consume('stack') stack: NavPathStack
  @StorageProp('roomTop') top: number = 40
  @StorageProp('roomBottom') bottom: number = 48
  @State under: boolean = false
  private scroller: Scroller = new Scroller()

  build() {
    NavDestination() {
      Stack({ alignContent: Alignment.TopStart }) {
        Backdrop()
        Scroll(this.scroller) {
          Column() {
            Text(this.title).fontSize(30).fontWeight(FontWeight.Bold).fontColor($r('app.color.ink')).width('100%').padding({ left: 8, bottom: 18 })
            this.content()
          }.width('100%').padding({ left: 16, right: 16, top: this.top + 64, bottom: this.bottom + 16 })
        }
        .width('100%').height('100%').align(Alignment.Top).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring, { alwaysEnabled: true })
        .onDidScroll(() => { this.under = this.scroller.currentOffset().yOffset > 30 })
        Veil({ title: this.title, tall: this.top + 76, low: 35, shown: this.under })
        Column() { Foot() }.width('100%').height('100%').justifyContent(FlexAlign.End).hitTestBehavior(HitTestMode.None)
        Round({ name: 'Back', tap: () => { this.stack.pop() } }).margin({ left: 16, top: this.top + 8 })
      }.width('100%').height('100%')
    }.hideTitleBar(true).onShown(() => this.back())
  }
}

export function bytes(n: number): string {
  const units = ['B', 'KB', 'MB', 'GB', 'TB']
  let u = 0
  while (n >= 1000 && u < 4) { n /= 1000; u++ }
  return `${n >= 100 || u < 2 ? Math.round(n) : n.toFixed(1)} ${units[u]}`
}
