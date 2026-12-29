// Questions of pages (alerts, camera, passwords) and of the browser itself. They are asked one after the other.

export class Question {
  title: string;
  text: string;
  yes: string;
  no: string;                       // empty: only one button
  answer: (yes: boolean, first: string, second: string) => void;
  first: string | undefined = undefined;      // a field to fill in, with what stands in it
  firstHint: string = '';
  second: string | undefined = undefined;     // another one, for a password
  secondHint: string = '';
  serious: boolean = false;

  constructor(title: string, text: string, yes: string, no: string, answer: (yes: boolean, first: string, second: string) => void) {
    this.title = title;
    this.text = text;
    this.yes = yes;
    this.no = no;
    this.answer = answer;
  }
}

@ObservedV2
export class Asker {
  @Trace now: Question | undefined = undefined;
  @Trace note: string = '';         // a word that goes away by itself
  private waiting: Question[] = [];
  private timer: number = -1;

  ask(q: Question): void {
    if (this.now) {
      this.waiting.push(q);
    } else {
      this.now = q;
    }
  }

  answer(yes: boolean, first: string = '', second: string = ''): void {
    const q = this.now;
    this.now = this.waiting.shift();
    q?.answer(yes, first, second);
  }

  tell(note: string): void {
    clearTimeout(this.timer);
    this.note = note;
    this.timer = setTimeout(() => {
      this.note = '';
    }, 2200);
  }
}

export const asker: Asker = new Asker();
