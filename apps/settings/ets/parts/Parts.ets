import uiMaterial from '@ohos.arkui.uiMaterial'

/* The pieces every page of Settings is made of. The glass is OpenHarmony's own material: it takes its colour from what lies behind it. */
const GLASS: uiMaterial.ImmersiveMaterial = new uiMaterial.ImmersiveMaterial({ style: uiMaterial.ImmersiveStyle.THIN, applyShadow: false })
const LIVELY: uiMaterial.ImmersiveMaterial = new uiMaterial.ImmersiveMaterial({ style: uiMaterial.ImmersiveStyle.THIN, applyShadow: false, interactive: true, lightEffect: {} })
export const REAL: boolean = uiMaterial.isImmersiveMaterialSupported()

export type Do = () => void
export type Change<T> = (v: T) => void

/* What shines through: soft light in three colours, drawn once. */
@Component
export struct Backdrop {
  build() {
    Stack() {
      Column().width('130%').aspectRatio(1).position({ x: '-55%', y: '-18%' })
        .radialGradient({ center: ['50%', '50%'], radius: '50%', colors: [[$r('app.color.blob_a'), 0], [Color.Transparent, 1]] })
      Column().width('120%').aspectRatio(1).position({ x: '35%', y: '22%' })
        .radialGradient({ center: ['50%', '50%'], radius: '50%', colors: [[$r('app.color.blob_b'), 0], [Color.Transparent, 1]] })
      Column().width('130%').aspectRatio(1).position({ x: '-45%', y: '58%' })
        .radialGradient({ center: ['50%', '50%'], radius: '50%', colors: [[$r('app.color.blob_c'), 0], [Color.Transparent, 1]] })
    }
    .width('100%').height('100%').clip(true)
    .linearGradient({ angle: 180, colors: [[$r('app.color.back_top'), 0], [$r('app.color.back_low'), 1]] })
    .hitTestBehavior(HitTestMode.None)
  }
}

/* One pane of glass with rows in it. */
@Component
export struct Pane {
  title: string = ''
  @Prop note: string = ''
  @BuilderParam content: () => void

  build() {
    Column() {
      if (this.title) {
        Text(this.title).fontSize(14).fontWeight(FontWeight.Medium).fontColor($r('app.color.soft')).width('100%').padding({ left: 20, right: 20, bottom: 8 })
      }
      Column() {
        this.content()
      }
      .width('100%').padding({ top: 4, bottom: 4 }).borderRadius(28).clip(true)
      .backgroundColor(REAL ? Color.Transparent : $r('app.color.glass')).border({ width: REAL ? 0 : 0.8, color: $r('app.color.rim') })
      .systemMaterial(REAL ? GLASS : undefined)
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
  tint: string = '#7B8494'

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
  tint: string = ''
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
        Text(this.value).fontSize(15).fontColor($r('app.color.soft')).margin({ left: 12 }).constraintSize({ maxWidth: '50%' }).textAlign(TextAlign.End)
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
      Toggle({ type: ToggleType.Switch, isOn: this.on }).selectedColor($r('app.color.accent')).width(52).height(30).margin({ left: 12 })
        .onChange((v: boolean) => { if (v !== this.on) { this.on = v; this.change(v) } })
    }
    .width('100%').constraintSize({ minHeight: 56 }).padding({ left: 16, right: 16, top: 9, bottom: 9 })
  }
}

@Component
export struct Slide {
  low?: Resource
  high?: Resource
  title: string = ''
  @Prop at: number = 0
  least: number = 0
  most: number = 100
  step: number = 1
  live: boolean = true
  change: Change<number> = () => {}

  build() {
    Column() {
      if (this.title) {
        Text(this.title).fontSize(17).fontColor($r('app.color.ink')).width('100%').margin({ bottom: 2 })
      }
      Row() {
        if (this.low) {
          SymbolGlyph(this.low).fontSize(20).fontColor([$r('app.color.soft')])
        }
        Slider({ value: this.at, min: this.least, max: this.most, step: this.step, style: SliderStyle.InSet })
          .trackThickness(28).selectedColor($r('app.color.accent')).trackColor($r('app.color.line')).blockColor(Color.White).layoutWeight(1)
          .onChange((v: number, mode: SliderChangeMode) => {
            const end = mode === SliderChangeMode.End || mode === SliderChangeMode.Click
            if (v !== this.at || end) { this.at = v; if (this.live || end) { this.change(v) } }
          })
        if (this.high) {
          SymbolGlyph(this.high).fontSize(20).fontColor([$r('app.color.soft')])
        }
      }.width('100%')
    }.width('100%').padding({ left: 16, right: 16, top: 10, bottom: 8 })
  }
}

/* A round glass button that gives under the finger. */
@Component
export struct Round {
  icon: Resource = $r('sys.symbol.chevron_left')
  name: string = ''
  tap: Do = () => {}

  build() {
    Stack() {
      SymbolGlyph(this.icon).fontSize(22).fontColor([$r('app.color.ink')])
    }
    .width(44).height(44).borderRadius(22).backgroundColor(REAL ? Color.Transparent : $r('app.color.glass')).border({ width: REAL ? 0 : 0.8, color: $r('app.color.rim') })
    .systemMaterial(REAL ? LIVELY : undefined).onClick(() => this.tap()).accessibilityText(this.name)
  }
}

/* A page: light behind, a title that scrolls, room for the status bar and for the three buttons, behind which nothing ever lies. */
@Component
export struct Page {
  title: string = ''
  @BuilderParam content: () => void
  @Consume('stack') stack: NavPathStack
  @StorageProp('top') top: number = 40
  @StorageProp('bottom') bottom: number = 48

  build() {
    NavDestination() {
      Stack({ alignContent: Alignment.TopStart }) {
        Backdrop()
        Scroll() {
          Column() {
            Text(this.title).fontSize(30).fontWeight(FontWeight.Bold).fontColor($r('app.color.ink')).width('100%').padding({ left: 8, bottom: 18 })
            this.content()
          }.width('100%').padding({ left: 16, right: 16, top: this.top + 64, bottom: 12 })
        }
        .width('100%').height('100%').align(Alignment.Top).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring, { alwaysEnabled: true })
        .margin({ bottom: this.bottom })
        Round({ name: 'Back', tap: () => { this.stack.pop() } }).margin({ left: 16, top: this.top + 8 })
      }.width('100%').height('100%')
    }.hideTitleBar(true)
  }
}

export function bytes(n: number): string {
  const units = ['B', 'KB', 'MB', 'GB', 'TB']
  let u = 0
  while (n >= 1000 && u < 4) { n /= 1000; u++ }
  return `${n >= 100 || u < 2 ? Math.round(n) : n.toFixed(1)} ${units[u]}`
}
