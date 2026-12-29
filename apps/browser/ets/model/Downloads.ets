// Files that pages hand out. They are kept in the browser's own folder, from where they can be opened, or saved to Files.
import { webview } from '@kit.ArkWeb';
import { fileIo, picker } from '@kit.CoreFileKit';
import { common } from '@kit.AbilityKit';
import { fileName } from './Address';
import { say } from './Store';

export enum Stage {
  RUNNING = 0,
  PAUSED = 1,
  DONE = 2,
  FAILED = 3
}


@ObservedV2
export class Download {
  @Trace name: string;
  @Trace received: number = 0;
  @Trace total: number = 0;
  @Trace stage: Stage = Stage.RUNNING;
  guid: string = '';
  item: webview.WebDownloadItem | undefined = undefined;

  constructor(name: string) {
    this.name = name;
  }
}

export function sizeText(bytes: number): string {
  if (bytes < 1000) {
    return bytes + ' B';
  }
  if (bytes < 1000 * 1000) {
    return Math.round(bytes / 1000) + ' KB';
  }
  return (bytes / 1000 / 1000).toFixed(1) + ' MB';
}

@ObservedV2
export class Downloads {
  @Trace list: Download[] = [];
  @Trace news: number = 0;          // counts up whenever one starts, so that the page can say so
  folder: string = '';

  open(folder: string): void {
    this.folder = folder + '/downloads';
    try {
      if (!fileIo.accessSync(this.folder)) {
        fileIo.mkdirSync(this.folder);
      }
      this.list = fileIo.listFileSync(this.folder).filter((n: string) => !n.endsWith('.part')).map((n: string) => {
        const d = new Download(n);
        d.stage = Stage.DONE;
        d.total = d.received = fileIo.statSync(this.folder + '/' + n).size;
        return d;
      });
    } catch (e) {
      say('downloads: ' + JSON.stringify(e));
    }
  }

  private free(wanted: string): string {
    const clean = fileName(wanted), dot = clean.lastIndexOf('.');
    const stem = dot > 0 ? clean.substring(0, dot) : clean, ending = dot > 0 ? clean.substring(dot) : '';
    let name = clean;
    for (let n = 2; this.list.some((d: Download) => d.name === name) || fileIo.accessSync(this.folder + '/' + name); n++) {
      name = `${stem} (${n})${ending}`;
    }
    return name;
  }

  private find(item: webview.WebDownloadItem): Download | undefined {
    const guid = item.getGuid();
    return this.list.find((d: Download) => d.guid === guid);
  }

  private follow(item: webview.WebDownloadItem): Download | undefined {
    const d = this.find(item);
    if (d) {
      d.item = item;
      d.received = item.getReceivedBytes();
      d.total = item.getTotalBytes();
    }
    return d;
  }

  /** What a tab's controller tells about its downloads goes here. */
  delegate(): webview.WebDownloadDelegate {
    const it = new webview.WebDownloadDelegate();
    it.onBeforeDownload((item: webview.WebDownloadItem) => {
      const d = new Download(this.free(item.getSuggestedFileName()));
      d.guid = item.getGuid();
      d.item = item;
      d.total = item.getTotalBytes();
      this.list = [d, ...this.list];
      this.news++;
      item.start(this.path(d) + '.part');
    });
    it.onDownloadUpdated((item: webview.WebDownloadItem) => {
      const d = this.follow(item);
      if (d) {
        d.stage = item.getState() === webview.WebDownloadState.PAUSED ? Stage.PAUSED : Stage.RUNNING;
      }
    });
    it.onDownloadFinish((item: webview.WebDownloadItem) => {
      const d = this.follow(item);
      if (d) {
        try {
          fileIo.renameSync(this.path(d) + '.part', this.path(d));
          d.received = d.total = fileIo.statSync(this.path(d)).size;
          d.stage = Stage.DONE;
        } catch (e) {
          say('a finished download is not there: ' + JSON.stringify(e));
          d.stage = Stage.FAILED;
        }
      }
    });
    it.onDownloadFailed((item: webview.WebDownloadItem) => {
      const d = this.follow(item);
      if (d) {
        d.stage = Stage.FAILED;
      }
    });
    return it;
  }

  path(d: Download): string {
    return this.folder + '/' + d.name;
  }

  pauseOrGoOn(d: Download): void {
    try {
      if (d.stage === Stage.PAUSED) {
        d.item?.resume();
        d.stage = Stage.RUNNING;
      } else {
        d.item?.pause();
        d.stage = Stage.PAUSED;
      }
    } catch (e) {
      say('pause: ' + JSON.stringify(e));
    }
  }

  remove(d: Download): void {
    try {
      if (d.stage === Stage.RUNNING || d.stage === Stage.PAUSED) {
        d.item?.cancel();
      }
    } catch (e) {
      say('cancel: ' + JSON.stringify(e));
    }
    this.list = this.list.filter((x: Download) => x !== d);
    for (const path of [this.path(d), this.path(d) + '.part']) {
      try {
        if (fileIo.accessSync(path)) {
          fileIo.unlinkSync(path);
        }
      } catch (e) {
        say('remove: ' + JSON.stringify(e));
      }
    }
  }

  /** Asks where to, with the system's own picker, and copies the file there. */
  async saveToFiles(context: common.Context, d: Download): Promise<boolean> {
    const options = new picker.DocumentSaveOptions();
    options.newFileNames = [d.name];
    const places = await new picker.DocumentViewPicker(context).save(options);
    if (places.length === 0) {
      return false;
    }
    const from = fileIo.openSync(this.path(d), fileIo.OpenMode.READ_ONLY);
    const to = fileIo.openSync(places[0], fileIo.OpenMode.READ_WRITE | fileIo.OpenMode.TRUNC);
    try {
      await fileIo.copyFile(from.fd, to.fd);
    } finally {
      fileIo.closeSync(from);
      fileIo.closeSync(to);
    }
    return true;
  }
}

export const downloads: Downloads = new Downloads();
