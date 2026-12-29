/* Everything that reads or changes the system. Much of it is for system apps only and not in the public SDK's descriptions, hence the loose types.
 * Nothing here throws: a thing that the system refuses reads as its default, and a change that is refused answers false. */
// @ts-nocheck
import settings from '@ohos.settings'
import brightness from '@ohos.brightness'
import uiAppearance from '@ohos.uiAppearance'
import audio from '@ohos.multimedia.audio'
import notificationManager from '@ohos.notificationManager'
import bundleManager from '@ohos.bundle.bundleManager'
import bundleResourceManager from '@ohos.bundle.bundleResourceManager'
import installer from '@ohos.bundle.installer'
import appManager from '@ohos.app.ability.appManager'
import storageStatistics from '@ohos.file.storageStatistics'
import batteryInfo from '@ohos.batteryInfo'
import power from '@ohos.power'
import systemDateTime from '@ohos.systemDateTime'
import i18n from '@ohos.i18n'
import access from '@ohos.bluetooth.access'
import bond from '@ohos.bluetooth.connection'
import ble from '@ohos.bluetooth.ble'
import connection from '@ohos.net.connection'
import config from '@ohos.accessibility.config'
import deviceInfo from '@ohos.deviceInfo'
import { opening } from './Stock'
import parameter from '@ohos.systemParameterEnhance'

const TAG = 'HarborSettings'
let context: any

export function hold(c: any): void { context = c }

function no(what: string, e: any): void { console.error(`${TAG} ${what}: ${e?.code} ${e?.message}`) }
function get<T>(what: string, f: () => T, other: T): T { try { const v = f(); return v ?? other } catch (e) { no(what, e); return other } }
async function ask<T>(what: string, f: () => Promise<T>, other: T): Promise<T> { try { const v = await f(); return v ?? other } catch (e) { no(what, e); return other } }
async function set(what: string, f: () => any): Promise<boolean> { try { await f(); return true } catch (e) { no(what, e); return false } }

export function param(name: string, other: string): string { return get(name, () => parameter.getSync(name, other), other) }
export function value(key: string, other: string, domain?: string): string {
  return get(key, () => domain ? settings.getValueSync(context, key, other, domain) : settings.getValueSync(context, key, other), other)
}
export function setValue(key: string, v: string, domain?: string): boolean {
  return get(key, () => domain ? settings.setValueSync(context, key, v, domain) : settings.setValueSync(context, key, v), false)
}

export const DEVELOPER = param('const.security.developermode.state', 'false') === 'true'

/* One of OpenHarmony's own pages, and other apps. */
export function openStock(uri: string): Promise<boolean> {
  opening()
  return set(uri, () => context.startAbility({ bundleName: 'com.ohos.settings', moduleName: 'phone', abilityName: 'com.ohos.settings.StockAbility', uri: uri }))
}
export function openPermissions(bundle: string): Promise<boolean> {
  return set('permissions', () => context.startAbility({ bundleName: 'com.ohos.permissionmanager', abilityName: 'com.ohos.permissionmanager.MainAbility', parameters: { bundleName: bundle } }))
}
export function openApp(bundle: string): Promise<boolean> {
  return set('open', () => context.startAbility({ bundleName: bundle, abilityName: mainAbility(bundle) }))
}
function mainAbility(bundle: string): string {
  const info = bundleManager.getBundleInfoSync(bundle, bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_HAP_MODULE)
  return (info.hapModulesInfo.find(m => m.type === bundleManager.ModuleType.ENTRY) ?? info.hapModulesInfo[0]).mainElementName
}

/* Navigation. The setting is the stock one: '0' is the bar with three buttons, '1' is gestures. */
export function navigationButtons(): boolean { return value('floatingNavigation', '1', settings.domainName.USER_PROPERTY) === '0' }
export function setNavigationButtons(on: boolean): boolean {
  if (on) setValue('floating_navigation_ball', '0', settings.domainName.USER_PROPERTY)
  return setValue('floatingNavigation', on ? '0' : '1', settings.domainName.USER_PROPERTY)
}

