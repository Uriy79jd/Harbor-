/* The widgets: WeatherSquare and WeatherWide for the home screen, LockWeatherRound and LockWeatherWide for the lock screen. */
import FormExtensionAbility from '@ohos.app.form.FormExtensionAbility';
import formBindingData from '@ohos.app.form.formBindingData';
import formInfo from '@ohos.app.form.formInfo';
import Want from '@ohos.app.ability.Want';
import { Place } from '../model/Forecast';
import { formData } from '../model/FormData';
import { store } from '../model/Store';

export default class WeatherFormAbility extends FormExtensionAbility {
  onAddForm(want: Want): formBindingData.FormBindingData {
    store.open(this.context);
    const id: string = want.parameters?.[formInfo.FormParam.IDENTITY_KEY] as string;
    if (id) {
      store.addForm(id);
    }
    this.renew();
    const p: Place | undefined = store.places()[0];
    return formData(p, p ? store.last(p) : undefined, store.fahrenheit());
  }

  onUpdateForm(id: string): void {
    store.open(this.context);
    store.addForm(id);
    this.renew();
  }

  onRemoveForm(id: string): void {
    store.open(this.context);
    store.removeForm(id);
  }

  private async renew(): Promise<void> {
    try {
      let p: Place | undefined = store.places()[0];
      if (!p) {
        p = await store.firstPlace();
        if (p) {
          store.setPlaces([p]);
        }
      }
      if (p) {
        await store.forecast(p);
      }
    } catch (e) {
      console.error(`Harbor weather: a widget got no forecast: ${e}`);
    }
    store.tellForms();
  }
}
