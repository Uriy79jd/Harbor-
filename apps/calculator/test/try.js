/* Tries the calculating part without a phone: node try.js FOLDER, where FOLDER/node_modules has typescript and decimal.js (what @kit.ArkTS has inside). */
const fs = require('fs'), path = require('path'), at = path.resolve(process.argv[2]), need = n => require(path.join(at, 'node_modules', n));
const ts = need('typescript'), made = {};
function load(name) {
  if (made[name]) return made[name];
  const js = ts.transpileModule(fs.readFileSync(path.join(__dirname, '../ets/model', name + '.ets'), 'utf8'), { compilerOptions: { target: 'ES2021', module: 'CommonJS' } }).outputText;
  new Function('exports', 'require', js)(made[name] = {}, n => n === '@kit.ArkTS' ? { Decimal: need('decimal.js') } : load(n.slice(2)));
  return made[name];
}
const { Keys } = load('Keys'), names = ['sin⁻¹(', 'cos⁻¹(', 'tan⁻¹(', 'sin(', 'cos(', 'tan(', 'ln(', 'log(', '√(', '∛(', '⁻¹', '()'];
let bad = 0, n = 0;
/* keys: "C" clears, "<" goes back, "=" as on the screen, * and / and - for the signs. want: the lower line, or the error. */
function t(keys, want, set = {}) {
  const k = Object.assign(new Keys(), set);
  for (let s = keys.replace(/ /g, '').replace(/\*/g, '×').replace(/\//g, '÷').replace(/-/g, '−'); s;) {
    const key = names.find(x => s.startsWith(x)) || s[0];
    s = s.slice(key.length);
    if (key === '=') k.equals(); else if (key === 'C') k.clear(); else if (key === '<') k.back(); else if (key === '?') k.asked = k.preview(); else k.press(key);
  }
  const got = 'asked' in k ? k.asked : k.error || k.lower();
  n++;
  if (got !== want) { bad++; console.log(`${keys}\n   got  ${got}\n   want ${want}`); }
}
const rad = { degrees: false };
t('0.1+0.2=', '0.3'); t('1/3*3=', '1'); t('2+3*4=', '14'); t('200+10%=', '220'); t('200-10%=', '180'); t('200*10%=', '20'); t('50%=', '0.5'); t('200+10%*2=', '200.2');
t('8/0=', 'Can’t divide by 0'); t('0/0=', 'Can’t divide by 0'); t('√(-4=', 'Not defined'); t('-2²=', '−4'); t('(-2)²=', '4'); t('2^3^2=', '512'); t('2^-2=', '0.25');
t('2π=', '6.28318530718'); t('2(3+4)=', '14'); t('(1+2)(3+4)=', '21'); t('5!=', '120'); t('0!=', '1'); t('2.5!=', 'Not defined'); t('9999!=', 'Too large'); t('9^9^9^9=', 'Too large');
t('sin(30=', '0.5'); t('sin(180=', '0'); t('cos(90=', '0'); t('cos(60=', '0.5'); t('tan(45=', '1'); t('tan(90=', 'Not defined'); t('sin(-30=', '−0.5'); t('sin(45)²=', '0.5');
t('sin(π=', '0', rad); t('cos(π=', '−1', rad); t('tan(π/2=', 'Not defined', rad); t('sin(π/6=', '0.5', rad); t('sin⁻¹(1=', '90'); t('cos⁻¹(0.5=', '60'); t('tan⁻¹(1=', '45'); t('sin⁻¹(2=', 'Not defined');
t('ln(e=', '1'); t('log(1000=', '3'); t('log(0=', 'Not defined'); t('√(16=', '4'); t('∛(27=', '3'); t('4⁻¹=', '0.25'); t('0^0=', 'Not defined'); t('(-8)^(1/3)=', 'Not defined');
t('99999999*99999999=', '9.99999980000×10¹⁵'.replace('0000×', '×')); t('123456789*1000=', '123,456,789,000'); t('1/1000000000=', '1×10⁻⁹'); t('0.00001=', '0.00001');
t('1234567.89', '1,234,567.89'); t('007', '7'); t('1.2.3', '1.23'); t('.5', '0.5'); t('5+*3', '5 × 3'); t('*5', '5'); t('5*-2=', '−10'); t('5--3=', '2'); t('5+-', '5 − '); t('5*-+2=', '7');
t('5±', '−5'); t('5±±', '5'); t('5+3±', '5 + (−3'); t('5+3±±', '5 + 3'); t('5+3±=', '2'); t('2+3=±', '−5'); t('2+3=*2=', '10'); t('2+3=7', '7'); t('2+3=<', '2 + 3'); t('2+3=<<4=', '6'); t('1/3=*3=', '1');
t('2+3=!=', '120'); t('5()3', '5(3'); t('()3()', '(3)'); t('2+', '2 + '); t('2+=', '2'); t('+', '0'); t('-5=', '−5'); t('-0=', '0'); t('5*-2*3=', '−30'); t('-2+5=', '3'); t('(2+3=', '5'); t('=', '0'); t('()=', '('); t('(', '('); t('2+3?', '5'); t('2+?', '2'); t('23?', ''); t('8/0?', ''); t('sin(?', '');
t('12<', '1'); t('1<', '0'); t('C<', '0'); t('sin(<', '0'); t('10^30=', '1×10³⁰'); t('2^0.5=', '1.41421356237'); t('100000000000000=', '100,000,000,000,000'); t('5π2=', '31.4159265359'); t('()()=', '(('); t('5)=', 'Incomplete'); t('3(', '3(');
console.log(`${n - bad} of ${n} right`); process.exit(bad ? 1 : 0);
