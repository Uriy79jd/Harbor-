/* What a widget is told. A widget's page cannot use the app's own code for much, so it gets finished words. */
import formBindingData from '@ohos.app.form.formBindingData';
import { clock, degrees, Forecast, Hour, hoursFrom, iconOf, Place, sayAir, sayCode } from './Forecast';

interface Shown {
  city: string;
  temp: string;
  range: string;
  words: string;
  icon: string;
  above: string;
  below: string;
  times: string[];
  temps: string[];
  icons: string[];
}

export function formData(p: Place | undefined, f: Forecast | undefined, fahrenheit: boolean): formBindingData.FormBindingData {
  const s: Shown = { city: p?.name ?? 'Weather', temp: '--°', range: '', words: '', icon: 'partly', above: '#3B79E6', below: '#7DB9FA', times: [], temps: [], icons: [] };
  if (f) {
    const hours: Hour[] = hoursFrom(f);
    const now: Hour = hours[0];
    const temp: number = Date.now() / 1000 - f.fetched < 5400 ? f.temp : now.temp;
    const code: number = Date.now() / 1000 - f.fetched < 5400 ? f.code : now.code;
    s.temp = degrees(temp, fahrenheit);
    s.range = `${degrees(f.days[f.today].high, fahrenheit)}/${degrees(f.days[f.today].low, fahrenheit)}`;
    s.words = sayCode(code, now.day);
    if (f.air >= 0) {
      s.words += ` | ${sayAir(f.air, true)} AQ`;
    }
    s.icon = iconOf(code, now.day);
    const wet: boolean = code >= 45;
    s.above = now.day ? (wet ? '#5B7089' : code === 3 ? '#5F87B5' : '#3B79E6') : (wet ? '#1B2433' : '#0E1840');
    s.below = now.day ? (wet ? '#8DA2BA' : code === 3 ? '#9BB9D8' : '#7DB9FA') : (wet ? '#37465C' : '#31478A');
    hours.slice(0, 6).forEach((h: Hour, i: number) => {
      s.times.push(i === 0 ? 'Now' : clock(h.time, f.offset, true));
      s.temps.push(i === 0 ? s.temp : degrees(h.temp, fahrenheit));
      s.icons.push(i === 0 ? s.icon : iconOf(h.code, h.day));
    });
  }
  return formBindingData.createFormBindingData(s);
}
