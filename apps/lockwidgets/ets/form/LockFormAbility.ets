import { formBindingData, FormExtensionAbility, formInfo, formProvider } from '@kit.FormKit';
import { batteryInfo } from '@kit.BasicServicesKit';
import { Want } from '@kit.AbilityKit';

// Hands the battery's state to the ring: when it is made, when the lock screen comes into view, and every half hour.
export default class LockFormAbility extends FormExtensionAbility {
  onAddForm(want: Want): formBindingData.FormBindingData {
    const id: string = want.parameters?.[formInfo.FormParam.IDENTITY_KEY] as string;
    if (id && !this.known()) {
      this.tell(id, 5);
    }
    return this.state();
  }

  onUpdateForm(formId: string): void {
    this.tell(formId, 5);
  }

  onChangeFormVisibility(newStatus: Record<string, number>): void {
    Object.keys(newStatus).forEach((id: string) => this.onUpdateForm(id));
  }

  /* Just after the phone wakes, the battery service may have no answer yet: then the ring keeps what it shows, and it is asked again. */
  private tell(formId: string, tries: number): void {
    if (this.known()) {
      formProvider.updateForm(formId, this.state()).catch(() => {});
    } else if (tries > 0) {
      setTimeout(() => this.tell(formId, tries - 1), 1000);
    }
  }

  private known(): boolean {
    const level: number = batteryInfo.batterySOC;
    return level >= 0 && level <= 100;
  }

  private state(): formBindingData.FormBindingData {
    const now: Record<string, number | boolean> = { 'charging': batteryInfo.chargingStatus === batteryInfo.BatteryChargeState.ENABLE };
    if (this.known()) {
      now['level'] = batteryInfo.batterySOC;
    }
    return formBindingData.createFormBindingData(now);
  }
}
