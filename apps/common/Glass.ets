/* The glass that all of Harbor's apps share. Where the system has its own glass (uiMaterial.ImmersiveMaterial), that is used: it bends under
 * the finger and lights up by itself. Elsewhere this file draws a rim, a glow and a stretch of its own, and only while a finger is down.
 *   GlassPanel    a sheet or card              GlassButton   round, pill or wide; words or a slot; can be tinted or selected
 *   GlassBar      a floating row of buttons    GlassChoices  a pill of choices with a highlight that slides
 *   GlassSwitch, GlassSlider, GlassRow         for settings */
import uiMaterial from '@ohos.arkui.uiMaterial';
import curves from '@ohos.curves';

function supported(): boolean {
  try {
    return uiMaterial.isImmersiveMaterialSupported();
  } catch (e) {
    return false;
  }
}

/** Whether the system draws the glass. */
export const SYSTEM_GLASS: boolean = supported();

export enum GlassKind { THIN, REGULAR, THICK }

const made: Map<string, uiMaterial.ImmersiveMaterial> = new Map();

/** One material for all that look alike: a calculator has forty buttons. */
export function glass(kind: GlassKind = GlassKind.REGULAR, tint: string = '', touch: boolean = true): uiMaterial.ImmersiveMaterial | undefined {
  if (!SYSTEM_GLASS) {
    return undefined;
  }
  const key: string = `${kind} ${tint} ${touch}`;
  let m: uiMaterial.ImmersiveMaterial | undefined = made.get(key);
  if (!m) {
    const styles: uiMaterial.ImmersiveStyle[] = [uiMaterial.ImmersiveStyle.ULTRA_THIN, uiMaterial.ImmersiveStyle.REGULAR, uiMaterial.ImmersiveStyle.THICK];
    const options: uiMaterial.ImmersiveOptions = { style: styles[kind], applyShadow: true, interactive: touch };
    if (tint) {
      options.materialColor = tint;
    }
    if (touch) {
      options.lightEffect = { color: '#FFFFFFFF' };
    }
    m = new uiMaterial.ImmersiveMaterial(options);
    made.set(key, m);
  }
  return m;
}

/** What stands in for it: blur what is behind, keep its colours strong, lift it a little. */
export function standIn(kind: GlassKind = GlassKind.REGULAR): BackgroundEffectOptions | undefined {
  if (SYSTEM_GLASS) {
    return undefined;
  }
  const radius: number[] = [12, 24, 40];
  const veil: string[] = ['#1FFFFFFF', '#38FFFFFF', '#66FFFFFF'];
  return { radius: radius[kind], saturation: 1.6, brightness: 1.05, color: veil[kind] };
}

const SHADE: ShadowOptions = { radius: 18, color: '#24000000', offsetY: 6 };
const GLOW: number = 150;
const SPRING: ICurve = curves.springMotion(0.38, 0.62);
const FOLLOW: ICurve = curves.responsiveSpringMotion(0.16, 0.8);

@Builder
function nothing() {
}

/** What everything here is made of. The size is the content's, or w and h. */
@Component
export struct GlassSurface {
  @Prop w: Length | undefined = undefined;
  @Prop h: Length | undefined = undefined;
  @Prop corner: number = 24;
  @Prop kind: GlassKind = GlassKind.REGULAR;
  @Prop tint: string = '';
  @Prop inset: number = 0;
  touch: boolean = true;
  side: Alignment = Alignment.Center;
  @BuilderParam content: () => void = nothing;
  @StorageProp('glassVeil') veil: ResourceColor = Color.Transparent;     // an app whose ground is dark sets it, or the glass can hardly be seen there
  @State private down: boolean = false;
  @State private atX: number = 0;
  @State private atY: number = 0;
  @State private sx: number = 1;
  @State private sy: number = 1;
  @State private mx: number = 0;
  @State private my: number = 0;
  private wide: number = 1;
  private tall: number = 1;
  private fromX: number = 0;
  private fromY: number = 0;

