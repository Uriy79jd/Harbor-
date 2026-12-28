import { GlassButton } from '../common/Glass';
import { store } from '../model/Store';

/** Pick a folder, or name a new one. */
@Component
export struct FolderSheet {
  @StorageProp('roomBottom') bottom: number = 48;
  @Prop now: string = '';
  @State name: string = '';
  onDone: (name: string) => void = () => {};

  build() {
    Column({ space: 12 }) {
      Text('Folder').fontSize(20).fontWeight(FontWeight.Bold).fontColor($r('app.color.ink')).width('100%')
      Flex({ wrap: FlexWrap.Wrap, space: { main: { value: 10, unit: 1 }, cross: { value: 10, unit: 1 } } }) {
        ForEach(['', ...store.folders()], (f: string) => {
          GlassButton({ w: undefined, h: 40, corner: 20, selected: f === this.now, hint: f || 'No folder', onPress: () => this.onDone(f),
            content: () => { this.word(f || 'No folder') } })
        }, (f: string) => `/${f}`)
      }
      Row({ space: 10 }) {
        TextInput({ text: $$this.name, placeholder: 'New folder' }).layoutWeight(1).height(46).fontColor($r('app.color.ink')).maxLength(30)
          .onSubmit(() => this.make())
        GlassButton({ w: 46, h: 46, corner: 23, symbol: $r('sys.symbol.folder_badge_plus'), dim: !this.name.trim(), hint: 'Make this folder',
          onPress: () => this.make() })
      }
    }.padding({ left: 20, right: 20, top: 24, bottom: this.bottom + 16 })
  }

  private make(): void {
    if (this.name.trim()) {
      this.onDone(this.name.trim());
    }
  }

  @Builder
  private word(w: string) {
    Text(w).fontSize(15).fontColor($r('app.color.ink')).padding({ left: 16, right: 16 })
  }
}
