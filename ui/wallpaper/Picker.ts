/* The wallpaper picker: a pane of glass at the bottom with all wallpapers to swipe through, and Still or Live. What one taps is there at once, behind it. */
import { ComponentContent, NodeController, typeNode } from '@ohos:arkui.node';
import { glass } from '@normalized:N&&&sceneboard/src/main/ets/harbor/sceneboard/Glass&';
import { choose, chosen, FOLDER, NAMES } from './index';

const ROOM = 104;             // the three buttons and the iPhone's bar below the pane
const WHITE = '#FFFFFFFF', DARK = '#FF14182A';
let open: Object | undefined;

function make(ui: Object, kind: string, start?: Object, options?: Object): Object {
  const node: Object = typeNode.createNode(ui, kind);
  node['initialize'](...(start === undefined ? [] : options === undefined ? [start] : [start, options]));
  return node;
}

class Pane extends NodeController {
  private more?: () => void;
  constructor(more?: () => void) {
    super();
    this.more = more;
  }
  makeNode(ui: Object): Object {
    let live = chosen().name ? chosen().live : true;
    const cards: Map<string, Object> = new Map(), sides: Object[] = [];
    const close = (): void => closePicker(ui);
    const mark = (): void => {
      cards.forEach((card, name) => card['attribute']['border']({ width: name === chosen().name ? 3 : 0, color: WHITE, radius: 18 }));
      sides.forEach((side, i) => {
        const on = (i === 1) === live;
        side['attribute']['backgroundColor'](on ? WHITE : '#00FFFFFF')['fontColor'](on ? DARK : WHITE)['fontWeight'](on ? FontWeight.Bold : FontWeight.Medium);
      });
    };
    const pick = (name: string): void => {
      choose(name, live).catch((e: Object) => console.error(`harbor: wallpaper ${name}: ${e?.['code']} ${e?.['message']}`));
      mark();
    };

    const all = make(ui, 'Column');
    all['attribute']['width']('100%')['height']('100%')['justifyContent'](FlexAlign.End);
    const above = make(ui, 'Column');         // a tap beside the pane closes it
    above['attribute']['width']('100%')['layoutWeight'](1)['onClick'](close);
    const pane = make(ui, 'Column', { space: 14 });
    pane['attribute']['width']('94%')['padding']({ top: 16, bottom: 18 })['borderRadius'](34)['clip'](true)['margin']({ bottom: ROOM })['backgroundColor']('#40101426');
    if (typeof pane['attribute']['systemMaterial'] === 'function') {
      pane['attribute']['systemMaterial'](glass());
    }

    const head = make(ui, 'Row');
    head['attribute']['width']('100%')['padding']({ left: 20, right: 12 })['justifyContent'](FlexAlign.SpaceBetween);
    const title = make(ui, 'Text', 'Wallpaper');
    title['attribute']['fontSize'](22)['fontWeight'](FontWeight.Bold)['fontColor'](WHITE);
    const toggle = make(ui, 'Row');
    toggle['attribute']['height'](44)['padding'](3)['borderRadius'](22)['backgroundColor']('#33000000');
    ['Still', 'Live'].forEach((text, i) => {
      const side = make(ui, 'Text', text);
      side['attribute']['height'](38)['width'](68)['textAlign'](TextAlign.Center)['fontSize'](16)['borderRadius'](19)['onClick'](() => {
        live = i === 1;
        if (chosen().name) {
          pick(chosen().name);
        }
        mark();
      });
      sides.push(side);
      toggle['appendChild'](side);
    });
    head['appendChild'](title);
    head['appendChild'](toggle);

    const row = make(ui, 'List', { space: 12 });
    row['attribute']['listDirection'](Axis.Horizontal)['scrollBar'](BarState.Off)['width']('100%')['height'](196)['contentStartOffset'](18)['contentEndOffset'](18);
    NAMES.forEach((name) => {
      const item = make(ui, 'ListItem'), column = make(ui, 'Column', { space: 8 });
      const card = make(ui, 'Image', `file://${FOLDER}/${name}/small.jpg`), text = make(ui, 'Text', name[0].toUpperCase() + name.slice(1));
      card['attribute']['width'](92)['height'](164)['objectFit'](ImageFit.Cover)['borderRadius'](18)['draggable'](false);
      text['attribute']['fontSize'](15)['fontColor'](WHITE);
      cards.set(name, card);
      column['appendChild'](card);
      column['appendChild'](text);
      column['attribute']['onClick'](() => pick(name));
      item['appendChild'](column);
      row['appendChild'](item);
    });

    const foot = make(ui, 'Row');
    foot['attribute']['width']('100%')['padding']({ left: 20, right: 20 })['justifyContent'](FlexAlign.SpaceBetween);
    const other = make(ui, 'Text', 'Other pictures'), done = make(ui, 'Text', 'Done');
    [other, done].forEach((t, i) => t['attribute']['height'](44)['fontSize'](17)['fontColor'](WHITE)['fontWeight'](i ? FontWeight.Bold : FontWeight.Medium)['textAlign'](TextAlign.Center));
    const more = this.more;
    other['attribute']['onClick'](() => {
      close();
      more?.();
    })['visibility'](more ? Visibility.Visible : Visibility.Hidden);
    done['attribute']['onClick'](close);
    foot['appendChild'](other);
    foot['appendChild'](done);

    [head, row, foot].forEach((n) => pane['appendChild'](n));
    all['appendChild'](above);
    all['appendChild'](pane);
    mark();
    return all;
  }
}

function build(this: Object, pane: Object, parent: Object | null = null): void {
  const page = (parent ?? this) as Object;
  page['observeComponentCreation2'](() => {
    NodeContainer.create(pane['node']);
    NodeContainer.width('100%');
    NodeContainer.height('100%');
  }, NodeContainer);
}

export function closePicker(ui: Object): void {
  if (open) {
    ui['getOverlayManager']()['removeComponentContent'](open);
    open = undefined;
  }
}
export function showPicker(ui: Object, more?: () => void): void {
  if (!ui || open) {
    return;
  }
  open = new ComponentContent(ui, wrapBuilder(build), { node: new Pane(more) });
  ui['getOverlayManager']()['addComponentContent'](open);
}
