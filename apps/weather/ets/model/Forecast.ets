/* The forecast of one place. It comes from Open-Meteo (open-meteo.com, CC BY 4.0), which needs no account and is asked only for a position.
 * Everything is kept in metric units and turned into what the user reads by the functions below. */
import http from '@ohos.net.http';

const FORECAST: string = 'https://api.open-meteo.com/v1/forecast';
const AIR: string = 'https://air-quality-api.open-meteo.com/v1/air-quality';
const SEARCH: string = 'https://geocoding-api.open-meteo.com/v1/search';

export interface Place {
  name: string;
  region: string;
  lat: number;
  lon: number;
}

/* ---- what the server answers ---- */
interface CurrentAnswer {
  time: number;
  temperature_2m: number;
  relative_humidity_2m: number;
  apparent_temperature: number;
  dew_point_2m: number;
  is_day: number;
  precipitation: number;
  weather_code: number;
  cloud_cover: number;
  pressure_msl: number;
  wind_speed_10m: number;
  wind_direction_10m: number;
  wind_gusts_10m: number;
  visibility: number | null;
}
interface HourlyAnswer {
  time: number[];
  temperature_2m: (number | null)[];
  weather_code: (number | null)[];
  is_day: number[];
  precipitation_probability: (number | null)[];
}
interface DailyAnswer {
  time: number[];
  weather_code: (number | null)[];
  temperature_2m_max: (number | null)[];
  temperature_2m_min: (number | null)[];
  sunrise: number[];
  sunset: number[];
  uv_index_max: (number | null)[];
  precipitation_sum: (number | null)[];
  precipitation_probability_max: (number | null)[];
}
interface ForecastAnswer {
  utc_offset_seconds: number;
  current: CurrentAnswer;
  hourly: HourlyAnswer;
  daily: DailyAnswer;
}
interface AirCurrent {
  us_aqi: number | null;
  pm2_5: number | null;
  pm10: number | null;
  ozone: number | null;
}
interface AirHourly {
  time: number[];
  us_aqi: (number | null)[];
}
interface AirAnswer {
  current: AirCurrent;
  hourly: AirHourly;
}
interface FoundPlace {
  name: string;
  latitude: number;
  longitude: number;
  country?: string;
  admin1?: string;
  timezone?: string;
}
interface FoundAnswer {
  results?: FoundPlace[];
}

/* ---- what the app keeps; plain data, so that it can be stored as text. Times are seconds since 1970, an air index of -1 is unknown ---- */
export interface Hour {
  time: number;
  temp: number;
  code: number;
  day: boolean;
  chance: number;
}
export interface Day {
  time: number;
  code: number;
  high: number;
  low: number;
  rise: number;
  set: number;
  uv: number;
  rain: number;
  chance: number;
  air: number;
}
export interface Forecast {
  fetched: number;
  offset: number;
  temp: number;
  feels: number;
  dew: number;
  humidity: number;
  code: number;
  day: boolean;
  cloud: number;
  pressure: number;
  wind: number;
  gusts: number;
  windFrom: number;
  sight: number;
  air: number;
  fine: number;
  coarse: number;
  ozone: number;
  hours: Hour[];
  days: Day[];
  today: number;
}

async function ask(url: string): Promise<string> {
  const h: http.HttpRequest = http.createHttp();
  try {
    const r: http.HttpResponse = await h.request(url, { method: http.RequestMethod.GET, expectDataType: http.HttpDataType.STRING, connectTimeout: 10000, readTimeout: 15000 });
    if (r.responseCode !== 200) {
      throw new Error(`the server answered ${r.responseCode}`);
    }
    return r.result as string;
  } finally {
    h.destroy();
  }
}

