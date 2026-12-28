/** Soft light behind everything: glass needs something to bend. */
@Component
export struct Ground {
  build() {
    Stack() {
      this.light($r('app.color.ground_a'), '8%', '6%')
      this.light($r('app.color.ground_b'), '96%', '40%')
      this.light($r('app.color.ground_c'), '18%', '92%')
    }.width('100%').height('100%').backgroundColor($r('app.color.ground')).clip(true).hitTestBehavior(HitTestMode.None)
  }

  @Builder
  private light(colour: Resource, x: string, y: string) {
    Column().width('100%').height('100%').radialGradient({ center: [x, y], radius: '75%', colors: [[colour, 0], [Color.Transparent, 1]] })
  }
}