  private feel(e: TouchEvent): void {
    if (e.touches.length === 0) {
      return;
    }
    const t: TouchObject = e.touches[0];
    if (e.type === TouchType.Down) {
      this.fromX = t.windowX;
      this.fromY = t.windowY;
      this.atX = t.x;
      this.atY = t.y;
      this.down = true;
      const grow: number = 1 + Math.min(0.08, 5 / Math.max(this.wide, this.tall));
      this.getUIContext().animateTo({ curve: SPRING }, () => {
        this.sx = grow;
        this.sy = grow;
      });
    } else if (e.type === TouchType.Move) {
      const dx: number = t.windowX - this.fromX;
      const dy: number = t.windowY - this.fromY;
      this.atX = Math.max(0, Math.min(this.wide, t.x));
      this.atY = Math.max(0, Math.min(this.tall, t.y));
      // pulled like a drop: longer the way of the finger, thinner across, and less and less the further it goes
      const px: number = 14 * Math.tanh(Math.abs(dx) / 90);
      const py: number = 14 * Math.tanh(Math.abs(dy) / 90);
      this.getUIContext().animateTo({ curve: FOLLOW }, () => {
        this.sx = Math.max(0.9, 1 + (px - py * 0.45) / Math.max(60, this.wide));
        this.sy = Math.max(0.9, 1 + (py - px * 0.45) / Math.max(60, this.tall));
        this.mx = Math.sign(dx) * px * 0.5;
        this.my = Math.sign(dy) * py * 0.5;
      });
    } else {
      this.getUIContext().animateTo({ curve: SPRING }, () => {
        this.sx = 1;
        this.sy = 1;
        this.mx = 0;
        this.my = 0;
        this.down = false;
      });
    }
  }

  build() {
    Stack({ alignContent: this.side }) {
      if (!SYSTEM_GLASS && this.down) {
        Circle({ width: GLOW, height: GLOW })
          .fill(Color.Transparent)
          .radialGradient({ center: [GLOW / 2, GLOW / 2], radius: GLOW / 2, colors: [['#8CFFFFFF', 0], ['#33FFFFFF', 0.45], ['#00FFFFFF', 1]] })
          .position({ x: this.atX - GLOW / 2, y: this.atY - GLOW / 2 })
          .hitTestBehavior(HitTestMode.None)
          .transition(TransitionEffect.OPACITY.animation({ duration: 260 }))
      }
      this.content()
    }
    .width(this.w)
    .height(this.h)
    .padding(this.inset)
    .borderRadius(this.corner)
    .clip(!SYSTEM_GLASS)
    .systemMaterial(glass(this.kind, this.tint, this.touch))
    .backgroundEffect(standIn(this.kind))
    .backgroundColor(!this.tint ? this.veil : SYSTEM_GLASS ? Color.Transparent : this.tint)
    .border({ width: SYSTEM_GLASS ? 0 : 0.8, radius: this.corner, color: '#4DFFFFFF' })     // undefined here would make the corners square again
    .shadow(SYSTEM_GLASS ? undefined : SHADE)
    .scale({ x: this.sx, y: this.sy })
    .translate({ x: this.mx, y: this.my })
    .onSizeChange((_: SizeOptions, now: SizeOptions) => {
      this.wide = Number(now.width);
      this.tall = Number(now.height);
    })
    .onTouch(SYSTEM_GLASS || !this.touch ? undefined : (e: TouchEvent) => this.feel(e))
  }
}

/** A sheet or a card. It lies still unless touch is set. */
@Component
export struct GlassPanel {
  @Prop w: Length | undefined = '100%';
  @Prop h: Length | undefined = undefined;
  @Prop corner: number = 28;
  @Prop kind: GlassKind = GlassKind.REGULAR;
  @Prop tint: string = '';
  @Prop inset: number = 16;
  touch: boolean = false;
  side: Alignment = Alignment.TopStart;
  @BuilderParam content: () => void = nothing;

  build() {
    GlassSurface({ w: this.w, h: this.h, corner: this.corner, kind: this.kind, tint: this.tint, inset: this.inset, touch: this.touch,
      side: this.side, content: this.content })
  }
}

/** Round if w and h are alike, else a pill; w: 'auto' is as wide as what is in it. Put words in label, a symbol in symbol ($r('sys.symbol.plus')), or anything in content.
 * onPress comes when the finger lifts, or as it touches down if quick is set, for keys that are typed on. */