/* Display */
export function isDark(): boolean { return get('dark', () => uiAppearance.getDarkMode() === uiAppearance.DarkMode.ALWAYS_DARK, false) }
export function setDark(on: boolean): Promise<boolean> { return set('dark', () => uiAppearance.setDarkMode(on ? uiAppearance.DarkMode.ALWAYS_DARK : uiAppearance.DarkMode.ALWAYS_LIGHT)) }
export const LIGHT_LOW = Number(param('const.display.brightness.min', '5')) || 5
export const LIGHT_HIGH = Number(param('const.display.brightness.max', '255')) || 255
export function light(): number { return Number(value('settings.display.screen_brightness_status', '102')) || 102 }
export function setLight(v: number): void { get('brightness', () => { brightness.setValue(Math.round(v)); return true }, false) }
export function fontScale(): number { return get('text size', () => uiAppearance.getFontScale(), 1) }
export function setFontScale(v: number): Promise<boolean> { return set('text size', () => uiAppearance.setFontScale(v)) }
export function fontWeight(): number { return get('bold', () => uiAppearance.getFontWeightScale(), 1) }
export function setFontWeight(v: number): Promise<boolean> { return set('bold', () => uiAppearance.setFontWeightScale(v)) }
export function sleepAfter(): number { return Number(value('settings.display.screen_off_timeout', '30000')) || 30000 }
export function setSleepAfter(ms: number): boolean { return setValue('settings.display.screen_off_timeout', `${ms}`) }

/* Sound */
export interface Loud { kind: number; now: number; most: number; least: number }
function volumes(): Promise<any> { return audio.getAudioManager().getVolumeManager().getVolumeGroupManager(audio.DEFAULT_VOLUME_GROUP_ID) }
export function loudness(kinds: number[]): Promise<Loud[]> {
  return ask('volume', async () => {
    const m = await volumes()
    return kinds.map(k => ({ kind: k, now: m.getVolumeSync(k), most: m.getMaxVolumeSync(k), least: m.getMinVolumeSync(k) }))
  }, [])
}
export function setLoudness(kind: number, v: number): Promise<boolean> { return set('volume', async () => (await volumes()).setVolume(kind, Math.round(v))) }
export function ringer(): Promise<number> { return ask('ringer', async () => (await volumes()).getRingerModeSync(), 2) }
export function setRinger(mode: number): Promise<boolean> { return set('ringer', async () => (await volumes()).setRingerMode(mode)) }

/* Apps */
export interface App { bundle: string; label: string; icon: string; version: string; system: boolean; removable: boolean; uid: number; launches: boolean }
export function apps(): Promise<App[]> {
  return ask('apps', async () => {
    const F = bundleManager.BundleFlag, R = bundleResourceManager.ResourceFlag
    const [infos, looks] = await Promise.all([
      bundleManager.getAllBundleInfo(F.GET_BUNDLE_INFO_WITH_APPLICATION | F.GET_BUNDLE_INFO_WITH_HAP_MODULE | F.GET_BUNDLE_INFO_WITH_ABILITY | F.GET_BUNDLE_INFO_WITH_SKILL),
      ask('icons', () => bundleResourceManager.getAllBundleResourceInfo(R.GET_RESOURCE_INFO_ALL), [])])
    const look = new Map<string, any>()
    looks.forEach(l => { if (!look.has(l.bundleName)) look.set(l.bundleName, l) })
    return infos.map(i => ({
      bundle: i.name, label: look.get(i.name)?.label || i.name, icon: look.get(i.name)?.icon ?? '', version: i.versionName, system: i.appInfo.systemApp,
      removable: i.appInfo.removable, uid: i.appInfo.uid,
      launches: (i.hapModulesInfo ?? []).some(m => (m.abilitiesInfo ?? []).some(a => (a.skills ?? []).some(s => (s.actions ?? []).includes('action.system.home') || (s.actions ?? []).includes('ohos.want.action.home'))))
    })).sort((a, b) => a.label.localeCompare(b.label))
  }, [])
}
export interface Size { app: number; cache: number; data: number }
export function sizeOf(bundle: string): Promise<Size> {
  return ask('size', async () => { const s = await storageStatistics.getBundleStats(bundle); return { app: s.appSize, cache: s.cacheSize, data: s.dataSize } }, { app: 0, cache: 0, data: 0 })
}
export function notifies(a: App): Promise<boolean> { return ask('notifications', () => notificationManager.isNotificationEnabled({ bundle: a.bundle, uid: a.uid }), false) }
export function setNotifies(a: App, on: boolean): Promise<boolean> { return set('notifications', () => notificationManager.setNotificationEnable({ bundle: a.bundle, uid: a.uid }, on)) }
export function stopApp(bundle: string): Promise<boolean> { return set('stop', () => appManager.killProcessesByBundleName(bundle)) }
export function clearCache(bundle: string): Promise<boolean> { return set('cache', () => bundleManager.cleanBundleCacheFiles(bundle)) }
export function clearData(bundle: string): Promise<boolean> { return set('data', () => appManager.clearUpApplicationData(bundle)) }
export function uninstall(bundle: string): Promise<boolean> { return set('uninstall', async () => (await installer.getBundleInstaller()).uninstall(bundle)) }

