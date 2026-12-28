/* Starts before OpenHarmony's home screen does, changes what it draws, then hands over to it. */
import MainAbility from '@normalized:N&&&sceneboard/src/main/ets/MainAbility/MainAbility&';
import { controlCenter } from './ControlCenter';
import { parts } from './Parts';

function step(name: string, work: () => void): void {
  try {
    work();
    console.info(`harbor: ${name} is dressed`);
  } catch (e) {
    console.error(`harbor: ${name}: ${(e as Error)?.message} ${(e as Error)?.stack}`);
  }
}
step('the control center', controlCenter);
Object.keys(parts).forEach((name) => step(name, parts[name]));

export default MainAbility;