@Component
export struct GlassButton {
  @Prop w: Length | undefined = 48;
  @Prop h: Length | undefined = 48;
  @Prop corner: number = 24;
  @Prop label: string = '';
  @Prop symbol: Resource | undefined = undefined;
  @Prop textSize: number = 20;
  @Prop tint: string = '';
  @Prop ink: ResourceColor = $r('sys.color.font_primary');
  @Prop selected: boolean = false;
  @Prop dim: boolean = false;
  @Prop hint: string = '';
  quick: boolean = false;
  onPress: () => void = () => {};
  onHold?: () => void;
  @BuilderParam content: () => void = nothing;
  private held: boolean = false;

  @Builder
  private inside() {
    if (this.symbol) {
      SymbolGlyph(this.symbol).fontSize(this.textSize).fontColor([this.ink])
    } else if (this.label) {
      Text(this.label).fontSize(this.textSize).fontColor(this.ink).fontWeight(FontWeight.Medium).maxLines(1)
    } else {
      this.content()
    }
  }

  build() {
    Row() {
      GlassSurface({ w: this.w, h: this.h, corner: this.corner, tint: this.selected ? (this.tint ? this.tint : '#66FFFFFF') : this.tint,
        content: () => { this.inside() } })
    }
    .opacity(this.dim ? 0.4 : 1)
    .accessibilityGroup(true)
    .accessibilityText(this.hint ? this.hint : this.label)
    .accessibilityRole(AccessibilityRoleType.BUTTON)
    .onTouch((e: TouchEvent) => {
      if (e.type === TouchType.Down) {
        this.held = false;
        if (this.quick && !this.dim) {
          this.onPress();
        }
      }
    })
    .onClick(() => {
      if (!this.quick && !this.dim && !this.held) {
        this.onPress();
      }
    })
    .gesture(LongPressGesture({ duration: 450 }).onAction(() => {
      if (this.onHold && !this.dim) {
        this.held = true;
        this.onHold();
      }
    }), this.onHold ? GestureMask.Normal : GestureMask.IgnoreInternal)
  }
}

/** A floating bar: a pill with whatever row is put into it. */
@Component
export struct GlassBar {
  @Prop w: Length | undefined = undefined;
  @Prop h: number = 56;
  @Prop kind: GlassKind = GlassKind.REGULAR;
  @Prop tint: string = '';
  @Prop inset: number = 4;
  @BuilderParam content: () => void = nothing;

  build() {
    GlassSurface({ w: this.w, h: this.h, corner: this.h / 2, kind: this.kind, tint: this.tint, inset: this.inset, content: this.content })
  }
}

/** One of a few. The highlight slides to it, and follows a finger that is dragged along. */
@Component
export struct GlassChoices {
  @Prop choices: string[] = [];
  @Link index: number;
  @Prop each: number = 84;
  @Prop h: number = 44;
  @Prop textSize: number = 15;
  @Prop chosen: string = '';                               // the colour of the chosen one's words, if not that of the others
  @Prop tint: string = '';
  onPick: (index: number) => void = () => {};

  private pick(x: number): void {
    const i: number = Math.max(0, Math.min(this.choices.length - 1, Math.floor((x - 4) / this.each)));
    if (i !== this.index) {
      this.getUIContext().animateTo({ curve: SPRING }, () => {
        this.index = i;
      });
      this.onPick(i);
    }
  }

  @Builder
  private inside() {
    Stack({ alignContent: Alignment.Start }) {
      Row()
        .width(this.each).height(this.h - 8).borderRadius(this.h / 2 - 4)
        .backgroundColor(this.chosen ? '#2EFFFFFF' : '#73FFFFFF').shadow({ radius: 6, color: '#1F000000', offsetY: 1 })
        .translate({ x: this.index * this.each })
      Row() {
        ForEach(this.choices, (name: string, i: number) => {
          Text(name).width(this.each).textAlign(TextAlign.Center).fontSize(this.textSize).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis })
            .fontWeight(i === this.index ? FontWeight.Bold : FontWeight.Regular)
            .fontColor(i === this.index && this.chosen ? this.chosen : $r('sys.color.font_primary'))
            .accessibilitySelected(i === this.index)
        }, (name: string, i: number) => `${i} ${name}`)
      }
    }
  }

  build() {
    Row() {
      GlassSurface({ w: this.each * this.choices.length + 8, h: this.h, corner: this.h / 2, inset: 4, tint: this.tint, content: () => { this.inside() } })
    }
    .onTouch((e: TouchEvent) => {
      if (e.touches.length > 0 && e.type !== TouchType.Cancel) {
        this.pick(e.touches[0].x);
      }
    })
  }
}

