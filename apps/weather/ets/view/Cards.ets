/* The cards below the big temperature: the next hours, the days with their two curves, and a tile for each other thing worth knowing. */
import { GlassKind, GlassPanel } from '../common/Glass';
import { clock, Day, degrees, Forecast, Hour, hoursFrom, iconOf, sayAir, sayCode, shortDate, weekday } from '../model/Forecast';
import { moonAt, sayMoon } from '../model/Sky';
import { picture } from './Icons';

const DIM: string = '#B8FFFFFF';
/** What makes white text readable on glass that shows the sky: the colour of a deeper sky. */
export const CARD_TINT: string = '#4D123A78';
const COLUMN: number = 58;
const CURVES: number = 104;

@Component
struct Title {
  symbol: Resource = $r('sys.symbol.clock_fill');
  words: string = '';

  build() {
    Row({ space: 6 }) {
      SymbolGlyph(this.symbol).fontSize(14).fontColor([DIM])
      Text(this.words).fontSize(14).fontColor(DIM).maxLines(1)
    }
  }
}

interface HourShown {
  time: string;
  chance: string;
  icon: string;
  below: string;
}

@Component
export struct HoursCard {
  @Prop f: Forecast;
  @Prop fahrenheit: boolean;

  /** The hours, with sunrise and sunset between them. */
  private all(): HourShown[] {
    const r: HourShown[] = [];
    hoursFrom(this.f).forEach((h: Hour, i: number) => {
      const wet: boolean = h.code >= 51 && h.chance >= 5;
      r.push({ time: i === 0 ? 'Now' : clock(h.time, this.f.offset, true), chance: wet ? `${h.chance}%` : '', icon: i === 0 ? iconOf(this.f.code, this.f.day) : iconOf(h.code, h.day),
        below: degrees(i === 0 ? this.f.temp : h.temp, this.fahrenheit) });
      for (const d of this.f.days) {
        if (d.rise > h.time && d.rise <= h.time + 3600) {
          r.push({ time: clock(d.rise, this.f.offset), chance: '', icon: 'sunrise', below: 'Sunrise' });
        }
        if (d.set > h.time && d.set <= h.time + 3600) {
          r.push({ time: clock(d.set, this.f.offset), chance: '', icon: 'sunset', below: 'Sunset' });
        }
      }
    });
    return r;
  }

  @Builder
  private inside() {
    Column({ space: 14 }) {
      Title({ symbol: $r('sys.symbol.clock_fill'), words: 'Hourly weather forecast' }).padding({ left: 16 })
      Scroll() {
        Row() {
          ForEach(this.all(), (h: HourShown) => {
            Column() {
              Text(h.time).fontSize(14).fontWeight(FontWeight.Medium).fontColor(Color.White)
              Text(h.chance).fontSize(12).fontColor('#A9DBFF').height(18)
              if (h.icon === 'sunrise' || h.icon === 'sunset') {
                SymbolGlyph(h.icon === 'sunrise' ? $r('sys.symbol.sunrise_fill') : $r('sys.symbol.sunset_fill')).fontSize(24).fontColor(['#FFD04A']).height(28)
              } else {
                Image(picture(h.icon)).width(28).height(28)
              }
              Text(h.below).fontSize(h.below.length > 5 ? 12 : 15).fontWeight(FontWeight.Medium).fontColor(Color.White).height(24).margin({ top: 6 })
            }.width(COLUMN).accessibilityGroup(true)
          }, (h: HourShown, i: number) => `${i} ${h.time} ${h.icon} ${h.below} ${h.chance}`)
        }
      }.scrollable(ScrollDirection.Horizontal).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring).width('100%').padding({ left: 4, right: 4 })
    }.alignItems(HorizontalAlign.Start).width('100%').padding({ top: 15, bottom: 12 })
  }

  build() {
    GlassPanel({ corner: 24, inset: 0, kind: GlassKind.THIN, tint: CARD_TINT, content: () => { this.inside() } }).clip(true).borderRadius(24)
  }
}

@Component
export struct DaysCard {
  @Prop @Watch('draw') f: Forecast;
  @Prop fahrenheit: boolean;
  private pen: CanvasRenderingContext2D = new CanvasRenderingContext2D(new RenderingContextSettings(true));
  private ready: boolean = false;

