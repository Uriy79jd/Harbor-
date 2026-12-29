import { AbilityConstant, Configuration, ConfigurationConstant, UIAbility, Want } from '@kit.AbilityKit';
import { webview } from '@kit.ArkWeb';
import { window } from '@kit.ArkUI';
import { fileIo } from '@kit.CoreFileKit';
import { browser } from '../model/Browser';
import { downloads } from '../model/Downloads';
import { screen } from '../model/Screen';
import { say, store } from '../model/Store';

/** The address with which another app sends someone here. */
function addressIn(want: Want): string {
  return want.uri && /^https?:\/\//i.test(want.uri) ? want.uri : '';
}

export default class MainAbility extends UIAbility {
  onCreate(want: Want, param: AbilityConstant.LaunchParam): void {
    screen.night = this.context.config.colorMode === ConfigurationConstant.ColorMode.COLOR_MODE_DARK;
    store.open(this.context.filesDir);
    downloads.open(this.context.filesDir);
    browser.begin(addressIn(want));
    try {
      webview.WebviewController.initializeWebEngine();
    } catch (e) {
      say('the web engine does not start: ' + JSON.stringify(e));
      return;
    }
    this.blockAds();
  }

  /** The engine reads its list from a file, not from the package. */
  private blockAds(): void {
    try {
      const list = this.context.resourceManager.getRawFileContentSync('ads.txt');
      const path = this.context.filesDir + '/ads.txt';
      const file = fileIo.openSync(path, fileIo.OpenMode.READ_WRITE | fileIo.OpenMode.CREATE | fileIo.OpenMode.TRUNC);
      fileIo.writeSync(file.fd, list.buffer);
      fileIo.closeSync(file);
      webview.AdsBlockManager.setAdsBlockRules(path, true);
    } catch (e) {
      say('no ad blocking: ' + JSON.stringify(e));
    }
  }

  onConfigurationUpdate(now: Configuration): void {
    screen.night = now.colorMode === ConfigurationConstant.ColorMode.COLOR_MODE_DARK;
  }

  onNewWant(want: Want, param: AbilityConstant.LaunchParam): void {
    const address = addressIn(want);
    if (address !== '') {
      browser.open(address, false);
    }
  }

  onWindowStageCreate(stage: window.WindowStage): void {
    stage.loadContent('pages/Index', (error) => {
      if (error.code) {
        say('no page: ' + JSON.stringify(error));
        return;
      }
      screen.follow(stage.getMainWindowSync());
    });
  }
}