@Component
export struct GlassSwitch {
  @Link on: boolean;
  @Prop tint: string = '#D934C759';
  onTurn: (on: boolean) => void = () => {};

  @Builder
  private knob() {
    Row().width(26).height(26).borderRadius(13).backgroundColor('#F7FFFFFF').shadow({ radius: 5, color: '#33000000', offsetY: 2 })
      .translate({ x: this.on ? 11 : -11 })
  }

  build() {
    Row() {
      GlassSurface({ w: 54, h: 32, corner: 16, kind: GlassKind.THIN, tint: this.on ? this.tint : '#33808080', content: () => { this.knob() } })
    }
    .accessibilityRole(AccessibilityRoleType.TOGGLER)
    .accessibilityChecked(this.on)
    .onClick(() => {
      this.getUIContext().animateTo({ curve: SPRING }, () => {
        this.on = !this.on;
      });
      this.onTurn(this.on);
    })
  }
}

/** From 0 to 1. */
@Component
export struct GlassSlider {
  @Link value: number;
  @Prop h: number = 40;
  @Prop fill: string = '#8CFFFFFF';
  onSlide: (value: number, done: boolean) => void = () => {};
  @State private wide: number = 1;
  private from: number = 0;

  @Builder
  private level() {
    Row().width(`${Math.max(0, Math.min(1, this.value)) * 100}%`).height('100%').backgroundColor(this.fill)
  }

  build() {
    Row() {
      GlassSurface({ w: '100%', h: this.h, corner: this.h / 2, kind: GlassKind.THIN, side: Alignment.Start, content: () => { this.level() } })
    }
    .width('100%').borderRadius(this.h / 2).clip(true)
    .onSizeChange((_: SizeOptions, now: SizeOptions) => {
      this.wide = Math.max(1, Number(now.width));
    })
    .gesture(PanGesture({ direction: PanDirection.Horizontal, distance: 2 })
      .onActionStart(() => {
        this.from = this.value;
      })
      .onActionUpdate((e: GestureEvent) => {
        this.value = Math.max(0, Math.min(1, this.from + e.offsetX / this.wide));
        this.onSlide(this.value, false);
      })
      .onActionEnd(() => this.onSlide(this.value, true)))
  }
}

/** A line of a list, to stand in a GlassPanel: an icon, a title, what it is set to, and something at the end. */
@Component
export struct GlassRow {
  @Prop title: ResourceStr = '';
  @Prop detail: ResourceStr = '';
  @Prop symbol: Resource | undefined = undefined;
  @Prop symbolColor: ResourceColor = $r('sys.color.font_primary');
  @Prop line: boolean = false;
  onPress?: () => void;
  @BuilderParam end: () => void = nothing;
  @State private down: boolean = false;

  build() {
    Column() {
      Row({ space: 12 }) {
        if (this.symbol) {
          SymbolGlyph(this.symbol).fontSize(22).fontColor([this.symbolColor])
        }
        Text(this.title).fontSize(16).fontColor($r('sys.color.font_primary')).layoutWeight(1).maxLines(2)
        Text(this.detail).fontSize(14).fontColor($r('sys.color.font_secondary')).maxLines(1)
        this.end()
      }
      .width('100%').constraintSize({ minHeight: 52 })
      if (this.line) {
        Divider().color('#26808080').strokeWidth(0.5)
      }
    }
    .padding({ left: 12, right: 12 }).borderRadius(16)
    .backgroundColor(this.down ? '#33FFFFFF' : Color.Transparent)
    .onTouch((e: TouchEvent) => {
      if (this.onPress) {
        this.down = e.type === TouchType.Down || (this.down && e.type === TouchType.Move);
      }
    })
    .onClick(() => {
      if (this.onPress) {
        this.onPress();
      }
    })
  }
}