  private name(d: Day, i: number): string {
    const from: number = i - this.f.today;
    return from === -1 ? 'Yesterday' : from === 0 ? 'Today' : from === 1 ? 'Tomorrow' : weekday(d.time + 43200, this.f.offset);
  }

  /** A curve through all points without a corner; what is past is dashed. */
  private curve(points: number[][]): void {
    const p: CanvasRenderingContext2D = this.pen;
    for (let i = 0; i + 1 < points.length; i++) {
      const half: number = (points[i + 1][0] - points[i][0]) / 2;
      const before: number[] = points[Math.max(0, i - 1)];
      const after: number[] = points[Math.min(points.length - 1, i + 2)];
      const s0: number = (points[i + 1][1] - before[1]) / 6;
      const s1: number = (after[1] - points[i][1]) / 6;
      const gap: number = 6;
      p.beginPath();
      p.setLineDash(i < this.f.today ? [5, 6] : []);
      p.moveTo(points[i][0] + (i < this.f.today ? gap : 0), points[i][1]);
      p.bezierCurveTo(points[i][0] + half * 0.8, points[i][1] + s0, points[i + 1][0] - half * 0.8, points[i + 1][1] - s1, points[i + 1][0] - (i < this.f.today ? gap : 0), points[i + 1][1]);
      p.strokeStyle = '#8CFFFFFF';
      p.lineWidth = 2.6;
      p.lineCap = 'round';
      p.stroke();
    }
    for (const q of points) {
      p.beginPath();
      p.arc(q[0], q[1], 3.4, 0, 2 * Math.PI);
      p.fillStyle = '#FFFFFF';
      p.fill();
    }
  }

  private draw(): void {
    if (!this.ready || this.f.days.length < 2) {
      return;
    }
    const days: Day[] = this.f.days;
    this.pen.clearRect(0, 0, COLUMN * days.length, CURVES);
    const most: number = Math.max(...days.map((d: Day) => d.high));
    const least: number = Math.min(...days.map((d: Day) => d.low));
    const y = (t: number): number => 10 + (CURVES - 20) * (most - t) / Math.max(4, most - least);
    this.curve(days.map((d: Day, i: number): number[] => [COLUMN * (i + 0.5), y(d.high)]));
    this.curve(days.map((d: Day, i: number): number[] => [COLUMN * (i + 0.5), y(d.low)]));
  }

  @Builder
  private inside() {
    Column({ space: 14 }) {
      Title({ symbol: $r('sys.symbol.calendar_fill'), words: 'Multi-day weather forecast' }).padding({ left: 16 })
      Scroll() {
        Column() {
          Row() {
            ForEach(this.f.days, (d: Day, i: number) => {
              Column() {
                Text(this.name(d, i)).fontSize(12).fontWeight(FontWeight.Medium).fontColor(Color.White).maxLines(1).minFontSize(9).maxFontSize(12)
                Text(shortDate(d.time + 43200, this.f.offset)).fontSize(12).fontColor(DIM).margin({ top: 1 })
                Text(d.chance >= 10 && d.code >= 51 ? `${d.chance}%` : '').fontSize(11).fontColor('#A9DBFF').height(17)
                Image(picture(iconOf(d.code))).width(27).height(27)
                Text(degrees(d.high, this.fahrenheit)).fontSize(15).fontWeight(FontWeight.Medium).fontColor(Color.White).margin({ top: 6 })
              }.width(COLUMN).opacity(i < this.f.today ? 0.65 : 1).accessibilityGroup(true)
                .accessibilityText(`${this.name(d, i)}, ${sayCode(d.code)}, ${degrees(d.high, this.fahrenheit)} to ${degrees(d.low, this.fahrenheit)}`)
            }, (d: Day) => `${d.time} ${d.code} ${d.high} ${d.chance} ${this.fahrenheit}`)
          }
          Canvas(this.pen).width(COLUMN * this.f.days.length).height(CURVES).margin({ top: 4, bottom: 4 }).accessibilityLevel('no')
            .onReady(() => {
              this.ready = true;
              this.draw();
            })
          Row() {
            ForEach(this.f.days, (d: Day, i: number) => {
              Column({ space: 7 }) {
                Text(degrees(d.low, this.fahrenheit)).fontSize(15).fontWeight(FontWeight.Medium).fontColor(Color.White)
                Text(sayAir(d.air, true)).fontSize(11).fontColor(Color.White).padding({ left: 8, right: 8, top: 1, bottom: 2 }).borderRadius(9)
                  .border({ width: 0.8, color: d.air > 100 ? '#FFC46B' : '#8CFFFFFF', radius: 9 }).visibility(d.air < 0 ? Visibility.Hidden : Visibility.Visible)
              }.width(COLUMN).opacity(i < this.f.today ? 0.65 : 1)
            }, (d: Day) => `${d.time} ${d.low} ${d.air} ${this.fahrenheit}`)
          }
        }
      }.scrollable(ScrollDirection.Horizontal).scrollBar(BarState.Off).edgeEffect(EdgeEffect.Spring).width('100%').padding({ left: 4, right: 4 })
    }.alignItems(HorizontalAlign.Start).width('100%').padding({ top: 15, bottom: 15 })
  }

