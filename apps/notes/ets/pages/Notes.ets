import pasteboard from '@ohos.pasteboard';
import { GlassBar, GlassButton, GlassKind } from '../common/Glass';
import { Item, Note, plain, store, whole } from '../model/Store';
import { Editor } from './Editor';
import { FolderSheet } from './FolderSheet';
import { Ground } from './Ground';

const COLOURS: Resource[] = [$r('app.color.note_0'), $r('app.color.note_1'), $r('app.color.note_2'), $r('app.color.note_3'),
  $r('app.color.note_4'), $r('app.color.note_5'), $r('app.color.note_6')];
const ALL: string = 'All';
const PINNED: string = 'Pinned';
const LISTS: string = 'Checklists';
const GONE: string = 'Deleted';

export function when(ms: number): string {
  const d: Date = new Date(ms);
  const now: Date = new Date();
  const two = (n: number): string => n.toString().padStart(2, '0');
  if (d.toDateString() === now.toDateString()) {
    return `${two(d.getHours())}:${two(d.getMinutes())}`;
  }
  const month: string = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'][d.getMonth()];
  return d.getFullYear() === now.getFullYear() ? `${month} ${d.getDate()}` : `${month} ${d.getDate()}, ${d.getFullYear()}`;
}

function firstLine(n: Note): string {
  return plain(n).trim().split('\n')[0];
}

@Component
struct Card {
  @Prop note: Note;

  /** The text, without the line that already stands in for a missing title. */
  private rest(): string {
    const text: string = plain(this.note).trim();
    return this.note.title ? text : text.slice(firstLine(this.note).length).trim();
  }

  build() {
    Column({ space: 6 }) {
      Row({ space: 6 }) {
        Text(this.note.title || firstLine(this.note) || (this.note.listed ? 'Checklist' : 'New note'))
          .fontSize(16).fontWeight(FontWeight.Bold).fontColor($r('app.color.ink')).maxLines(2).textOverflow({ overflow: TextOverflow.Ellipsis }).layoutWeight(1)
        if (this.note.pinned) {
          SymbolGlyph($r('sys.symbol.pin_fill')).fontSize(14).fontColor([$r('app.color.accent')])
        }
      }.alignItems(VerticalAlign.Top)
      if (this.rest()) {
        Text(this.rest()).fontSize(14).lineHeight(20).fontColor($r('app.color.quiet')).maxLines(6).textOverflow({ overflow: TextOverflow.Ellipsis })
      }
      if (this.note.listed) {
        ForEach(this.note.list.slice(0, 4), (i: Item) => {
          Row({ space: 6 }) {
            SymbolGlyph(i.done ? $r('sys.symbol.checkmark_circle_fill') : $r('sys.symbol.circle')).fontSize(15)
              .fontColor([i.done ? $r('app.color.accent') : $r('app.color.faint')])
            Text(i.t).fontSize(14).fontColor($r('app.color.quiet')).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).layoutWeight(1)
              .decoration({ type: i.done ? TextDecorationType.LineThrough : TextDecorationType.None })
          }
        }, (i: Item) => `${i.id} ${i.done} ${i.t}`)
      }
      Text([when(this.note.changed), this.note.folder,
        this.note.listed ? `${this.note.list.filter((i: Item) => i.done).length}/${this.note.list.length}` : ''].filter((s: string) => s.length > 0).join('  ·  '))
        .fontSize(12).fontColor($r('app.color.faint')).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).margin({ top: 2 })
    }
    .alignItems(HorizontalAlign.Start).width('100%').padding(14).borderRadius(22)
    .backgroundColor(COLOURS[this.note.colour] ?? COLOURS[0])
    .shadow({ radius: 10, color: '#14000000', offsetY: 3 })
  }
}

@Entry
@Component
struct Notes {
  @StorageProp('roomTop') top: number = 44;
  @StorageProp('roomBottom') bottom: number = 48;
  @StorageProp('roomKeyboard') keys: number = 0;
  @StorageProp('notesTurn') @Watch('refresh') turn: number = 0;
  @State shown: Note[] = [];
  @State filters: string[] = [ALL];
  @State filter: string = ALL;
  @State words: string = '';
  @State byName: boolean = false;
  @State moving: Note | undefined = undefined;
  @State sheet: boolean = false;
  @State tall: number = 800;
  private path: NavPathStack = new NavPathStack();

  aboutToAppear(): void {
    this.refresh();
  }

