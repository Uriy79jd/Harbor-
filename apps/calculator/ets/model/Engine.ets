/* The calculating part: a row of keys in, a number out. Decimal numbers with 34 digits, so 0.1 + 0.2 is 0.3. No screen here; ../../test tries it. */
import { Decimal } from '@kit.ArkTS';

/* One key's worth of what was typed. A result that is calculated with again keeps all its digits in value. */
export class Token {
  text: string;
  value: string;

  constructor(text: string, value: string = '') {
    this.text = text;
    this.value = value;
  }
}

export class CalcError extends Error {
}

export const NOT_DEFINED = 'Not defined';
export const DIVIDE_BY_ZERO = 'Can\u2019t divide by 0';
export const TOO_LARGE = 'Too large';
export const INCOMPLETE = 'Incomplete';

export const FUNCTIONS: string[] = ['sin(', 'cos(', 'tan(', 'sin⁻¹(', 'cos⁻¹(', 'tan⁻¹(', 'ln(', 'log(', '√(', '∛('];
const BINARY: string[] = ['+', '−', '×', '÷', '^'];
const AFTER: string[] = ['%', '!', '²', '³', '⁻¹'];
const DIGITS = 34;
const LARGEST = 9999;                      // exponent of ten
const PI = '3.1415926535897932384626433832795028841971693993751';
const E = '2.7182818284590452353602874713526624977572470936999';

Decimal.set({ precision: DIGITS, rounding: Decimal.ROUND_HALF_UP, toExpNeg: -40, toExpPos: 40 });

export function isDigit(t: string): boolean {
  return t.length === 1 && t >= '0' && t <= '9';
}

export function isBinary(t: string): boolean {
  return BINARY.indexOf(t) >= 0;
}

export function isAfter(t: string): boolean {
  return AFTER.indexOf(t) >= 0;
}

export function isFunction(t: string): boolean {
  return FUNCTIONS.indexOf(t) >= 0;
}

/* True where a number has just ended, so that an operator can follow. */
export function endsValue(t: Token | undefined): boolean {
  return t !== undefined && (t.value !== '' || isDigit(t.text) || t.text === '.' || t.text === ')' || t.text === 'π' || t.text === 'e' || isAfter(t.text));
}

/* A term knows whether it was written as a percentage: 200 + 10% is 220. */
class Term {
  value: Decimal;
  percent: boolean;

  constructor(value: Decimal, percent: boolean = false) {
    this.value = value;
    this.percent = percent;
  }
}

/* sum: product (+|− product)*; product: sign ((×|÷)? sign)*; sign: −sign | power; power: after (^ sign)?; after: atom (%|!|²|³|⁻¹)* */
class Parser {
  private at: number = 0;
  private tokens: Token[];
  private degrees: boolean;

  constructor(tokens: Token[], degrees: boolean) {
    this.tokens = tokens;
    this.degrees = degrees;
  }

  all(): Decimal {
    const v = this.sum();
    if (this.at < this.tokens.length) {
      throw new CalcError(INCOMPLETE);
    }
    return v;
  }

  private peek(): string {
    return this.at < this.tokens.length ? (this.tokens[this.at].value !== '' ? 'value' : this.tokens[this.at].text) : '';
  }

  private sum(): Decimal {
    let left = this.product().value;
    while (this.peek() === '+' || this.peek() === '−') {
      const minus = this.peek() === '−';
      this.at++;
      const term = this.product();
      const right = term.percent ? left.mul(term.value) : term.value;
      left = check(minus ? left.sub(right) : left.add(right));
    }
    return left;
  }

  private product(): Term {
    let left = this.sign();
    for (;;) {
      const t = this.peek();
      if (t === '×' || t === '÷') {
        this.at++;
        const right = this.sign().value;
        if (t === '÷' && right.isZero()) {
          throw new CalcError(DIVIDE_BY_ZERO);
        }
        left = new Term(check(t === '×' ? left.value.mul(right) : left.value.div(right)));
      } else if (t === 'value' || isDigit(t) || t === '.' || t === '(' || t === 'π' || t === 'e' || isFunction(t)) {
        left = new Term(check(left.value.mul(this.power().value)));      // 2π, 3(4)
      } else {
        return left;
      }
    }
  }

