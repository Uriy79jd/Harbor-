import { abilityAccessCtrl, common, Permissions, Want } from '@kit.AbilityKit';
import { BusinessError } from '@kit.BasicServicesKit';
import { camera } from '@kit.CameraKit';
import { fileIo as fs } from '@kit.CoreFileKit';
import { dataSharePredicates } from '@kit.ArkData';
import { image } from '@kit.ImageKit';
import { media } from '@kit.MediaKit';
import { photoAccessHelper } from '@kit.MediaLibraryKit';
import { vibrator } from '@kit.SensorServiceKit';

export enum Mode { PHOTO = 0, VIDEO = 1 }
export enum Frame { CLASSIC = 0, SQUARE = 1, WIDE = 2 }

/* How a photo is to be trimmed, as things stood when it was taken. */
interface Asked { beyond: number; square: boolean; flip: boolean }

const NEEDED: Permissions[] = ['ohos.permission.CAMERA'];
const ASKED: Permissions[] = ['ohos.permission.CAMERA', 'ohos.permission.MICROPHONE', 'ohos.permission.READ_IMAGEVIDEO', 'ohos.permission.WRITE_IMAGEVIDEO'];

function why(e: Object): string {
  const b = e as BusinessError;
  return `${b.code ?? ''} ${b.message ?? ''}`.trim();
}

function pause(ms: number): Promise<void> {
  return new Promise<void>((done) => { setTimeout(() => done(), ms); });
}

const FILM_WIDTH: number = 1280;                          // addons/avcenc.cpp does the encoding, on the processor

/* The camera itself, apart from how it looks. The page says what it wants (which camera, photo or video, which shape, on screen or not); settle()
 * brings the camera there, one step after the other, however fast the wishes change. */
@ObservedV2
export class Engine {
  context: common.UIAbilityContext | null = null;

  @Trace mode: Mode = Mode.PHOTO;
  @Trace shape: Frame = Frame.CLASSIC;
  @Trace front: boolean = false;
  @Trace zoom: number = 1;
  @Trace live: boolean = false;                  // pictures arrive
  @Trace taking: boolean = false;                // a photo is on its way
  @Trace recording: boolean = false;
  @Trace seconds: number = 0;                    // how long the video is so far
  @Trace trouble: string = '';                   // why there is no picture, in words
  @Trace last: image.PixelMap | null = null;     // the last photo or video, small
  @Trace flashes: boolean = false;               // the camera has a light
  @Trace flash: camera.FlashMode = camera.FlashMode.FLASH_MODE_CLOSE;
  @Trace focuses: boolean = false;
  mirror: boolean = true;                        // photos of the front camera as in a mirror
  readonly most: number = 5;

  private manager: camera.CameraManager | null = null;
  private surface: string = '';
  private shown: boolean = false;
  private round: number = 0;                     // counted up to have everything opened again
  private have: string = '';
  private busy: boolean = false;
  private input: camera.CameraInput | null = null;
  private session: camera.PhotoSession | camera.VideoSession | null = null;
  private preview: camera.PreviewOutput | null = null;
  private photo: camera.PhotoOutput | null = null;
  private video: camera.VideoOutput | null = null;
  private recorder: media.AVRecorder | null = null;
  private film: fs.File | null = null;
  private clock: number = -1;
  private asked: Asked = { beyond: 1, square: false, flip: false };
  private realZoom: number = 1;                  // the most the camera itself can do; what is beyond is cut out of the photo

  attach(surface: string): void {
    this.surface = surface;
    this.settle();
  }

  show(on: boolean): void {
    this.shown = on;
    if (!on && this.recording) {
      this.stopFilm().then(() => this.settle());
      return;
    }
    this.settle();
    if (on) {
      this.readLast();
    }
  }

  setMode(m: Mode): void {
    if (m === this.mode || this.recording || this.taking) {
      return;
    }
    this.mode = m;
    this.zoom = 1;
    this.settle();
  }

