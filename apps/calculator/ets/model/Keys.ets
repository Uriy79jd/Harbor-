/* What each key does to what was typed. */
import { Token, CalcError, INCOMPLETE, endsValue, evaluate, format, isAfter, isBinary, isDigit, isFunction, show } from './Engine';

export class Sum {
  text: string;                            // what was calculated
  result: string;                          // as shown
  value: string;                           // all digits

  constructor(text: string, result: string, value: string) {
    this.text = text;
    this.result = result;
    this.value = value;
  }
}

const MOST = 200;                          // keys in one calculation
const LONGEST = 30;                        // digits in one number

export class Keys {
  tokens: Token[] = [];
  degrees: boolean = true;
  error: string = '';
  done: Sum | undefined = undefined;     // set from = until the next key
  private before: Token[] = [];            // what stood there before =

  /* The two lines of the display. */
  upper(): string {
    return this.done ? this.done.text : '';
  }

  lower(): string {
    return this.tokens.length > 0 ? show(this.tokens) : '0';
  }

  /* The result so far, for as long as there is something to calculate. */
  preview(): string {
    if (this.done !== undefined || !this.tokens.some((t: Token, i: number) => !(isDigit(t.text) || t.text === '.' || (i === 0 && (t.value !== '' || t.text === '−'))))) {
      return '';
    }
    try {
      return format(evaluate(this.trimmed(), this.degrees));
    } catch (e) {
      return '';
    }
  }

  private trimmed(): Token[] {
    let n = this.tokens.length;
    while (n > 0 && (isBinary(this.tokens[n - 1].text) || this.tokens[n - 1].text === '(' || isFunction(this.tokens[n - 1].text))) {
      n--;
    }
    return this.tokens.slice(0, n);
  }

  private last(): Token | undefined {
    return this.tokens.length > 0 ? this.tokens[this.tokens.length - 1] : undefined;
  }

  /* The digits and the point at the end: where that number starts. */
  private start(): number {
    let i = this.tokens.length;
    while (i > 0 && this.tokens[i - 1].value === '' && (isDigit(this.tokens[i - 1].text) || this.tokens[i - 1].text === '.')) {
      i--;
    }
    return i;
  }

  private open(): number {
    let n = 0;
    this.tokens.forEach((t: Token) => {
      n += t.text === '(' || isFunction(t.text) ? 1 : t.text === ')' ? -1 : 0;
    });
    return n;
  }

  clear(): void {
    this.tokens = [];
    this.error = '';
    this.done = undefined;
  }

  /* After =, the first press brings the calculation back to be changed. */
  back(): void {
    this.error = '';
    if (this.done !== undefined) {
      this.tokens = this.before;
      this.done = undefined;
    } else {
      this.tokens = this.tokens.slice(0, -1);
    }
  }

  press(key: string): void {
    this.error = '';
    const again = this.done !== undefined;
    this.done = undefined;
    if (again && !isBinary(key) && !isAfter(key) && key !== '±') {
      this.tokens = [];
    }
    if (this.tokens.length >= MOST) {
      return;
    }
    const last = this.last();
    if (isDigit(key) || key === '.') {
      this.digit(key);
    } else if (key === '±') {
      this.turn();
    } else if (key === '()') {
      this.add(this.open() > 0 && endsValue(last) ? ')' : '(');
    } else if (isBinary(key)) {
      this.operator(key);
    } else if (isAfter(key)) {
      if (endsValue(last)) {
        this.add(key);
      }
    } else {
      this.add(key);
    }
  }

  private add(text: string): void {
    this.tokens = this.tokens.concat([new Token(text)]);
  }

  private digit(key: string): void {
    const from = this.start(), n = this.tokens.length - from;
    if (n >= LONGEST) {
      return;
    }
    if (key === '.') {
      if (this.tokens.slice(from).some((t: Token) => t.text === '.')) {
        return;
      }
      if (n === 0) {
        this.add('0');
      }
    } else if (n === 1 && this.tokens[from].text === '0') {
      this.tokens = this.tokens.slice(0, from);
    }
    this.add(key);
  }

  private operator(key: string): void {
    let last = this.last();
    if (key === '−') {
      if (last !== undefined && (last.text === '−' || last.text === '+')) {
        this.tokens = this.tokens.slice(0, -1);
      }
      this.add(key);                       // also a sign: 5 × −2
      return;
    }
    let left = this.tokens;
    while (left.length > 0 && isBinary(left[left.length - 1].text)) {
      left = left.slice(0, -1);
    }
    last = left.length > 0 ? left[left.length - 1] : undefined;
    if (endsValue(last)) {
      this.tokens = left;
      this.add(key);
    }
  }

  /* ± turns the sign of the number at the end; it stands in brackets where a minus alone would be read as "less". */
  private turn(): void {
    let from = this.start();
    const last = this.last();
    if (from === this.tokens.length && last !== undefined && last.value !== '') {
      from--;
    }
    const number = this.tokens.slice(from), head = this.tokens.slice(0, from), h = head.length;
    if (h > 1 && head[h - 1].text === '−' && head[h - 2].text === '(') {
      this.tokens = head.slice(0, h - 2).concat(number);
    } else if (h === 1 && head[0].text === '−') {
      this.tokens = number;
    } else if (h === 0) {
      this.tokens = [new Token('−')].concat(number);
    } else if (!endsValue(head[h - 1])) {
      this.tokens = head.concat([new Token('('), new Token('−')], number);
    }
  }

  /* Returns the finished calculation for the history, or nothing. */
  equals(): Sum | undefined {
    if (this.done !== undefined || this.tokens.length === 0) {
      return undefined;
    }
    const tokens = this.trimmed();
    if (tokens.length === 0) {
      return undefined;
    }
    try {
      const v = evaluate(tokens, this.degrees);
      let text = show(tokens);
      for (let n = this.open(); n > 0 && tokens.length === this.tokens.length; n--) {
        text += ')';
      }
      const entry = new Sum(text, format(v), v.toString());
      this.before = tokens;
      this.tokens = [new Token(entry.result, entry.value)];
      this.done = entry;
      return tokens.every((t: Token) => t.value !== '' || isDigit(t.text) || t.text === '.') ? undefined : entry;
    } catch (e) {
      this.error = e instanceof CalcError ? e.message : INCOMPLETE;
      return undefined;
    }
  }

  /* Puts a result where a number can stand. */
  use(entry: Sum): void {
    this.error = '';
    if (this.done !== undefined || this.start() < this.tokens.length || endsValue(this.last())) {
      this.tokens = [];
    }
    this.done = undefined;
    this.tokens = this.tokens.concat([new Token(entry.result, entry.value)]);
  }
}
