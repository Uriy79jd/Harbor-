// A round widget for the lock screen, which draws the pane of glass behind it: a ring that is as full as the battery, open at the bottom
// where a small battery stands.
const storage: LocalStorage = new LocalStorage();

@Entry(storage)
@Component
struct BatteryRing {
  @LocalStorageProp('level') level: number = -1;
  @LocalStorageProp('charging') charging: boolean = false;
  @State side: number = 64;

  @Builder
  ring(part: number, color: ResourceColor) {
    Gauge({ value: part, min: 0, max: 100 })
      .startAngle(215)
      .endAngle(145)
      .colors(color)
      .strokeWidth(this.side * 0.085)
      .trackShadow(null)
      .indicator(null)
      .description(null)     // or it writes 0 and 100 at its ends
      .width('100%')
      .height('100%')
  }

  build() {
    Stack() {
      this.ring(100, '#4DFFFFFF')
      if (this.level > 0) {
        this.ring(this.level, Color.White)
      }
      Text(this.level < 0 ? '--' : `${this.level}`)
        .fontSize(this.side * 0.29)
        .fontWeight(FontWeight.Bold)
        .fontColor(Color.White)
        .maxLines(1)
      Text(this.charging ? '⚡' : '%')
        .fontSize(this.side * 0.17)
        .fontWeight(FontWeight.Medium)
        .fontColor(Color.White)
        .position({ x: '50%', y: '84%' })
        .markAnchor({ x: '50%', y: '50%' })
    }
    .padding(this.side * 0.05)
    .width('100%')
    .height('100%')
    .onSizeChange((_: SizeOptions, now: SizeOptions) => {
      this.side = Math.min(Number(now.width), Number(now.height));
    })
    .onClick(() => {
      postCardAction(this, {
        action: 'router', bundleName: 'com.ohos.settings', abilityName: 'com.ohos.settings.MainAbility', params: {}
      });
    })
    .accessibilityText(`Battery, ${this.level} percent`)
  }
}