  build() {
    GlassPanel({ corner: 24, inset: 0, kind: GlassKind.THIN, tint: CARD_TINT, content: () => { this.inside() } }).clip(true).borderRadius(24)
  }
}

@Component
struct Tile {
  symbol: Resource = $r('sys.symbol.thermometer');
  words: string = '';
  @Prop value: string = '';
  @Prop unit: string = '';
  @Prop note: string = '';
  @BuilderParam picture?: () => void;

  @Builder
  private inside() {
    Column() {
      Title({ symbol: this.symbol, words: this.words })
      Row({ space: 4 }) {
        Text(this.value).fontSize(28).fontWeight(FontWeight.Medium).fontColor(Color.White).maxLines(1)
        Text(this.unit).fontSize(14).fontColor(DIM).maxLines(1).layoutWeight(1).padding({ bottom: 4 })
      }.alignItems(VerticalAlign.Bottom).margin({ top: 8 })
      if (this.picture) {
        Column() { this.picture() }.width('100%').layoutWeight(1).justifyContent(FlexAlign.Center)
      } else {
        Blank()
      }
      Text(this.note).fontSize(13).fontColor('#E6FFFFFF').maxLines(2).textOverflow({ overflow: TextOverflow.Ellipsis })
    }.alignItems(HorizontalAlign.Start).width('100%').height(126)
  }

  build() {
    Column() {
      GlassPanel({ corner: 24, inset: 14, kind: GlassKind.THIN, tint: CARD_TINT, content: () => { this.inside() } })
    }.layoutWeight(1).accessibilityGroup(true).accessibilityText(`${this.words}: ${this.value} ${this.unit}. ${this.note}`)
  }
}

@Component
export struct Tiles {
  @Prop f: Forecast;
  @Prop fahrenheit: boolean;

  private today(): Day {
    return this.f.days[this.f.today];
  }

  private feels(): string {
    const d: number = this.f.feels - this.f.temp;
    return Math.abs(d) < 1.5 ? 'Like the real temperature' : d < 0 ? (this.f.wind > 15 ? 'The wind makes it colder' : 'Colder than it is') : (this.f.humidity > 60 ? 'Humid air makes it warmer' : 'Warmer than it is');
  }

  private uv(): string {
    const u: number = Math.round(this.today().uv);
    return u < 3 ? 'Low all day' : u < 6 ? 'Moderate: hat and shade' : u < 8 ? 'High: wear sunscreen' : 'Very high: avoid the midday sun';
  }

  private speed(kmh: number): string {
    return `${Math.round(this.fahrenheit ? kmh / 1.609344 : kmh)}`;
  }

  /** 0 at sunrise, 1 at sunset. */
  private along(): number {
    const d: Day = this.today();
    return Math.max(0, Math.min(1, (Date.now() / 1000 - d.rise) / Math.max(1, d.set - d.rise)));
  }

  @Builder
  private bar(part: number, colors: [string, number][]) {
    Stack({ alignContent: Alignment.Start }) {
      Row().width('100%').height(5).borderRadius(3).linearGradient({ angle: 90, colors: colors })
      Row() {
        Blank().layoutWeight(Math.max(0.001, part))
        Circle({ width: 10, height: 10 }).fill(Color.White).shadow({ radius: 3, color: '#66000000' })
        Blank().layoutWeight(Math.max(0.001, 1 - part))
      }.width('100%')
    }.width('100%').accessibilityLevel('no')
  }