  refresh(): void {
    const notes: Note[] = store.all();
    const filters: string[] = [ALL, PINNED, LISTS, ...store.folders().map((f: string) => `/${f}`)];
    if (notes.some((n: Note) => n.gone > 0)) {
      filters.push(GONE);
    }
    this.filters = filters;
    if (!filters.includes(this.filter)) {
      this.filter = ALL;
    }
    const words: string[] = this.words.toLowerCase().split(' ').filter((w: string) => w.length > 0);
    this.shown = notes.filter((n: Note) => {
      if ((n.gone > 0) !== (this.filter === GONE) || (this.filter === PINNED && !n.pinned) || (this.filter === LISTS && !n.listed) ||
        (this.filter.startsWith('/') && n.folder !== this.filter.slice(1))) {
        return false;
      }
      const text: string = words.length ? `${whole(n)} ${n.folder}`.toLowerCase() : '';
      return words.every((w: string) => text.includes(w));
    }).sort((a: Note, b: Note) => {
      if (a.pinned !== b.pinned) {
        return a.pinned ? -1 : 1;
      }
      return this.byName ? whole(a).localeCompare(whole(b)) : b.changed - a.changed;
    });
  }

  /** The notes fade out below the heading and behind the search bar, so that no words stand on other words. */
  private fade(): [ResourceColor, number][] {
    const at = (y: number): number => Math.min(1, Math.max(0, y / Math.max(1, this.tall)));
    const foot: number = this.tall - (this.keys > 0 ? 10 : this.bottom + 10) - 54;
    return [['#00000000', 0], ['#00000000', at(this.top + 62)], ['#FF000000', at(this.top + 124)], ['#FF000000', at(foot - 26)], ['#2E000000', at(foot + 8)], ['#2E000000', 1]];
  }

  private open(n: Note): void {
    this.path.pushPathByName('note', n.id);
  }

  private add(listed: boolean): void {
    const n: Note = store.make(this.filter.startsWith('/') ? this.filter.slice(1) : '');
    n.listed = listed;
    this.open(n);
  }

  @Builder
  private menu(n: Note) {
    Menu() {
      if (n.gone) {
        MenuItem({ content: 'Bring back' }).onClick(() => store.bringBack(n))
        MenuItem({ content: 'Delete for good' }).onClick(() => store.erase(n))
      } else {
        MenuItem({ content: n.pinned ? 'Unpin' : 'Pin' }).onClick(() => {
          n.pinned = !n.pinned;
          store.put(n, false);
        })
        MenuItem({ content: 'Move to folder' }).onClick(() => {
          this.moving = n;
          this.sheet = true;
        })
        MenuItem({ content: 'Copy text' }).onClick(() => {
          pasteboard.getSystemPasteboard().setData(pasteboard.createData(pasteboard.MIMETYPE_TEXT_PLAIN, whole(n)));
        })
        MenuItem({ content: 'Duplicate' }).onClick(() => store.copy(n))
        MenuItem({ content: 'Delete' }).onClick(() => store.drop(n))
      }
    }
  }

  @Builder
  private folderSheet() {
    FolderSheet({ now: this.moving ? this.moving.folder : '', onDone: (name: string) => {
      this.sheet = false;
      if (this.moving) {
        this.moving.folder = name;
        store.put(this.moving, false);
      }
    } })
  }

  @Builder
  private pages(name: string, id: Object) {
    NavDestination() {
      Editor({ noteId: id as string, onLeave: () => { this.path.pop(); } })
    }.hideTitleBar(true).backgroundColor($r('app.color.ground'))
  }

  @Builder
  private searchRow() {
    Row({ space: 8 }) {
      SymbolGlyph($r('sys.symbol.magnifyingglass')).fontSize(20).fontColor([$r('app.color.quiet')]).margin({ left: 14 })
      TextInput({ text: $$this.words, placeholder: 'Search' })
        .layoutWeight(1).height(48).padding(0).fontSize(16).backgroundColor(Color.Transparent).borderRadius(0)
        .fontColor($r('app.color.ink')).placeholderColor($r('app.color.quiet')).caretColor($r('app.color.accent'))
        .onChange(() => this.refresh())
      if (this.words) {
        SymbolGlyph($r('sys.symbol.xmark_circle_fill')).fontSize(20).fontColor([$r('app.color.faint')]).padding(10)
          .onClick(() => {
            this.words = '';
            this.refresh();
          })
      }
    }.width('100%').height('100%')
  }