  setShape(s: Frame): void {
    if (s === this.shape || this.recording) {
      return;
    }
    this.shape = s;
    this.settle();
  }

  turn(): void {
    if (this.recording || this.taking) {
      return;
    }
    this.front = !this.front;
    this.zoom = 1;
    this.settle();
  }

  setZoom(z: number): void {
    const most = this.mode === Mode.VIDEO ? this.realZoom : this.most;
    this.zoom = Math.min(Math.max(z, 1), most);
    if (this.realZoom > 1 && this.session) {
      try {
        this.session.setZoomRatio(Math.min(this.zoom, this.realZoom));
      } catch (e) {
        console.error('camera: zoom: ' + why(e));
      }
    }
  }

  /* How much the page itself has to enlarge the picture, beyond what the camera does. */
  beyond(): number {
    return Math.max(1, this.zoom / this.realZoom);
  }

  canZoom(): boolean {
    return this.mode === Mode.PHOTO || this.realZoom > 1;
  }

  setFlash(m: camera.FlashMode): void {
    this.flash = m;
    try {
      this.session?.setFlashMode(m);
    } catch (e) {
      console.error('camera: flash: ' + why(e));
    }
  }

  /* x and y from 0 to 1, in the picture as the camera's sensor lies. */
  focusAt(x: number, y: number): void {
    try {
      this.session?.setFocusPoint({ x: x, y: y });
      this.session?.setMeteringPoint({ x: x, y: y });
    } catch (e) {
      console.error('camera: focus: ' + why(e));
    }
  }

  touchFeel(ms: number): void {
    vibrator.startVibration({ type: 'time', duration: ms }, { id: 0, usage: 'touch' }).catch(() => {});
  }

  private wish(): string {
    return this.shown && this.surface ? `${this.surface} ${this.front} ${this.mode} ${this.mode === Mode.VIDEO || this.shape === Frame.WIDE} ${this.round}` : '';
  }

  private async settle(): Promise<void> {
    if (this.busy) {
      return;
    }
    this.busy = true;
    let tries = 0;
    while (this.have !== this.wish()) {
      const wish = this.wish();
      await this.close();
      this.have = '';
      if (!wish) {
        continue;
      }
      try {
        await this.open();
        this.have = wish;
        this.trouble = '';
        tries = 0;
      } catch (e) {
        console.error('camera: cannot open: ' + why(e));
        await this.close();
        this.trouble = 'The camera is not available';
        tries++;
        await pause(Math.min(500 * tries, 4000));
      }
    }
    this.busy = false;
  }

  private async allowed(): Promise<void> {
    const access = abilityAccessCtrl.createAtManager();
    const me = this.context!.applicationInfo.accessTokenId;
    const missing = ASKED.filter((p) => access.checkAccessTokenSync(me, p) !== abilityAccessCtrl.GrantStatus.PERMISSION_GRANTED);
    if (missing.length > 0) {
      await access.requestPermissionsFromUser(this.context!, missing);
    }
    if (access.checkAccessTokenSync(me, NEEDED[0]) !== abilityAccessCtrl.GrantStatus.PERMISSION_GRANTED) {
      throw new Error('not allowed to use the camera');
    }
  }

  private pick<T extends camera.Profile>(list: T[], ratio: number, widest: number): T {
    const fits = list.filter((p) => Math.abs(p.size.width / p.size.height - ratio) < 0.02 && p.size.width <= widest);
    if (fits.length === 0) {
      throw new Error('the camera has no picture of this shape');
    }
    return fits.sort((a, b) => b.size.width - a.size.width)[0];
  }

