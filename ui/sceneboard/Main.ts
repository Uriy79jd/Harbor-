/* Starts before OpenHarmony's home screen does, changes what it draws, then hands over to it. */
import MainAbility from '@normalized:N&&&sceneboard/src/main/ets/MainAbility/MainAbility&';
import { ResUtils } from '@normalized:N&&&@ohos/windowscene/src/main/ets/utils/ResourceUtils&1.0.0';
import { controlCenter } from './ControlCenter';
import { buttons, home, room } from './Home';
import { motion } from './Motion';
import { parts } from './Parts';

function step(name: string, work: () => void): void {
  try {
    work();
    console.warn(`harbor: ${name} is dressed`);
  } catch (e) {
    console.error(`harbor: ${name}: ${(e as Error)?.message} ${(e as Error)?.stack}`);
  }
}
room();
// Many files of the home screen read their sizes from the resources as soon as they are loaded, and get 0 before OpenHarmony has told them where those
// are. So ours are "import lazy", and all is dressed right after that moment, before anything is drawn.
const places = Object.getPrototypeOf(ResUtils) as Object, old = places['init'] as Function;
let done = false;
places['init'] = function (this: Object, ...args: Object[]): Object {
  const answer: Object = old.apply(this, args);
  if (!done) {
    done = true;
    step('the home screen', home);
    step('the three buttons', buttons);
    step('how apps open and close', motion);
    step('the control center', controlCenter);
    Object.keys(parts).forEach((name) => step(name, parts[name]));
  }
  return answer;
};

export default MainAbility;
