import pasteboard from '@ohos.pasteboard';
import { GlassBar, GlassButton } from '../common/Glass';
import { isEmpty, Item, newId, Note, Run, plain, store, whole } from '../model/Store';
import { FolderSheet } from './FolderSheet';
import { Ground } from './Ground';

const BODY: number = 17;
const HEAD: number = 24;
const TINTS: string[] = ['#59FFFFFF', '#FFFFD84D', '#FFFF9F6B', '#FFFF7DA0', '#FF6FA4FF', '#FF5CCF8B', '#FFA583F2'];

/** The editor tells a weight as ArkUI counts inside: 0 to 8 for 100 to 900, then bold, normal, bolder, lighter, medium, regular. */
function heavy(weight: number | FontWeight | string | undefined): boolean {
  const w: number = Number(weight);
  return (w >= 5 && w <= 9) || w === 11 || w >= 600;
}

@Component
struct Tool {
  @Prop symbol: Resource;
  @Prop on: boolean = false;
  hint: string = '';
  onPress: () => void = () => {};

  build() {
    SymbolGlyph(this.symbol).fontSize(21).fontColor([this.on ? $r('app.color.accent') : $r('app.color.ink')])
      .padding(11).borderRadius(22).backgroundColor(this.on ? '#4DFFFFFF' : '#00FFFFFF')
      .accessibilityText(this.hint).focusable(false).onClick(() => this.onPress())
  }
}

@Component
export struct Editor {
  @StorageProp('roomTop') top: number = 44;
  @StorageProp('roomBottom') bottom: number = 48;
  @StorageProp('roomKeyboard') keys: number = 0;
  noteId: string = '';
  onLeave: () => void = () => {};
  @State title: string = '';
  @State list: Item[] = [];
  @State listed: boolean = false;
  @State pinned: boolean = false;
  @State colour: number = 0;
  @State folder: string = '';
  @State bold: boolean = false;
  @State italic: boolean = false;
  @State under: boolean = false;
  @State strike: boolean = false;
  @State head: boolean = false;
  @State colours: boolean = false;
  @State sheet: boolean = false;
  @State menu: boolean = false;
  @State count: number = 0;
  private note: Note | undefined = undefined;
  private editor: RichEditorController = new RichEditorController();
  private filling: boolean = true;
  private gone: boolean = false;

  aboutToAppear(): void {
    const n: Note | undefined = store.get(this.noteId);
    this.note = n;
    if (n) {
      this.title = n.title;
      this.listed = n.listed;
      this.list = n.list.map((i: Item): Item => ({ id: i.id, t: i.t, done: i.done }));
      this.pinned = n.pinned;
      this.colour = n.colour;
      this.folder = n.folder;
      this.count = plain(n).length;
      if (n.listed && n.list.length === 0) {
        this.addItem(0);
      }
    }
  }

  aboutToDisappear(): void {
    if (this.note && !this.gone) {
      this.keep();
      if (isEmpty(this.note)) {
        store.erase(this.note);
      }
    }
    store.flush();
  }

  private fill(): void {
    this.filling = true;
    for (const p of this.note ? this.note.text : []) {
      this.editor.addTextSpan(p.t, { style: this.style(p.b ?? false, p.i ?? false, p.u ?? false, p.s ?? false, (p.z ?? BODY) > BODY) });
    }
    this.editor.setTypingStyle(this.style(false, false, false, false, false));
    this.filling = false;
  }

  private style(b: boolean, i: boolean, u: boolean, s: boolean, h: boolean): RichEditorTextStyle {
    return {
      fontSize: h ? HEAD : BODY, lineHeight: h ? 34 : 26, fontColor: $r('app.color.ink'), fontWeight: b ? 700 : 400,
      fontStyle: i ? FontStyle.Italic : FontStyle.Normal,
      decoration: { type: u ? TextDecorationType.Underline : s ? TextDecorationType.LineThrough : TextDecorationType.None, color: $r('app.color.ink') }
    };
  }

  private read(): Run[] {
    const out: Run[] = [];
    for (const span of this.editor.getSpans()) {
      const t: RichEditorTextSpanResult = span as RichEditorTextSpanResult;
      if (typeof t.value !== 'string') {
        continue;
      }
      const p: Run = { t: t.value };
      if (heavy(t.textStyle.fontWeight)) {
        p.b = true;
      }
      if (t.textStyle.fontStyle === FontStyle.Italic) {
        p.i = true;
      }
      if (t.textStyle.decoration.type === TextDecorationType.Underline) {
        p.u = true;
      }
      if (t.textStyle.decoration.type === TextDecorationType.LineThrough) {
        p.s = true;
      }
      if (t.textStyle.fontSize > (BODY + HEAD) / 2) {
        p.z = HEAD;
      }
      out.push(p);
    }
    return out;
  }