  private async open(): Promise<void> {
    await this.allowed();
    if (!this.manager) {
      this.manager = camera.getCameraManager(this.context!);
    }
    const m = this.manager;
    const all = m.getSupportedCameras();
    const place = this.front ? camera.CameraPosition.CAMERA_POSITION_FRONT : camera.CameraPosition.CAMERA_POSITION_BACK;
    const device = all.find((c) => c.cameraPosition === place) ?? all[0];
    if (!device) {
      throw new Error('there is no camera');
    }
    const film = this.mode === Mode.VIDEO;
    const scene = film ? camera.SceneMode.NORMAL_VIDEO : camera.SceneMode.NORMAL_PHOTO;
    const can = m.getSupportedOutputCapability(device, scene);
    const ratio = film || this.shape === Frame.WIDE ? 16 / 9 : 4 / 3;
    const views = can.previewProfiles.filter((p) => p.format === camera.CameraFormat.CAMERA_FORMAT_YUV_420_SP);

    this.input = m.createCameraInput(device);
    await this.input.open();
    const s: camera.PhotoSession | camera.VideoSession = film ? m.createSession<camera.VideoSession>(scene) : m.createSession<camera.PhotoSession>(scene);
    this.session = s;
    s.on('error', (e: BusinessError) => {
      console.error('camera: session: ' + why(e));
      this.again();
    });
    s.beginConfig();
    s.addInput(this.input);
    this.preview = m.createPreviewOutput(this.pick(views, ratio, 1920), this.surface);
    this.preview.on('frameStart', () => { this.live = true; });
    s.addOutput(this.preview);
    if (film) {
      const profile = this.pick(can.videoProfiles, ratio, FILM_WIDTH);
      this.video = m.createVideoOutput(profile, await this.prepareFilm(profile));
      s.addOutput(this.video);
    } else {
      this.photo = m.createPhotoOutput(this.pick(can.photoProfiles, ratio, 8192));
      this.photo.on('photoAvailable', (e: BusinessError, p: camera.Photo) => { this.arrived(e, p); });
      this.photo.on('error', (e: BusinessError) => {
        console.error('camera: photo: ' + why(e));
        this.taking = false;
      });
      s.addOutput(this.photo);
    }
    await s.commitConfig();
    await s.start();
    this.abilities(s);
  }

  /* What this camera can do beyond taking pictures. Nothing is offered that it cannot. */
  private abilities(s: camera.PhotoSession | camera.VideoSession): void {
    this.realZoom = 1;
    this.flashes = false;
    this.focuses = false;
    try {
      const range = s.getZoomRatioRange();
      if (range && range.length > 1) {
        this.realZoom = Math.max(1, range[range.length - 1]);
      }
    } catch (e) {
      console.info('camera: no zoom of its own');
    }
    try {
      this.flashes = s.hasFlash();
      if (this.flashes) {
        s.setFlashMode(this.flash);
      }
    } catch (e) {
      console.info('camera: no light');
    }
    try {
      if (s.isFocusModeSupported(camera.FocusMode.FOCUS_MODE_CONTINUOUS_AUTO)) {
        s.setFocusMode(camera.FocusMode.FOCUS_MODE_CONTINUOUS_AUTO);
      }
      this.focuses = s.isFocusModeSupported(camera.FocusMode.FOCUS_MODE_AUTO);
    } catch (e) {
      console.info('camera: no focus to set');
    }
  }

  private again(): void {
    this.round++;
    this.settle();
  }

  private async quietly(step: Promise<void> | undefined): Promise<void> {
    try {
      await step;
    } catch (e) {
      console.warn('camera: closing: ' + why(e));
    }
  }

  private async close(): Promise<void> {
    for (let i = 0; this.taking && i < 30; i++) {         // a photo that was just taken still arrives
      await pause(100);
    }
    this.live = false;
    this.taking = false;
    await this.quietly(this.session?.stop());
    await this.quietly(this.preview?.release());
    await this.quietly(this.photo?.release());
    await this.quietly(this.video?.release());
    await this.quietly(this.input?.close());
    await this.quietly(this.session?.release());
    this.preview = null, this.photo = null, this.video = null, this.input = null, this.session = null;
    await this.dropFilm();
  }

  // ---- photos

