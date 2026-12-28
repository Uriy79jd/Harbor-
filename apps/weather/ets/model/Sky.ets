/* From a forecast to the values that native/sky.h describes. */
import { Day, Forecast } from './Forecast';

/** What libweathersky.so gives. */
export interface SkyScreen {
  show: (values: number[], seconds: number) => void;
  ledge: (top: number, left: number, right: number, calm: number) => void;
  run: (yes: boolean) => void;
  about: () => string;
}

export interface Scene {
  name: string;
  values: number[];
}

//                                      cloud rain snow fog thunder wind sun moon
const sceneOf = (name: string, values: number[]): Scene => ({ name: name, values: values });
/** To look at, whatever the weather is. */
export const SCENES: Scene[] = [
  sceneOf('Sunny', [0.32, 0, 0, 0, 0, 0.2, 0.8, 0.5]),
  sceneOf('Clouds', [0.6, 0, 0, 0, 0, 0.35, 0.7, 0.5]),
  sceneOf('Sunset', [0.45, 0, 0, 0, 0, 0.2, 0.02, 0.5]),
  sceneOf('Night', [0.2, 0, 0, 0, 0, 0.15, -0.8, 0.36]),
  sceneOf('Rain', [0.92, 0.65, 0, 0, 0, 0.3, 0.6, 0.5]),
  sceneOf('Storm', [1, 1, 0, 0, 1, 0.5, 0.4, 0.5]),
  sceneOf('Snow', [0.85, 0, 0.75, 0, 0, 0.2, 0.6, 0.5]),
  sceneOf('Fog', [0.6, 0, 0, 0.9, 0, 0.2, 0.6, 0.5])
];

/** How high the sun stands, from -1 to 1. It follows the day's own sunrise and sunset. */
export function sunAt(now: number, d: Day): number {
  if (now >= d.rise && now <= d.set) {
    return Math.sin(Math.PI * (now - d.rise) / Math.max(1, d.set - d.rise));
  }
  const night: number = Math.max(3600, 86400 - (d.set - d.rise));
  const since: number = now > d.set ? now - d.set : now + night - d.rise;
  return -Math.sin(Math.PI * Math.max(0, Math.min(1, since / night)));
}

/** The moon's age as a part of its month: 0 new, 0.5 full. */
export function moonAt(now: number): number {
  const m: number = (now - 947182440) / (29.530588 * 86400);
  return m - Math.floor(m);
}

export function sayMoon(age: number): string {
  return ['New moon', 'Waxing crescent', 'First quarter', 'Waxing gibbous', 'Full moon', 'Waning gibbous', 'Last quarter', 'Waning crescent'][Math.floor(age * 8 + 0.5) % 8];
}

export function skyOf(f: Forecast): number[] {
  const now: number = Date.now() / 1000;
  const c: number = f.code;
  const amount = (m: [number, number][]): number => m.find((x: [number, number]) => x[0] === c)?.[1] ?? 0;
  const rain: number = amount([[51, 0.16], [53, 0.26], [55, 0.36], [56, 0.25], [57, 0.35], [61, 0.36], [63, 0.62], [65, 1], [66, 0.4], [67, 0.75], [80, 0.4], [81, 0.66], [82, 1], [95, 0.8], [96, 0.9], [97, 1], [99, 1]]);
  const snow: number = amount([[71, 0.35], [73, 0.65], [75, 1], [77, 0.4], [85, 0.5], [86, 1]]);
  const fog: number = amount([[45, 0.78], [48, 0.9]]);
  const storm: number = amount([[95, 0.7], [96, 0.85], [97, 1], [99, 1]]);
  // the words and the picture must agree, so the code has the last say about the clouds
  let cloud: number = 0.22 + 0.6 * Math.max(0, Math.min(1, f.cloud / 100));
  if (c === 0) {
    cloud = Math.min(cloud, 0.3);
  } else if (c === 1) {
    cloud = Math.min(cloud, 0.42);
  } else if (c === 2) {
    cloud = Math.max(0.5, Math.min(cloud, 0.64));
  } else if (c === 3) {
    cloud = Math.max(cloud, 0.8);
  } else if (rain > 0 || snow > 0) {
    cloud = 0.84 + 0.16 * Math.max(rain, snow);
  } else {
    cloud = 0.6;
  }
  const strength: number = Math.min(1, 0.1 + f.wind / 60);
  const wind: number = -Math.sin(f.windFrom * Math.PI / 180) < 0 ? -strength : strength;
  let d: Day = f.days[f.today];
  for (const x of f.days) {
    if (x.time <= now) {
      d = x;
    }
  }
  return [cloud, rain, snow, fog, storm, wind, sunAt(now, d), moonAt(now)];
}