export async function fetchForecast(p: Place): Promise<Forecast> {
  const at: string = `latitude=${p.lat.toFixed(3)}&longitude=${p.lon.toFixed(3)}&timezone=auto&timeformat=unixtime&past_days=1`;
  const airText: Promise<string> = ask(`${AIR}?${at}&forecast_days=6&current=us_aqi,pm2_5,pm10,ozone&hourly=us_aqi`).catch((): string => '');
  const text: string = await ask(`${FORECAST}?${at}&forecast_days=9` +
    '&current=temperature_2m,relative_humidity_2m,apparent_temperature,dew_point_2m,is_day,precipitation,weather_code,cloud_cover,pressure_msl,' +
    'wind_speed_10m,wind_direction_10m,wind_gusts_10m,visibility&hourly=temperature_2m,weather_code,is_day,precipitation_probability' +
    '&daily=weather_code,temperature_2m_max,temperature_2m_min,sunrise,sunset,uv_index_max,precipitation_sum,precipitation_probability_max');
  return read(text, await airText);
}

/** Air is the second answer, or empty: the forecast is worth showing without it. */
export function read(text: string, airText: string): Forecast {
  const a: ForecastAnswer = JSON.parse(text) as ForecastAnswer;
  let air: AirAnswer | undefined = undefined;
  try {
    air = airText ? JSON.parse(airText) as AirAnswer : undefined;
  } catch (e) {
    console.error('Harbor weather: the air was not understood');
  }
  const now: number = a.current.time;
  const hours: Hour[] = [];
  a.hourly.time.forEach((t: number, i: number) => {
    if (t > now - 3600 && hours.length < 26) {
      hours.push({ time: t, temp: a.hourly.temperature_2m[i] ?? a.current.temperature_2m, code: a.hourly.weather_code[i] ?? 0,
        day: a.hourly.is_day[i] === 1, chance: a.hourly.precipitation_probability[i] ?? 0 });
    }
  });
  const days: Day[] = [];
  let today: number = 0;
  a.daily.time.forEach((t: number, i: number) => {
    const high: number | null = a.daily.temperature_2m_max[i];
    const low: number | null = a.daily.temperature_2m_min[i];
    if (high === null || low === null) {
      return;
    }
    if (t <= now) {
      today = days.length;
    }
    let worst: number = -1;
    air?.hourly.time.forEach((h: number, k: number) => {
      if (h >= t && h < t + 86400) {
        worst = Math.max(worst, air?.hourly.us_aqi[k] ?? -1);
      }
    });
    days.push({ time: t, code: a.daily.weather_code[i] ?? 0, high: high, low: low, rise: a.daily.sunrise[i], set: a.daily.sunset[i],
      uv: a.daily.uv_index_max[i] ?? 0, rain: a.daily.precipitation_sum[i] ?? 0, chance: a.daily.precipitation_probability_max[i] ?? 0, air: worst });
  });
  return { fetched: Math.floor(Date.now() / 1000), offset: a.utc_offset_seconds, temp: a.current.temperature_2m, feels: a.current.apparent_temperature,
    dew: a.current.dew_point_2m, humidity: a.current.relative_humidity_2m, code: a.current.weather_code, day: a.current.is_day === 1,
    cloud: a.current.cloud_cover, pressure: a.current.pressure_msl, wind: a.current.wind_speed_10m, gusts: a.current.wind_gusts_10m,
    windFrom: a.current.wind_direction_10m, sight: a.current.visibility ?? -1, air: air?.current.us_aqi ?? -1, fine: air?.current.pm2_5 ?? -1,
    coarse: air?.current.pm10 ?? -1, ozone: air?.current.ozone ?? -1, hours: hours, days: days, today: today };
}

export async function findPlaces(words: string, zone: string = ''): Promise<Place[]> {
  const a: FoundAnswer = JSON.parse(await ask(`${SEARCH}?name=${encodeURIComponent(words)}&count=12&language=en&format=json`)) as FoundAnswer;
  return (a.results ?? []).filter((r: FoundPlace) => !zone || r.timezone === zone)
    .map((r: FoundPlace): Place => ({ name: r.name, region: [r.admin1, r.country].filter((s) => s && s !== r.name).join(', '), lat: r.latitude, lon: r.longitude }));
}