  async shoot(): Promise<void> {
    if (!this.photo || !this.live || this.taking) {
      return;
    }
    this.taking = true;
    this.asked = { beyond: this.beyond(), square: this.shape === Frame.SQUARE, flip: this.front && this.mirror };
    this.touchFeel(15);
    let rotation = camera.ImageRotation.ROTATION_0;
    try {
      rotation = this.photo.getPhotoRotation(0);
    } catch (e) {
      console.info('camera: the photo is not turned');
    }
    try {
      await this.photo.capture({ quality: camera.QualityLevel.QUALITY_LEVEL_HIGH, rotation: rotation });
    } catch (e) {
      console.error('camera: take a photo: ' + why(e));
      this.taking = false;
    }
  }

  private async arrived(e: BusinessError, p: camera.Photo): Promise<void> {
    const beyond = this.asked.beyond, square = this.asked.square, flip = this.asked.flip;
    try {
      if ((e && e.code) || !p || !p.main) {
        throw new Error('no picture came: ' + (e ? why(e) : ''));
      }
      const part = await p.main.getComponent(image.ComponentType.JPEG);
      let jpeg = part.byteBuffer.slice(0);
      await p.release();
      this.taking = false;
      if (beyond > 1.01 || square || flip) {
        jpeg = await this.trim(jpeg, beyond, square, flip);
      }
      await this.keep(jpeg);
      await this.small(image.createImageSource(jpeg));
    } catch (x) {
      console.error('camera: keep a photo: ' + why(x));
      this.taking = false;
    }
  }

  /* The part of the photo that was seen. */
  private async trim(jpeg: ArrayBuffer, beyond: number, square: boolean, flip: boolean): Promise<ArrayBuffer> {
    const source = image.createImageSource(jpeg);
    const map = await source.createPixelMap({ editable: true });
    const size = map.getImageInfoSync().size;
    let w = size.width / beyond, h = size.height / beyond;
    if (square) {
      w = h = Math.min(w, h);
    }
    w = Math.floor(w / 2) * 2, h = Math.floor(h / 2) * 2;
    if (w !== size.width || h !== size.height) {
      await map.crop({ x: Math.floor((size.width - w) / 2), y: Math.floor((size.height - h) / 2), size: { width: w, height: h } });
    }
    if (flip) {
      await map.flip(true, false);
    }
    const packer = image.createImagePacker();
    const out = await packer.packToData(map, { format: 'image/jpeg', quality: 95 });
    await packer.release();
    await map.release();
    await source.release();
    return out;
  }

  private async keep(jpeg: ArrayBuffer): Promise<void> {
    const library = photoAccessHelper.getPhotoAccessHelper(this.context!);
    const uri = await library.createAsset(photoAccessHelper.PhotoType.IMAGE, 'jpg');
    const f = await fs.open(uri, fs.OpenMode.READ_WRITE);
    try {
      await fs.write(f.fd, jpeg);
      await fs.fsync(f.fd);
    } finally {
      await fs.close(f);
      await library.release();
    }
  }

  private async small(source: image.ImageSource): Promise<void> {
    const size = source.getImageInfoSync().size, by = 160 / Math.min(size.width, size.height);
    this.last = await source.createPixelMap({ desiredSize: { width: Math.round(size.width * by), height: Math.round(size.height * by) } });
    await source.release();
  }

  async readLast(): Promise<void> {
    try {
      const library = photoAccessHelper.getPhotoAccessHelper(this.context!);
      const order = new dataSharePredicates.DataSharePredicates();
      order.orderByDesc(photoAccessHelper.PhotoKeys.DATE_ADDED).limit(1, 0);
      const found = await library.getAssets({ fetchColumns: [], predicates: order });
      this.last = found.getCount() > 0 ? await (await found.getFirstObject()).getThumbnail({ width: 160, height: 160 }) : null;
      found.close();
      await library.release();
    } catch (e) {
      console.error('camera: the last photo: ' + why(e));
    }
  }

