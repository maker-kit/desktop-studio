import { ipcMain } from 'electron';
import { parseControlCommand } from './actions';
import type { IotService } from './IotService';
import type { IotSettingsPatch } from './settings';

export function registerIotIpc(service: IotService, enableDebug: boolean): void {
  ipcMain.handle('cavo:iot-state', () => service.getState());
  ipcMain.handle('cavo:iot-settings-get', () => service.settings());
  ipcMain.handle('cavo:iot-settings-set', (_event, patch: IotSettingsPatch) => service.applySettings(patch));
  ipcMain.handle('cavo:iot-run', (_event, command: unknown) => service.run(parseControlCommand(command)));
  ipcMain.handle('cavo:iot-dispatch-job', (_event, bytes: Uint8Array) => service.dispatchJob(bytes));
  if (enableDebug) {
    ipcMain.handle('cavo:iot-e2e-drop', (_event, reason?: string) => service.debugDrop(reason));
  }
}
