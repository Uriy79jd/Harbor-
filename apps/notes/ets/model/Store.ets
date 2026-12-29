/* The notes: a file each, notes/ID.json, written beside the old one and then put in its place, so that a stop halfway loses nothing. */
import fs from '@ohos.file.fs';
import util from '@ohos.util';

export interface Run { t: string; b?: boolean; i?: boolean; u?: boolean; s?: boolean; z?: number }
export interface Item { id: string; t: string; done: boolean }
export interface Note {
  id: string; title: string; text: Run[]; list: Item[]; listed: boolean;
  pinned: boolean; folder: string; colour: number; made: number; changed: number; gone: number;
}

const KEEP: number = 30 * 24 * 3600 * 1000;     // how long a deleted note can be brought back
const WAIT: number = 600;                       // typing is written down once it rests this long

export function newId(): string {
  return util.generateRandomUUID(true);
}

export function plain(n: Note): string {
  return n.text.map((p: Run) => p.t).join('');
}

/** All of it as text, to copy. */
export function whole(n: Note): string {
  const list: string = n.list.map((i: Item) => `${i.done ? '☑' : '☐'} ${i.t}`).join('\n');
  return [n.title, plain(n).trimEnd(), n.listed ? list : ''].filter((s: string) => s.length > 0).join('\n\n');
}

export function isEmpty(n: Note): boolean {
  return !n.title.trim() && !plain(n).trim() && !n.list.some((i: Item) => i.t.trim().length > 0);
}

class Store {
  private folder: string = '';
  private notes: Map<string, Note> = new Map();
  private waiting: Map<string, number> = new Map();

  open(files: string): void {
    this.folder = `${files}/notes`;
    try {
      if (!fs.accessSync(this.folder)) {
        fs.mkdirSync(this.folder);
      }
      for (const name of fs.listFileSync(this.folder)) {
        if (name.endsWith('.json')) {
          this.read(`${this.folder}/${name}`);
        }
      }
    } catch (e) {
      console.error(`Harbor notes: the folder cannot be read: ${JSON.stringify(e)}`);
    }
    this.told();
  }

  private read(path: string): void {
    try {
      const n: Note = JSON.parse(fs.readTextSync(path)) as Note;
      if (n.gone && Date.now() - n.gone > KEEP) {
        fs.unlinkSync(path);
      } else if (n.id && n.text && n.list) {
        this.notes.set(n.id, n);
      }
    } catch (e) {
      console.error(`Harbor notes: ${path} cannot be read, it is left as it is: ${JSON.stringify(e)}`);
    }
  }

  private told(): void {
    AppStorage.setOrCreate('notesTurn', (AppStorage.get<number>('notesTurn') ?? 0) + 1);
  }

  all(): Note[] {
    return Array.from(this.notes.values());
  }

  get(id: string): Note | undefined {
    return this.notes.get(id);
  }

  folders(): string[] {
    const names: Set<string> = new Set(this.all().filter((n: Note) => !n.gone && n.folder.length > 0).map((n: Note) => n.folder));
    return Array.from(names).sort((a: string, b: string) => a.localeCompare(b));
  }

  make(folder: string): Note {
    const now: number = Date.now();
    const n: Note = { id: newId(), title: '', text: [], list: [], listed: false, pinned: false, folder: folder, colour: 0, made: now, changed: now, gone: 0 };
    this.notes.set(n.id, n);
    return n;
  }

  copy(n: Note): void {
    const c: Note = JSON.parse(JSON.stringify(n)) as Note;
    c.id = newId();
    c.pinned = false;
    c.made = Date.now();
    this.put(c);
  }

  /** Keep a note as it is now. Its date changes only if its content did. */
  put(n: Note, content: boolean = true): void {
    if (content) {
      n.changed = Date.now();
    }
    this.notes.set(n.id, n);
    const before: number | undefined = this.waiting.get(n.id);
    if (before !== undefined) {
      clearTimeout(before);
    }
    this.waiting.set(n.id, setTimeout(() => this.write(n.id), WAIT));
    this.told();
  }

  /** Write what still waits, now. */
  flush(): void {
    for (const id of Array.from(this.waiting.keys())) {
      clearTimeout(this.waiting.get(id));
      this.write(id);
    }
  }

  private write(id: string): void {
    this.waiting.delete(id);
    const n: Note | undefined = this.notes.get(id);
    if (!n) {
      return;
    }
    const path: string = `${this.folder}/${id}.json`;
    let f: fs.File | undefined = undefined;
    try {
      f = fs.openSync(`${path}.new`, fs.OpenMode.CREATE | fs.OpenMode.TRUNC | fs.OpenMode.WRITE_ONLY);
      fs.writeSync(f.fd, JSON.stringify(n));
      fs.fsyncSync(f.fd);
      fs.closeSync(f);
      f = undefined;
      fs.renameSync(`${path}.new`, path);
    } catch (e) {
      console.error(`Harbor notes: ${path} cannot be written: ${JSON.stringify(e)}`);
      if (f) {
        fs.closeSync(f);
      }
    }
  }

  drop(n: Note): void {
    n.gone = Date.now();
    n.pinned = false;
    this.put(n, false);
  }

  bringBack(n: Note): void {
    n.gone = 0;
    this.put(n, false);
  }

  erase(n: Note): void {
    clearTimeout(this.waiting.get(n.id));
    this.waiting.delete(n.id);
    this.notes.delete(n.id);
    try {
      const path: string = `${this.folder}/${n.id}.json`;
      if (fs.accessSync(path)) {
        fs.unlinkSync(path);
      }
    } catch (e) {
      console.error(`Harbor notes: ${n.id} cannot be removed: ${JSON.stringify(e)}`);
    }
    this.told();
  }
}

export const store: Store = new Store();