  openPhotos(): void {
    if (this.recording) {
      return;
    }
    const want: Want = { bundleName: 'com.ohos.photos', abilityName: 'com.ohos.photos.MainAbility' };
    this.context?.startAbility(want).catch((e: BusinessError) => console.error('camera: photos: ' + why(e)));
  }

  // ---- videos

  /* A video goes to a file of the app first and into the library once it is whole, so that nothing broken gets there. */
  private filmPath(): string {
    return this.context!.cacheDir + '/film.mp4';
  }

  private async prepareFilm(p: camera.VideoProfile): Promise<string> {
    const r = await media.createAVRecorder();
    this.recorder = r;
    r.on('error', (e: BusinessError) => {
      console.error('camera: recorder: ' + why(e));
      this.filmEnded();
      this.again();
    });
    this.film = await fs.open(this.filmPath(), fs.OpenMode.READ_WRITE | fs.OpenMode.CREATE | fs.OpenMode.TRUNC);
    const access = abilityAccessCtrl.createAtManager();
    const sound = access.checkAccessTokenSync(this.context!.applicationInfo.accessTokenId, 'ohos.permission.MICROPHONE') === abilityAccessCtrl.GrantStatus.PERMISSION_GRANTED;
    const profile: media.AVRecorderProfile = {
      fileFormat: media.ContainerFormatType.CFT_MPEG_4,
      videoCodec: media.CodecMimeType.VIDEO_AVC,
      videoBitrate: p.size.width * p.size.height * 8,
      videoFrameWidth: p.size.width,
      videoFrameHeight: p.size.height,
      videoFrameRate: Math.min(30, p.frameRateRange.max)
    };
    if (sound) {
      profile.audioCodec = media.CodecMimeType.AUDIO_AAC, profile.audioBitrate = 128000, profile.audioChannels = 2, profile.audioSampleRate = 48000;
    }
    const config: media.AVRecorderConfig = { videoSourceType: media.VideoSourceType.VIDEO_SOURCE_TYPE_SURFACE_YUV, profile: profile, url: 'fd://' + this.film.fd, rotation: this.front ? 270 : 90 };
    if (sound) {
      config.audioSourceType = media.AudioSourceType.AUDIO_SOURCE_TYPE_MIC;
    }
    await r.prepare(config);
    return await r.getInputSurface();
  }

  private async dropFilm(): Promise<void> {
    await this.quietly(this.recorder?.release());
    this.recorder = null;
    if (this.film) {
      const f = this.film;
      this.film = null;
      await this.quietly(fs.close(f));
    }
  }

  async startFilm(): Promise<void> {
    if (!this.recorder || !this.video || !this.live || this.recording) {
      return;
    }
    this.recording = true;
    this.seconds = 0;
    this.touchFeel(15);
    try {
      await this.video.start();
      await this.recorder.start();
      const began = Date.now();
      this.clock = setInterval(() => { this.seconds = Math.floor((Date.now() - began) / 1000); }, 250);
    } catch (e) {
      console.error('camera: start a video: ' + why(e));
      this.filmEnded();
      this.again();
    }
  }

  private filmEnded(): void {
    clearInterval(this.clock);
    this.clock = -1;
    this.recording = false;
  }

  async stopFilm(): Promise<void> {
    if (!this.recording || !this.recorder || this.clock < 0) {
      return;
    }
    this.filmEnded();
    this.touchFeel(25);
    try {
      await this.recorder.stop();
      await this.quietly(this.video?.stop());
      await this.dropFilm();
      const library = photoAccessHelper.getPhotoAccessHelper(this.context!);
      const uri = await library.createAsset(photoAccessHelper.PhotoType.VIDEO, 'mp4');
      const f = await fs.open(uri, fs.OpenMode.READ_WRITE);
      try {
        await fs.copyFile(this.filmPath(), f.fd);
      } finally {
        await fs.close(f);
        await library.release();
      }
    } catch (e) {
      console.error('camera: keep a video: ' + why(e));
    }
    this.again();
    this.readLast();
  }
}

export const engine: Engine = new Engine();
