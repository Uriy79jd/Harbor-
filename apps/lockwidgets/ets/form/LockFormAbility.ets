import { formBindingData, FormExtensionAbility, formProvider } from '@kit.FormKit';
import { batteryInfo } from '@kit.BasicServicesKit';
import { Want } from '@kit.AbilityKit';

// Hands the battery's state to the ring: when it is made, when the lock screen comes into view, and every half hour.
export default class LockFormAbility extends FormExtensionAbility {
  onAddForm(want: Want): formBindingData.FormBindingData {
    return this.state();
  }

  onUpdateForm(formId: string): void {
    formProvider.updateForm(formId, this.state()).catch(() => {});
  }

  onChangeFormVisibility(newStatus: Record<string, number>): void {
    Object.keys(newStatus).forEach((id: string) => this.onUpdateForm(id));
  }

  private state(): formBindingData.FormBindingData {
    const charging: boolean = batteryInfo.chargingStatus === batteryInfo.BatteryChargeState.ENABLE;
    const now: Record<string, number | boolean> = { 'level': batteryInfo.batterySOC, 'charging': charging };
    return formBindingData.createFormBindingData(now);
  }
}