  private sign(): Term {
    if (this.peek() === '−') {
      this.at++;
      const t = this.sign();
      return new Term(t.value.mul(-1), t.percent);
    }
    return this.power();
  }

  private power(): Term {
    const base = this.after();
    if (this.peek() !== '^') {
      return base;
    }
    this.at++;
    return new Term(raise(base.value, this.sign().value));
  }

  private after(): Term {
    let v = this.atom();
    let percent = false;
    for (;;) {
      const t = this.peek();
      if (!isAfter(t)) {
        return new Term(v, percent);
      }
      this.at++;
      percent = t === '%';
      if (t === '%') {
        v = v.div(100);
      } else if (t === '!') {
        v = factorial(v);
      } else if (t === '⁻¹') {
        if (v.isZero()) {
          throw new CalcError(DIVIDE_BY_ZERO);
        }
        v = new Decimal(1).div(v);
      } else {
        v = raise(v, new Decimal(t === '²' ? 2 : 3));
      }
    }
  }

  private atom(): Decimal {
    const t = this.peek();
    if (t === 'value') {
      return new Decimal(this.tokens[this.at++].value);
    }
    if (isDigit(t) || t === '.') {
      let s = '';
      while (isDigit(this.peek()) || this.peek() === '.') {
        s += this.peek();
        this.at++;
      }
      return new Decimal(s === '.' ? '0' : s.endsWith('.') ? s + '0' : s.startsWith('.') ? '0' + s : s);
    }
    this.at++;
    if (t === 'π') {
      return new Decimal(PI);
    }
    if (t === 'e') {
      return new Decimal(E);
    }
    if (t === '(' || isFunction(t)) {
      const v = this.sum();
      if (this.peek() === ')') {
        this.at++;
      }
      return t === '(' ? v : check(this.call(t, v));
    }
    throw new CalcError(INCOMPLETE);
  }

  private call(name: string, v: Decimal): Decimal {
    switch (name) {
      case 'sin(':
        return this.sine(v);
      case 'cos(':
        return this.sine(this.degrees ? v.add(90) : v.add(new Decimal(PI).div(2)));
      case 'tan(': {
        const c = this.sine(this.degrees ? v.add(90) : v.add(new Decimal(PI).div(2)));
        if (c.isZero()) {
          throw new CalcError(NOT_DEFINED);
        }
        return this.sine(v).div(c);
      }
      case 'sin⁻¹(':
        return this.angle(within(v).asin());
      case 'cos⁻¹(':
        return this.angle(within(v).acos());
      case 'tan⁻¹(':
        return this.angle(v.atan());
      case '√(':
        if (v.isNegative() && !v.isZero()) {
          throw new CalcError(NOT_DEFINED);
        }
        return v.sqrt();
      case '∛(':
        return v.cbrt();
      default:
        if (v.lessThanOrEqualTo(0)) {
          throw new CalcError(NOT_DEFINED);
        }
        return name === 'ln(' ? v.ln() : v.log(10);
    }
  }

  private angle(radians: Decimal): Decimal {
    return this.degrees ? radians.mul(180).div(PI) : radians;
  }

  /* Exact where a sine is: in degrees at every multiple of 30, in radians near the multiples of π that 34 digits can name. */
  private sine(v: Decimal): Decimal {
    if (Math.abs(v.e) > 30 && !v.isZero()) {
      if (v.e > 0) {
        throw new CalcError(TOO_LARGE);
      }
    }
    if (!this.degrees) {
      const s = v.sin();
      return s.abs().lessThan('1e-28') ? new Decimal(0) : s;
    }
    let d = v.mod(360);
    if (d.isNegative()) {
      d = d.add(360);
    }
    const minus = d.greaterThanOrEqualTo(180);
    if (minus) {
      d = d.sub(180);
    }
    let s: Decimal;
    if (d.isZero()) {
      return new Decimal(0);
    } else if (d.equals(90)) {
      s = new Decimal(1);
    } else if (d.equals(30) || d.equals(150)) {
      s = new Decimal('0.5');
    } else {
      s = d.mul(PI).div(180).sin();
    }
    return minus ? s.mul(-1) : s;
  }
}