/* Storage and battery */
export interface Space { total: number; free: number; apps: number; pictures: number; videos: number; sounds: number; files: number }
export function space(): Promise<Space> {
  return ask('storage', async () => {
    const [total, free, u] = await Promise.all([storageStatistics.getTotalSize(), storageStatistics.getFreeSize(), ask('files', () => storageStatistics.getUserStorageStats(), {})])
    return { total: total, free: free, apps: u.app ?? 0, pictures: u.image ?? 0, videos: u.video ?? 0, sounds: u.audio ?? 0, files: u.file ?? 0 }
  }, { total: 0, free: 0, apps: 0, pictures: 0, videos: 0, sounds: 0, files: 0 })
}
export function charge(): number { return get('battery', () => batteryInfo.batterySOC, 0) }
export function charging(): boolean { return get('battery', () => batteryInfo.pluggedType !== batteryInfo.BatteryPluggedType.NONE, false) }
export function saving(): boolean { return get('power', () => power.getPowerMode() === 601, false) }
export function setSaving(on: boolean): Promise<boolean> { return set('power', () => power.setPowerMode(on ? 601 : 600)) }

/* Time and language */
export function is24(): boolean { return get('clock', () => i18n.System.is24HourClock(), false) }
export function set24(on: boolean): boolean { setValue('settings.date.time_format', on ? '24' : '12'); return get('clock', () => { i18n.System.set24HourClock(on); return true }, false) }
export function zone(): string { return get('time zone', () => systemDateTime.getTimezoneSync(), 'UTC') }
export function setZone(id: string): Promise<boolean> { return set('time zone', () => systemDateTime.setTimezone(id)) }
export interface Choice { id: string; name: string; note: string }
export function zones(): Choice[] {
  return get('time zones', () => i18n.TimeZone.getAvailableIDs().filter(z => z.includes('/')).map(z => {
    const minutes = Math.round(i18n.getTimeZone(z).getOffset(Date.now()) / 60000), m = Math.abs(minutes)
    return { id: z, name: z.split('/').slice(1).join(', ').replace(/_/g, ' '), note: `UTC${minutes < 0 ? '−' : '+'}${Math.floor(m / 60)}${m % 60 ? ':' + `${m % 60}`.padStart(2, '0') : ''}` }
  }).sort((a, b) => a.name.localeCompare(b.name)), [])
}
export function language(): string { return get('language', () => i18n.System.getSystemLanguage(), 'en') }
export function languages(): Choice[] {
  return get('languages', () => i18n.System.getSystemLanguages().map(l => ({ id: l, name: i18n.System.getDisplayLanguage(l, l, true), note: i18n.System.getDisplayLanguage(l, language(), true) })), [])
}
export function setLanguage(id: string): boolean { return get('language', () => { i18n.System.setSystemLanguage(id); return true }, false) }
export function region(): string { return get('region', () => i18n.System.getSystemRegion(), 'US') }
export function regionName(id: string): string { return get('region', () => i18n.System.getDisplayCountry(id, language(), true), id) || id }
/* 'en-GB' is the list's 'en-Latn-US': the script counts only where both name one, as Chinese does. */
export function sameLanguage(a: string, b: string): boolean {
  const script = (l: string): string => l.split('-').find((p, i) => i > 0 && p.length === 4) ?? ''
  return a.split('-')[0] === b.split('-')[0] && (!script(a) || !script(b) || script(a) === script(b))
}
export function regions(): Choice[] {
  return get('regions', () => i18n.System.getSystemCountries(language()).map(c => ({ id: c, name: i18n.System.getDisplayCountry(c, language(), true), note: c })).sort((a, b) => a.name.localeCompare(b.name)), [])
}
export function setRegion(id: string): boolean { return get('region', () => { i18n.System.setSystemRegion(id); return true }, false) }