  /** What stands on the screen goes into the note, if it is anything new. */
  private keep(): void {
    const n: Note | undefined = this.note;
    if (!n || this.filling || this.gone) {
      return;
    }
    const text: Run[] = this.read();
    if (n.title === this.title && n.listed === this.listed && JSON.stringify(n.text) === JSON.stringify(text) && JSON.stringify(n.list) === JSON.stringify(this.list)) {
      return;
    }
    n.title = this.title;
    n.text = text;
    n.listed = this.listed;
    n.list = this.list.map((i: Item): Item => ({ id: i.id, t: i.t, done: i.done }));
    this.count = plain(n).length;
    store.put(n);
  }

  private change(what: string): void {
    this.bold = what === 'b' ? !this.bold : this.bold;
    this.italic = what === 'i' ? !this.italic : this.italic;
    this.under = what === 'u' ? !this.under : what === 's' ? false : this.under;
    this.strike = what === 's' ? !this.strike : what === 'u' ? false : this.strike;
    this.head = what === 'h' ? !this.head : this.head;
    const s: RichEditorTextStyle = this.style(this.bold, this.italic, this.under, this.strike, this.head);
    const at: [number, number] = this.editor.getSelection().selection;
    let from: number = at[0];
    let to: number = at[1];
    if (what === 'h') {                 // a heading is always a whole line
      const text: string = this.words();
      const caret: number = Math.max(0, this.editor.getCaretOffset());
      from = to > from ? from : caret;
      to = to > from ? to : caret;
      from = from > 0 ? text.lastIndexOf('\n', from - 1) + 1 : 0;
      const end: number = text.indexOf('\n', to);
      to = end < 0 ? text.length : end;
    }
    if (to > from) {                    // only what was asked for changes; the rest of the text keeps its looks
      const only: RichEditorTextStyle = what === 'h' ? { fontSize: s.fontSize, lineHeight: s.lineHeight } : what === 'b' ? { fontWeight: s.fontWeight } :
        what === 'i' ? { fontStyle: s.fontStyle } : { decoration: s.decoration };
      this.editor.updateSpanStyle({ start: from, end: to, textStyle: only });
      this.keep();
    }
    this.editor.setTypingStyle(s);
  }

  private words(): string {
    return this.read().map((p: Run) => p.t).join('');
  }

  /** The buttons show what the text at the cursor is like. */
  private look(start: number, end: number): void {
    if (this.filling) {
      return;
    }
    const t: RichEditorTextStyle = this.editor.getTypingStyle();
    let p: Run = { t: '', b: heavy(t.fontWeight), i: t.fontStyle === FontStyle.Italic };
    let from: number = 0;
    for (const x of this.read()) {
      const until: number = from + x.t.length;
      if (start < until && (end > start ? start >= from : start > from) || (start === until && end === start)) {
        p = x;
        break;
      }
      from = until;
    }
    this.bold = p.b ?? false;
    this.italic = p.i ?? false;
    this.under = p.u ?? false;
    this.strike = p.s ?? false;
    this.head = (p.z ?? BODY) > BODY;
  }

  private bullet(): void {
    const text: string = this.words();
    const at: number = Math.max(0, this.editor.getCaretOffset());
    const line: number = at > 0 ? text.lastIndexOf('\n', at - 1) + 1 : 0;
    if (text.startsWith('•  ', line)) {
      this.editor.deleteSpans({ start: line, end: line + 3 });
      this.editor.setCaretOffset(Math.max(line, at - 3));
    } else {
      this.editor.addTextSpan('•  ', { offset: line, style: this.style(false, false, false, false, false) });
      this.editor.setCaretOffset(at + 3);
    }
    this.keep();
  }

  /** A new line after a bullet gets one too; after an empty bullet it ends the list. After a heading comes plain text. */
  private typed(before: TextRange, after: TextRange): void {
    if (this.filling) {
      return;
    }
    const from: number = after.start ?? 0;
    const to: number = after.end ?? 0;
    const text: string = this.words();
    if (to === from + 1 && (before.end ?? 0) === (before.start ?? 0) && text[from] === '\n') {
      if (this.head) {
        this.head = false;
        this.editor.setTypingStyle(this.style(this.bold, this.italic, this.under, this.strike, false));
      }
      const line: number = from > 0 ? text.lastIndexOf('\n', from - 1) + 1 : 0;
      if (text.startsWith('•  ', line)) {
        this.filling = true;
        if (from === line + 3) {
          this.editor.deleteSpans({ start: line, end: to });
          this.editor.setCaretOffset(line);
        } else {
          this.editor.addTextSpan('•  ', { offset: to, style: this.style(false, false, false, false, false) });
          this.editor.setCaretOffset(to + 3);
        }
        this.filling = false;
      }
    }
    this.keep();
  }

