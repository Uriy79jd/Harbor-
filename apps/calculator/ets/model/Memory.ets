/* The history and the angle unit, kept from one start to the next. */
import { preferences } from '@kit.ArkData';
import { Context } from '@kit.AbilityKit';
import { Sum } from './Keys';

const MOST = 100;

export class Memory {
  history: Sum[] = [];                   // the newest first
  degrees: boolean = true;
  private store: preferences.Preferences | undefined = undefined;

  open(context: Context): void {
    try {
      this.store = preferences.getPreferencesSync(context, { name: 'calculator' });
      this.degrees = this.store.getSync('degrees', true) as boolean;
      this.history = JSON.parse(this.store.getSync('history', '[]') as string) as Sum[];
    } catch (e) {
      console.error(`calculator: nothing remembered: ${JSON.stringify(e)}`);
    }
  }

  add(entry: Sum): void {
    this.history = [entry].concat(this.history).slice(0, MOST);
    this.keep();
  }

  clear(): void {
    this.history = [];
    this.keep();
  }

  keep(): void {
    try {
      this.store?.putSync('degrees', this.degrees);
      this.store?.putSync('history', JSON.stringify(this.history));
      this.store?.flush().catch(() => {});
    } catch (e) {
      console.error(`calculator: not kept: ${JSON.stringify(e)}`);
    }
  }
}