  @Builder
  private airBar() {
    this.bar(Math.min(1, this.f.air / 300), [['#4CD964', 0], ['#FFD94A', 0.25], ['#FF9A3C', 0.45], ['#FF4D4D', 0.65], ['#9B4DCA', 1]])
  }

  @Builder
  private uvBar() {
    this.bar(Math.min(1, this.today().uv / 11), [['#4CD964', 0], ['#FFD94A', 0.35], ['#FF9A3C', 0.6], ['#FF4D4D', 0.8], ['#9B4DCA', 1]])
  }

  @Builder
  private sunBar() {
    this.bar(this.along(), [['#FF9A5C', 0], ['#FFE08A', 0.5], ['#FF7D6B', 1]])
  }

  @Builder
  private compass() {
    Row({ space: 6 }) {
      SymbolGlyph($r('sys.symbol.arrow_up')).fontSize(20).fontColor([Color.White]).rotate({ angle: this.f.windFrom + 180 })
      Text(`from ${['N', 'NE', 'E', 'SE', 'S', 'SW', 'W', 'NW'][Math.round(this.f.windFrom / 45) % 8]}`).fontSize(14).fontColor(Color.White)
    }.width('100%')
  }

  build() {
    Column({ space: 12 }) {
      if (this.f.air >= 0) {
        Row() {
          Tile({ symbol: $r('sys.symbol.leaf'), words: 'Air quality', value: `${Math.round(this.f.air)}`, unit: sayAir(this.f.air), picture: () => { this.airBar() },
            note: `PM2.5 ${Math.round(this.f.fine)} · PM10 ${Math.round(this.f.coarse)} · Ozone ${Math.round(this.f.ozone)} µg/m³` })
        }.width('100%')
      }
      Row({ space: 12 }) {
        Tile({ symbol: $r('sys.symbol.thermometer'), words: 'Feels like', value: degrees(this.f.feels, this.fahrenheit), note: this.feels() })
        Tile({ symbol: $r('sys.symbol.sun_max'), words: 'UV index', value: `${Math.round(this.today().uv)}`, note: this.uv(), picture: () => { this.uvBar() } })
      }.width('100%')
      Row({ space: 12 }) {
        Tile({ symbol: $r('sys.symbol.wind'), words: 'Wind', value: this.speed(this.f.wind), unit: this.fahrenheit ? 'mph' : 'km/h', picture: () => { this.compass() },
          note: `Gusts up to ${this.speed(this.f.gusts)}` })
        Tile({ symbol: $r('sys.symbol.drop'), words: 'Humidity', value: `${Math.round(this.f.humidity)}`, unit: '%', note: `The dew point is ${degrees(this.f.dew, this.fahrenheit)}` })
      }.width('100%')
      Row({ space: 12 }) {
        Tile({ symbol: $r('sys.symbol.sunset_fill'), words: 'Sun', value: clock(this.today().rise, this.f.offset), unit: 'sunrise', picture: () => { this.sunBar() },
          note: `Sunset at ${clock(this.today().set, this.f.offset)}` })
        Tile({ symbol: $r('sys.symbol.moon'), words: 'Moon', value: `${Math.round((1 - Math.cos(2 * Math.PI * moonAt(Date.now() / 1000))) * 50)}`, unit: '% lit', note: sayMoon(moonAt(Date.now() / 1000)) })
      }.width('100%')
      Row({ space: 12 }) {
        Tile({ symbol: $r('sys.symbol.cloud_heavy_storm'), words: 'Rain and snow', value: this.fahrenheit ? (this.today().rain / 25.4).toFixed(2) : this.today().rain.toFixed(1), unit: this.fahrenheit ? 'in' : 'mm',
          note: `${Math.round(this.today().chance)}% chance today` })
        Tile({ symbol: $r('sys.symbol.arrow_down_to_line'), words: 'Pressure', value: this.fahrenheit ? (this.f.pressure / 33.8639).toFixed(2) : `${Math.round(this.f.pressure)}`, unit: this.fahrenheit ? 'inHg' : 'hPa',
          note: this.f.sight < 0 ? '' : `You can see ${this.fahrenheit ? Math.round(this.f.sight / 1609) + ' miles' : Math.round(this.f.sight / 1000) + ' km'} far` })
      }.width('100%')
    }.width('100%')
  }
}