  private addItem(at: number): void {
    const i: Item = { id: newId(), t: '', done: false };
    this.list.splice(at, 0, i);
    this.focus(i.id, 8);
  }

  /** The cursor goes to an item once it is on the screen; asked for earlier, the system throws. */
  private focus(id: string, tries: number): void {
    setTimeout(() => {
      try {
        this.getUIContext().getFocusController().requestFocus(id);
      } catch (e) {
        if (tries > 0) {
          this.focus(id, tries - 1);
        }
      }
    }, 60);
  }

  @Builder
  private folderSheet() {
    FolderSheet({ now: this.folder, onDone: (name: string) => {
      this.sheet = false;
      this.folder = name;
      if (this.note) {
        this.note.folder = name;
        store.put(this.note, false);
      }
    } })
  }

  @Builder
  private more() {
    Menu() {
      MenuItem({ content: 'Color' }).onClick(() => {
        this.colours = !this.colours;
      })
      MenuItem({ content: 'Move to folder' }).onClick(() => {
        this.sheet = true;
      })
      MenuItem({ content: 'Copy text' }).onClick(() => {
        this.keep();
        if (this.note) {
          pasteboard.getSystemPasteboard().setData(pasteboard.createData(pasteboard.MIMETYPE_TEXT_PLAIN, whole(this.note)));
        }
      })
      MenuItem({ content: 'Delete' }).onClick(() => {
        if (this.note) {
          this.keep();
          this.gone = true;
          if (isEmpty(this.note)) {
            store.erase(this.note);
          } else {
            store.drop(this.note);
          }
          this.onLeave();
        }
      })
    }
  }

  @Builder
  private item(i: Item, at: number) {
    Row({ space: 10 }) {
      SymbolGlyph(i.done ? $r('sys.symbol.checkmark_circle_fill') : $r('sys.symbol.circle')).fontSize(24)
        .fontColor([i.done ? $r('app.color.accent') : $r('app.color.faint')]).padding({ top: 8, bottom: 8 })
        .accessibilityText(i.done ? 'Done' : 'To do')
        .onClick(() => {
          this.getUIContext().animateTo({ duration: 180 }, () => {
            this.list[at] = { id: i.id, t: i.t, done: !i.done };
          });
          this.keep();
        })
      TextInput({ text: i.t, placeholder: 'To do' })
        .id(i.id).layoutWeight(1).padding(0).fontSize(BODY).backgroundColor(Color.Transparent).borderRadius(0).caretColor($r('app.color.accent'))
        .fontColor(i.done ? $r('app.color.faint') : $r('app.color.ink')).placeholderColor($r('app.color.faint'))
        .decoration({ type: i.done ? TextDecorationType.LineThrough : TextDecorationType.None, color: $r('app.color.faint') })
        .enterKeyType(EnterKeyType.Next)
        .onChange((v: string) => {
          i.t = v;      // the box shows it already, so nothing needs to be drawn again
          this.keep();
        })
        .onSubmit(() => this.addItem(at + 1))
      SymbolGlyph($r('sys.symbol.xmark')).fontSize(16).fontColor([$r('app.color.faint')]).padding(10).accessibilityText('Remove')
        .onClick(() => {
          this.list.splice(at, 1);
          this.keep();
        })
    }.width('100%')
  }