  build() {
    Navigation(this.path) {
      Stack({ alignContent: Alignment.Top }) {
        Ground()
        Stack() {
          WaterFlow() {
            ForEach(this.shown, (n: Note) => {
              FlowItem() {
                Card({ note: n })
              }
              .width('100%')      // of its column; the card would otherwise take the whole width
              .onClick(() => {
                if (!n.gone) {
                  this.open(n);
                }
              })
              .bindContextMenu(this.menu(n), ResponseType.LongPress, { preview: MenuPreviewMode.IMAGE })
            }, (n: Note) => `${n.id} ${n.changed} ${n.pinned} ${n.folder} ${n.colour} ${n.gone}`)
          }
          .columnsTemplate('1fr 1fr').columnsGap(12).rowsGap(12).width('100%').height('100%')
          .padding({ left: 16, right: 16, top: this.top + 128, bottom: this.bottom + 84 })
          .clipContent(ContentClipMode.BOUNDARY).edgeEffect(EdgeEffect.Spring, { alwaysEnabled: true }).scrollBar(BarState.Off)
          Column().width('100%').height('100%').hitTestBehavior(HitTestMode.None)
            .linearGradient({ direction: GradientDirection.Bottom, colors: this.fade() }).blendMode(BlendMode.DST_IN)
        }
        .width('100%').height('100%').blendMode(BlendMode.SRC_OVER, BlendApplyType.OFFSCREEN)
        .onSizeChange((was: SizeOptions, now: SizeOptions) => {
          this.tall = now.height as number;
        })

        if (this.shown.length === 0) {
          Column({ space: 10 }) {
            SymbolGlyph($r('sys.symbol.square_and_pencil')).fontSize(44).fontColor([$r('app.color.faint')])
            Text(this.words ? 'No note has these words' : this.filter === ALL ? 'Write your first note' : 'Nothing here yet')
              .fontSize(17).fontColor($r('app.color.quiet'))
          }.width('100%').height('100%').justifyContent(FlexAlign.Center).hitTestBehavior(HitTestMode.None)
        }

        Column({ space: 10 }) {
          Row() {
            Column() {
              Text('Notes').fontSize(32).fontWeight(FontWeight.Bold).fontColor($r('app.color.ink'))
              Text(this.filter === GONE ? 'Kept for 30 days' : `${this.shown.length} ${this.shown.length === 1 ? 'note' : 'notes'}`)
                .fontSize(13).fontColor($r('app.color.quiet'))
            }.alignItems(HorizontalAlign.Start).layoutWeight(1)
            GlassButton({ w: 46, h: 46, corner: 23, symbol: this.byName ? $r('sys.symbol.textformat') : $r('sys.symbol.clock'),
              hint: this.byName ? 'Sorted by name' : 'Sorted by date', onPress: () => {
                this.byName = !this.byName;
                this.refresh();
              } })
          }.width('100%').padding({ left: 20, right: 16 })
          Scroll() {
            Row({ space: 8 }) {
              ForEach(this.filters, (f: string) => {
                GlassButton({ w: 'auto', h: 38, corner: 19, selected: f === this.filter, hint: f, onPress: () => {
                  this.filter = f;
                  this.refresh();
                }, content: () => { this.chip(f) } })
              }, (f: string) => `${f} ${f === this.filter}`)
            }.padding({ left: 16, right: 16, top: 6, bottom: 10 })
          }.scrollable(ScrollDirection.Horizontal).scrollBar(BarState.Off).width('100%').align(Alignment.Start).clip(false)
        }.width('100%').padding({ top: this.top + 4 }).hitTestBehavior(HitTestMode.Transparent)

        Row({ space: 10 }) {
          Row() {
            GlassBar({ w: '100%', h: 54, inset: 2, content: () => { this.searchRow() } })
          }.layoutWeight(1)
          if (this.filter !== GONE) {
            GlassButton({ w: 54, h: 54, corner: 27, symbol: $r('sys.symbol.list_checkmask'), textSize: 22, hint: 'New checklist', onPress: () => this.add(true) })
            GlassButton({ w: 54, h: 54, corner: 27, symbol: $r('sys.symbol.square_and_pencil'), textSize: 24, tint: '#E6F2A100', ink: Color.White,
              hint: 'New note', onPress: () => this.add(false) })
          }
        }
        .width('100%').height('100%').alignItems(VerticalAlign.Bottom).hitTestBehavior(HitTestMode.Transparent)
        .padding({ left: 16, right: 16, bottom: this.keys > 0 ? 10 : this.bottom + 10 })
      }.width('100%').height('100%')
    }
    .hideTitleBar(true).hideToolBar(true).mode(NavigationMode.Stack).navDestination(this.pages).width('100%').height('100%')
    .bindSheet($$this.sheet, this.folderSheet(), { height: SheetSize.FIT_CONTENT, showClose: false, dragBar: true })
  }

  @Builder
  private chip(f: string) {
    Row({ space: 6 }) {
      if (f.startsWith('/')) {
        SymbolGlyph($r('sys.symbol.folder')).fontSize(15).fontColor([$r('app.color.ink')])
      }
      Text(f.startsWith('/') ? f.slice(1) : f).fontSize(14).fontColor($r('app.color.ink')).maxLines(1)
        .fontWeight(f === this.filter ? FontWeight.Bold : FontWeight.Regular)
    }.padding({ left: 16, right: 16 })
  }
}
