// The glass that Harbor's apps share, put on any component: Row() { ... }.borderRadius(24).attributeModifier(new Glass({ style: GlassStyle.THIN }))
import { uiMaterial } from '@kit.ArkUI';
import { glass, GlassKind, standIn, SYSTEM_GLASS } from '../common/Glass';

export enum GlassStyle {
  THIN = 0,
  REGULAR = 1,
  THICK = 2
}

export interface GlassOptions {
  style?: GlassStyle;
  tint?: string;
  /** Does it give way and light up under the finger? */
  lively?: boolean;
}

/** A veil in the glass, so that words on it can be read whatever page lies behind. The words are light on dark. */
export function veil(dark: boolean, strong: boolean = false): string {
  return dark ? (strong ? '#A61A1C24' : '#73181A22') : (strong ? '#A6F6F7FA' : '#73FAFBFD');
}

const KINDS: GlassKind[] = [GlassKind.THIN, GlassKind.REGULAR, GlassKind.THICK];

export class Glass implements AttributeModifier<CommonAttribute> {
  private options: GlassOptions;

  constructor(options: GlassOptions = {}) {
    this.options = options;
  }

  applyNormalAttribute(it: CommonAttribute): void {
    const kind = KINDS[this.options.style ?? GlassStyle.REGULAR];
    if (SYSTEM_GLASS) {
      it.systemMaterial(glass(kind, this.options.tint ?? '', this.options.lively ?? true) as uiMaterial.ImmersiveMaterial);
      return;
    }
    it.backgroundEffect(standIn(kind));
    if (this.options.tint) {
      it.backgroundColor(this.options.tint);
    }
    it.borderWidth(0.8);
    it.borderColor({ top: '#8CFFFFFF', left: '#59FFFFFF', right: '#40FFFFFF', bottom: '#33FFFFFF' });
    it.shadow({ radius: 20, color: '#26000000', offsetX: 0, offsetY: 6 });
  }
}
