/* OpenHarmony's own glass (ImmersiveMaterial: what lies behind shows through bent, the edges catch light, it gives way under the finger and lights up
 * there), laid under parts of the old, only compiled interface.
 *
 * A compiled page draws by calls such as Row.create(); Row.backgroundColor(...); Row.pop(), each part inside a function that it hands to
 * observeComponentCreation2. dress() wraps that for one page, and while such a function runs, rules can answer single calls in another way. */
import uiMaterial from '@ohos:arkui.uiMaterial';

export type Rule = (old: Function, args: Object[], page: Object, part: Object) => void;
export type Rules = Record<string, Rule>;     // "Row.backgroundColor", or "backgroundColor" for every kind of part

let rules: Rules | undefined, page: Object | undefined;
const watched: Set<string> = new Set();

function watch(call: string): void {
  const kinds = call.includes('.') ? [call.split('.')[0]] : ['Row', 'Column', 'Stack', 'Flex', 'RelativeContainer', 'Image', 'SymbolGlyph', 'Text', 'Button', 'Grid', 'List'];
  const name = call.split('.').pop() as string;
  for (const kind of kinds) {
    const part = (globalThis as Object)[kind] as Object;
    if (!part || watched.has(kind + '.' + name) || typeof part[name] !== 'function') {
      continue;
    }
    watched.add(kind + '.' + name);
    const old = part[name] as Function;
    part[name] = function (...args: Object[]): Object | undefined {
      const rule = rules ? rules[kind + '.' + name] ?? rules[name] : undefined;
      if (!rule) {
        return old.apply(part, args);
      }
      const kept = rules;
      rules = undefined;                      // what the rule itself calls is meant as it stands
      try {
        rule((...a: Object[]) => old.apply(part, a), args, page as Object, part);
      } finally {
        rules = kept;
      }
      return undefined;
    };
  }
}

export function dress(name: string, kind: Object, own: Rules): void {
  if (!kind || !(kind as Function).prototype) {
    console.error(`harbor: there is no ${name} to dress`);
    return;
  }
  Object.keys(own).forEach(watch);
  const type = (kind as Function).prototype as Object;
  const old = type['observeComponentCreation2'] as Function;
  type['observeComponentCreation2'] = function (this: Object, draw: Function, part: Object): Object {
    const me = this;
    return old.call(me, (id: number, first: boolean) => {
      const was = rules, wasPage = page;
      rules = own, page = me;
      try {
        draw(id, first);
      } finally {
        rules = was, page = wasPage;
      }
    }, part);
  };
}

const made: Map<string, Object> = new Map();
/* color: a tint, for a switch that is on. */
export function glass(color?: string, style: number = uiMaterial.ImmersiveStyle.ULTRA_THIN): Object {
  const key = `${color} ${style}`;
  let m = made.get(key);
  if (!m) {
    m = new uiMaterial.ImmersiveMaterial({ style: style, materialColor: color, interactive: true, applyShadow: false, lightEffect: { color: '#FFFFFFFF' } });
    made.set(key, m as Object);
  }
  return m as Object;
}

export const nothing: Rule = () => {};
export const clear: Rule = (old) => old('#00000000');