function check(v: Decimal): Decimal {
  if (v.isNaN()) {
    throw new CalcError(NOT_DEFINED);
  }
  if (!v.isFinite() || v.e > LARGEST) {
    throw new CalcError(TOO_LARGE);
  }
  return v.e < -LARGEST && !v.isZero() ? new Decimal(0) : v;
}

function within(v: Decimal): Decimal {
  if (v.abs().greaterThan(1)) {
    throw new CalcError(NOT_DEFINED);
  }
  return v;
}

function factorial(v: Decimal): Decimal {
  if (!v.isInteger() || v.isNegative() && !v.isZero()) {
    throw new CalcError(NOT_DEFINED);
  }
  if (v.greaterThan(3000)) {
    throw new CalcError(TOO_LARGE);
  }
  let r = new Decimal(1);
  for (let i = 2, n = v.toNumber(); i <= n; i++) {
    r = r.mul(i);
  }
  return check(r);
}

function raise(base: Decimal, power: Decimal): Decimal {
  if (base.isZero()) {
    if (power.isZero()) {
      throw new CalcError(NOT_DEFINED);
    }
    if (power.isNegative()) {
      throw new CalcError(DIVIDE_BY_ZERO);
    }
    return base;
  }
  if (base.isNegative() && !power.isInteger()) {
    throw new CalcError(NOT_DEFINED);
  }
  const size = Math.log10(Math.abs(Number(base.toSignificantDigits(15).toString()))) * power.toNumber();
  if (size > LARGEST || Number.isNaN(size) || size === Infinity) {
    throw new CalcError(TOO_LARGE);
  }
  if (size < -LARGEST) {
    return new Decimal(0);
  }
  return check(base.pow(power));
}

export function evaluate(tokens: Token[], degrees: boolean): Decimal {
  return new Parser(tokens, degrees).all();
}

function grouped(whole: string): string {
  let s = '';
  for (let i = 0; i < whole.length; i++) {
    if (i > 0 && (whole.length - i) % 3 === 0) {
      s += ',';
    }
    s += whole[i];
  }
  return s;
}

function raised(n: number): string {
  let s = '';
  for (const c of n.toString()) {
    s += c === '-' ? '⁻' : '⁰¹²³⁴⁵⁶⁷⁸⁹'[Number(c)];
  }
  return s;
}

/* A number as people write it: 1,234.5 or, where it would not fit, 1.2345×10²⁰. */
export function format(v: Decimal, digits: number = 12): string {
  const r = v.toSignificantDigits(digits);
  if (r.isZero()) {
    return '0';
  }
  const sign = r.isNegative() ? '−' : '';
  const a = r.abs();
  if (a.e >= digits + 3 || a.e < -7) {
    const parts = a.toExponential().split('e');
    return `${sign}${parts[0]}×10${raised(Number(parts[1]))}`;
  }
  const parts = a.toFixed().split('.');
  return sign + grouped(parts[0]) + (parts.length > 1 ? '.' + parts[1] : '');
}

/* What was typed, with thousands marked and room around the operators. */
export function show(tokens: Token[]): string {
  let s = '';
  for (let i = 0; i < tokens.length; i++) {
    const t = tokens[i];
    if (t.value === '' && (isDigit(t.text) || t.text === '.')) {
      let n = '';
      while (i < tokens.length && tokens[i].value === '' && (isDigit(tokens[i].text) || tokens[i].text === '.')) {
        n += tokens[i++].text;
      }
      i--;
      const dot = n.indexOf('.');
      s += dot < 0 ? grouped(n) : grouped(n.substring(0, dot)) + n.substring(dot);
    } else if (isBinary(t.text) && t.text !== '^' && i > 0 && endsValue(tokens[i - 1])) {
      s += ` ${t.text} `;
    } else {
      s += t.text;
    }
  }
  return s;
}