/* Internet */
export interface Net { online: boolean; address: string; dns: string }
export function net(): Promise<Net> {
  return ask('network', async () => {
    if (!connection.hasDefaultNetSync()) return { online: false, address: '', dns: '' }
    const p = await connection.getConnectionProperties(await connection.getDefaultNet())
    return { online: true, address: p.linkAddresses.map(a => a.address.address).filter(a => a.includes('.')).join(', '), dns: p.dnses.map(d => d.address).join(', ') }
  }, { online: false, address: '', dns: '' })
}

/* Bluetooth: iOS gives an app low-energy devices only, so the search is for those. */
export interface Near { id: string; name: string; strength: number }
export function radioOn(): boolean { return get('bluetooth', () => access.getState() === access.BluetoothState.STATE_ON, false) }
export function setRadio(on: boolean): boolean { return get('bluetooth', () => { on ? access.enableBluetooth() : access.disableBluetooth(); return true }, false) }
export function onRadio(f: () => void): void { get('bluetooth', () => { access.on('stateChange', f); return true }, false) }
export function radioName(): string { return get('bluetooth name', () => bond.getLocalName(), '') }
let found: any
export function look(f: (d: Near[]) => void): boolean {
  stopLooking()
  return get('search', () => {
    found = (list: any[]) => f(list.map(r => ({ id: r.deviceId, name: r.deviceName, strength: r.rssi })))
    ble.on('BLEDeviceFind', found)
    ble.startBLEScan(null, { interval: 0, dutyMode: ble.ScanDuty.SCAN_MODE_BALANCED })
    return true
  }, false)
}
export function stopLooking(): void {
  if (!found) return
  get('search', () => { ble.stopBLEScan(); ble.off('BLEDeviceFind', found); return true }, false)
  found = undefined
}

/* Accessibility: 'highContrastText', 'invertColor', 'animationOff', 'audioMono' ... */
export function aid(name: string): Promise<boolean> { return ask(name, () => config[name].get(), false) }
export function setAid(name: string, on: boolean): Promise<boolean> { return set(name, () => config[name].set(on)) }

/* About */
export interface Fact { name: string; text: string }
export function deviceName(): string { return value('settings.general.device_name', '') || deviceInfo.marketName || deviceInfo.productModel }
export function setDeviceName(name: string): boolean { get('bluetooth name', () => { bond.setLocalName(name); return true }, false); return setValue('settings.general.device_name', name) }
export function facts(): Fact[] {
  return get('about', () => [
    { name: 'Model', text: deviceInfo.productModel }, { name: 'OpenHarmony', text: deviceInfo.osFullName.replace(/^OpenHarmony[- ]/, '') }, { name: 'API version', text: `${deviceInfo.sdkApiVersion}` },
    { name: 'Security patch', text: deviceInfo.securityPatchTag }, { name: 'Build', text: deviceInfo.displayVersion.replace(/^OpenHarmony[- ]/, '') }, { name: 'Kernel', text: "Harbor's own, inside an iPhone app" },
    { name: 'Processor', text: deviceInfo.abiList }], [])
}