/* ---- in words ---- */
export function sayCode(code: number, day: boolean = true): string {
  if (code === 0) {
    return day ? 'Sunny' : 'Clear';
  }
  const names: Map<number, string> = new Map([[1, 'Mostly clear'], [2, 'Partly cloudy'], [3, 'Cloudy'], [45, 'Fog'], [48, 'Icy fog'], [51, 'Light drizzle'],
    [53, 'Drizzle'], [55, 'Heavy drizzle'], [56, 'Icy drizzle'], [57, 'Icy drizzle'], [61, 'Light rain'], [63, 'Rain'], [65, 'Heavy rain'], [66, 'Icy rain'],
    [67, 'Icy rain'], [71, 'Light snow'], [73, 'Snow'], [75, 'Heavy snow'], [77, 'Snow grains'], [80, 'Light showers'], [81, 'Showers'],
    [82, 'Heavy showers'], [85, 'Snow showers'], [86, 'Heavy snow showers'], [95, 'Thunderstorm'], [96, 'Thunder and hail'], [97, 'Heavy thunderstorm'], [99, 'Thunder and hail']]);
  return names.get(code) ?? 'Cloudy';
}

/** The name of the picture in resources/base/media; view/Icons.ets shows it. */
export function iconOf(code: number, day: boolean = true): string {
  if (code <= 1) {
    return day ? 'sunny' : 'night';
  }
  if (code === 2) {
    return day ? 'partly' : 'partly_night';
  }
  if (code === 45 || code === 48) {
    return 'fog';
  }
  if ([56, 57, 66, 67].includes(code)) {
    return 'sleet';
  }
  if (code >= 95) {
    return 'thunder';
  }
  if ((code >= 71 && code <= 77) || code === 85 || code === 86) {
    return 'snow';
  }
  if (code >= 51 && code <= 55) {
    return 'drizzle';
  }
  if (code === 65 || code === 82) {
    return 'heavy';
  }
  return code >= 61 && code <= 81 ? 'rain' : 'cloudy';
}

export function sayAir(index: number, short: boolean = false): string {
  if (index < 0) {
    return '';
  }
  const names: string[] = short ? ['Good', 'Fair', 'Poor', 'Bad', 'Very bad', 'Severe'] : ['Good', 'Moderate', 'Poor for sensitive people', 'Unhealthy', 'Very unhealthy', 'Hazardous'];
  return names[index <= 50 ? 0 : index <= 100 ? 1 : index <= 150 ? 2 : index <= 200 ? 3 : index <= 300 ? 4 : 5];
}

export function degrees(c: number, fahrenheit: boolean): string {
  return `${Math.round(fahrenheit ? c * 9 / 5 + 32 : c) + 0}°`;
}

/** The clock at the place, whose distance from UTC is offset. */
export function clock(time: number, offset: number, short: boolean = false): string {
  const d: Date = new Date((time + offset) * 1000);
  return short ? `${d.getUTCHours()}`.padStart(2, '0') + ':00' : `${d.getUTCHours()}`.padStart(2, '0') + ':' + `${d.getUTCMinutes()}`.padStart(2, '0');
}

export function weekday(time: number, offset: number): string {
  return ['Sunday', 'Monday', 'Tuesday', 'Wednesday', 'Thursday', 'Friday', 'Saturday'][new Date((time + offset) * 1000).getUTCDay()];
}

export function shortDate(time: number, offset: number): string {
  const d: Date = new Date((time + offset) * 1000);
  return `${d.getUTCMonth() + 1}/${d.getUTCDate()}`;
}

/** How much later than the last answer it is, but never so much that the hours that were fetched run out. */
export function hoursFrom(f: Forecast): Hour[] {
  const now: number = Date.now() / 1000;
  const left: Hour[] = f.hours.filter((h: Hour) => h.time > now - 3600);
  return left.length > 3 ? left : f.hours;
}
