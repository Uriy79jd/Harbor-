/* The list of places: pick one, search for more, take one away. */
import { GlassButton, GlassKind, GlassPanel } from '../common/Glass';
import { degrees, findPlaces, Forecast, Place, sayCode } from '../model/Forecast';
import { keyOf, store } from '../model/Store';

@Component
export struct Places {
  @StorageProp('roomTop') top: number = 0;
  @StorageProp('roomBottom') bottom: number = 0;
  @StorageProp('roomKeyboard') keyboard: number = 0;
  @Link places: Place[];
  @Prop fahrenheit: boolean;
  onPick: (index: number) => void = () => {};
  onClose: () => void = () => {};
  @State private found: Place[] = [];
  @State private words: string = '';
  @State private note: string = '';
  private turn: number = 0;

  private search(words: string): void {
    this.words = words;
    const mine: number = ++this.turn;
    if (words.trim().length < 2) {
      this.found = [];
      this.note = '';
      return;
    }
    // not for every letter: when the typing rests
    setTimeout(async () => {
      if (mine !== this.turn) {
        return;
      }
      try {
        const r: Place[] = await findPlaces(words.trim());
        if (mine === this.turn) {
          this.found = r;
          this.note = r.length ? '' : 'No such place was found.';
        }
      } catch (e) {
        if (mine === this.turn) {
          this.found = [];
          this.note = 'The search needs a connection to the internet.';
        }
      }
    }, 350);
  }

  private add(p: Place): void {
    let i: number = this.places.findIndex((q: Place) => keyOf(q) === keyOf(p));
    if (i < 0) {
      this.places = [...this.places, p];
      store.setPlaces(this.places);
      i = this.places.length - 1;
    }
    this.onPick(i);
  }

  private remove(p: Place): void {
    this.getUIContext().animateTo({ duration: 220 }, () => {
      this.places = this.places.filter((q: Place) => q !== p);
    });
    store.setPlaces(this.places);
    store.forget(p);
    store.tellForms();
  }

  private about(p: Place): string {
    const f: Forecast | undefined = store.last(p);
    return f ? `${sayCode(f.code, f.day)}  ${degrees(f.days[f.today].high, this.fahrenheit)}/${degrees(f.days[f.today].low, this.fahrenheit)}` : p.region;
  }

  private now(p: Place): string {
    const f: Forecast | undefined = store.last(p);
    return f ? degrees(f.temp, this.fahrenheit) : '--°';
  }

  @Builder
  private bin(p: Place) {
    Row() {
      GlassButton({ symbol: $r('sys.symbol.trash'), tint: '#CCE84026', ink: Color.White, hint: `Remove ${p.name}`, onPress: () => this.remove(p) })
    }.padding({ left: 10, right: 2 })
  }

  @Builder
  private card(p: Place) {
    Row() {
      Column({ space: 4 }) {
        Text(p.name).fontSize(20).fontWeight(FontWeight.Medium).fontColor(Color.White).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis })
        Text(this.about(p)).fontSize(13).fontColor('#CCFFFFFF').maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis })
      }.alignItems(HorizontalAlign.Start).layoutWeight(1)
      Text(this.now(p)).fontSize(36).fontWeight(FontWeight.Medium).fontColor(Color.White)
    }.width('100%')
  }

  build() {
    Column({ space: 14 }) {
      Row() {
        Text('Places').fontSize(28).fontWeight(FontWeight.Bold).fontColor(Color.White).layoutWeight(1)
        GlassButton({ w: 44, h: 44, corner: 22, symbol: $r('sys.symbol.xmark'), ink: Color.White, hint: 'Close', onPress: () => this.onClose() })
      }.width('100%')
      Search({ value: this.words, placeholder: 'Search for a city' }).height(44).fontColor(Color.White).placeholderColor('#B3FFFFFF').backgroundColor('#2EFFFFFF')
        .searchIcon({ color: '#CCFFFFFF' }).onChange((s: string) => this.search(s))
      if (this.note) {
        Text(this.note).fontSize(14).fontColor('#CCFFFFFF')
      }
      List({ space: 10 }) {
        if (this.found.length > 0) {
          ForEach(this.found, (p: Place) => {
            ListItem() {
              Column({ space: 2 }) {
                Text(p.name).fontSize(17).fontColor(Color.White)
                Text(p.region).fontSize(13).fontColor('#B3FFFFFF').maxLines(1)
              }.alignItems(HorizontalAlign.Start).width('100%').padding({ top: 8, bottom: 8, left: 6 })
            }.onClick(() => this.add(p))
          }, (p: Place) => keyOf(p))
        } else {
          ForEach(this.places, (p: Place, i: number) => {
            ListItem() {
              GlassPanel({ corner: 24, kind: GlassKind.THIN, tint: '#33FFFFFF', content: () => { this.card(p) } })
            }
            .onClick(() => this.onPick(i))
            .swipeAction(this.places.length > 1 ? { end: () => { this.bin(p) } } : {})
          }, (p: Place) => `${keyOf(p)} ${this.fahrenheit}`)
        }
      }.width('100%').layoutWeight(1).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring)
    }
    .alignItems(HorizontalAlign.Start).width('100%').height('100%')
    .padding({ left: 18, right: 18, top: this.top + 8, bottom: Math.max(this.bottom, this.keyboard) + 8 })
    .backgroundBlurStyle(BlurStyle.Thick, { colorMode: ThemeColorMode.DARK })
  }
}