  build() {
    Stack({ alignContent: Alignment.Top }) {
      Ground()
      Column().width('100%').height('100%').backgroundColor(TINTS[this.colour]).opacity(this.colour ? 0.22 : 0).hitTestBehavior(HitTestMode.None)
      Scroll() {
        Column() {
          TextInput({ text: $$this.title, placeholder: 'Title' })
            .fontSize(28).fontWeight(FontWeight.Bold).placeholderFont({ size: 28, weight: FontWeight.Bold }).padding(0).backgroundColor(Color.Transparent).borderRadius(0)
            .fontColor($r('app.color.ink')).placeholderColor($r('app.color.faint')).caretColor($r('app.color.accent'))
            .onChange(() => this.keep())
          Text(`${this.folder ? this.folder + '  ·  ' : ''}${this.count} characters`).fontSize(13).fontColor($r('app.color.quiet'))
            .width('100%').margin({ top: 2, bottom: 10 })
          RichEditor({ controller: this.editor })
            .width('100%').constraintSize({ minHeight: this.listed ? 48 : 320 }).padding(0).margin({ bottom: this.listed ? 8 : 0 }).backgroundColor(Color.Transparent)
            .placeholder('Write something', { fontColor: $r('app.color.faint'), font: { size: BODY } }).caretColor($r('app.color.accent'))
            .onReady(() => this.fill())
            .onSelectionChange((r: RichEditorRange) => this.look(r.start ?? 0, r.end ?? 0))
            .onDidChange((before: TextRange, after: TextRange) => this.typed(before, after))
          if (this.listed) {
            ForEach(this.list, (i: Item, at: number) => {
              this.item(i, at)
            }, (i: Item, at: number) => `${i.id} ${i.done} ${at}`)
            Row({ space: 10 }) {
              SymbolGlyph($r('sys.symbol.plus_circle')).fontSize(24).fontColor([$r('app.color.accent')])
              Text('Add').fontSize(BODY).fontColor($r('app.color.accent'))
            }.width('100%').padding({ top: 10, bottom: 10 }).onClick(() => this.addItem(this.list.length))
          }
        }.width('100%').padding({ left: 22, right: 22, top: this.top + 66, bottom: 90 + (this.keys > 0 ? 0 : this.bottom) })
      }.width('100%').height('100%').align(Alignment.Top).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring)

      Row({ space: 10 }) {
        GlassButton({ w: 46, h: 46, corner: 23, symbol: $r('sys.symbol.chevron_left'), hint: 'Back', onPress: () => this.onLeave() })
        Blank().hitTestBehavior(HitTestMode.None)
        GlassButton({ w: 46, h: 46, corner: 23, symbol: this.pinned ? $r('sys.symbol.pin_fill') : $r('sys.symbol.pin'), selected: this.pinned,
          hint: this.pinned ? 'Unpin' : 'Pin', onPress: () => {
            this.pinned = !this.pinned;
            if (this.note) {
              this.note.pinned = this.pinned;
              store.put(this.note, false);
            }
          } })
        Row() {
          GlassButton({ w: 46, h: 46, corner: 23, label: '•••', textSize: 10, hint: 'More', onPress: () => { this.menu = true; } })
        }.bindMenu(this.menu, this.more(), { onDisappear: () => { this.menu = false; } })
      }.width('100%').padding({ left: 16, right: 16, top: this.top + 6 }).hitTestBehavior(HitTestMode.Transparent)

      Column({ space: 10 }) {
        if (this.colours) {
          GlassBar({ h: 54, inset: 6, content: () => { this.colourRow() } })
        }
        GlassBar({ h: 54, inset: 4, content: () => { this.tools() } })
      }
      .width('100%').height('100%').justifyContent(FlexAlign.End).hitTestBehavior(HitTestMode.Transparent)
      .padding({ bottom: this.keys > 0 ? 10 : this.bottom + 10 })
    }.width('100%').height('100%').bindSheet($$this.sheet, this.folderSheet(), { height: SheetSize.FIT_CONTENT, showClose: false, dragBar: true })
  }

  @Builder
  private colourRow() {
    Row({ space: 8 }) {
      ForEach(TINTS, (c: string, i: number) => {
        Circle({ width: 32, height: 32 }).fill(c).stroke(i === this.colour ? $r('app.color.ink') : '#33808080').strokeWidth(i === this.colour ? 2.5 : 1)
          .onClick(() => {
            this.colour = i;
            if (this.note) {
              this.note.colour = i;
              store.put(this.note, false);
            }
          })
      }, (c: string, i: number) => `${i} ${i === this.colour}`)
    }.padding({ left: 8, right: 8 })
  }

  @Builder
  private tools() {
    Row() {
      Tool({ symbol: $r('sys.symbol.textformat_size_square'), on: this.head, hint: 'Heading', onPress: () => this.change('h') })
      Tool({ symbol: $r('sys.symbol.bold'), on: this.bold, hint: 'Bold', onPress: () => this.change('b') })
      Tool({ symbol: $r('sys.symbol.italic'), on: this.italic, hint: 'Italic', onPress: () => this.change('i') })
      Tool({ symbol: $r('sys.symbol.underline'), on: this.under, hint: 'Underline', onPress: () => this.change('u') })
      Tool({ symbol: $r('sys.symbol.strikethrough'), on: this.strike, hint: 'Strike through', onPress: () => this.change('s') })
      Tool({ symbol: $r('sys.symbol.list_bullet'), on: false, hint: 'Bullet', onPress: () => this.bullet() })
      Tool({ symbol: $r('sys.symbol.list_checkmask'), on: this.listed, hint: 'Checklist', onPress: () => {
        this.listed = !this.listed;
        if (this.listed && this.list.length === 0) {
          this.addItem(0);
        }
        this.keep();
      } })
    }.padding({ left: 4, right: 4 })
  }
}
