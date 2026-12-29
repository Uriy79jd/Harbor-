/** Soft light behind everything: glass needs something to bend. */
@Component
export struct Ground {
  build() {
    Stack() {
      this.light($r('app.color.ground_a'), $r('app.color.ground_a_end'), '8%', '6%')
      this.light($r('app.color.ground_b'), $r('app.color.ground_b_end'), '96%', '40%')
      this.light($r('app.color.ground_c'), $r('app.color.ground_c_end'), '18%', '92%')
    }.width('100%').height('100%').backgroundColor($r('app.color.ground')).clip(true).hitTestBehavior(HitTestMode.None)
  }

  /** Fades to the same colour, unseen: Color.Transparent is black, and would fade through grey. */
  @Builder
  private light(colour: Resource, end: Resource, x: string, y: string) {
    Column().width('100%').height('100%').radialGradient({ center: [x, y], radius: '75%', colors: [[colour, 0], [end, 1]] })
  }
}
