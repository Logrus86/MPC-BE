/*
 * (C) 2026 see Authors.txt
 *
 * This file is part of MPC-BE.
 *
 * MPC-BE is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * MPC-BE is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#pragma once

// Shared by the player and the 64-bit helper of the 32-bit build: header only, no MFC.

#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <vector>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "cfgmgr32.lib")

namespace DisplayAdapterRestart {

// also the exit codes of the helper
enum : int {
	DAR_OK = 200,
	DAR_FAILED,   // no adapter was restarted
	DAR_REBOOT,   // Windows restarts the adapter only after a reboot
	DAR_DISABLED, // an adapter did not start again
};

static const GUID kDisplayClassGuid = { 0x4d36e968, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

inline bool IsStarted(DEVINST devInst)
{
	ULONG status = 0;
	ULONG problem = 0;
	return CM_Get_DevNode_Status(&status, &problem, devInst, 0) == CR_SUCCESS && (status & DN_STARTED);
}

inline bool IsDisabled(DEVINST devInst)
{
	ULONG status = 0;
	ULONG problem = 0;
	return CM_Get_DevNode_Status(&status, &problem, devInst, 0) == CR_SUCCESS
		&& (status & DN_HAS_PROBLEM) && problem == CM_PROB_DISABLED;
}

inline bool SetState(HDEVINFO devices, SP_DEVINFO_DATA& device, DWORD state, bool& bNeedReboot)
{
	SP_PROPCHANGE_PARAMS params = {};
	params.ClassInstallHeader.cbSize = sizeof(params.ClassInstallHeader);
	params.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
	params.StateChange = state;
	params.Scope = DICS_FLAG_GLOBAL;

	if (!SetupDiSetClassInstallParamsW(devices, &device, &params.ClassInstallHeader, sizeof(params))
			|| !SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, devices, &device)) {
		return false;
	}

	SP_DEVINSTALL_PARAMS_W installParams = { sizeof(installParams) };
	if (SetupDiGetDeviceInstallParamsW(devices, &device, &installParams)
			&& (installParams.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART))) {
		bNeedReboot = true;
	}
	return true;
}

// Disables and enables the display adapter of the monitor, so that the driver reads EDID_OVERRIDE again.
// Other adapters are not touched; all running ones are restarted only if the monitor's adapter is not found.
// monitorDevice: the monitor's device instance path, "DISPLAY\<model>\<instance>"
inline int RestartMonitorAdapter(LPCWSTR monitorDevice)
{
	DEVINST devMonitor = 0;
	DEVINST devAdapter = 0;
	const bool bAdapter = CM_Locate_DevNodeW(&devMonitor, const_cast<DEVINSTID_W>(monitorDevice), CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS
		&& CM_Get_Parent(&devAdapter, devMonitor, 0) == CR_SUCCESS;

	HDEVINFO devices = SetupDiGetClassDevsW(&kDisplayClassGuid, nullptr, nullptr, DIGCF_PRESENT);
	if (devices == INVALID_HANDLE_VALUE) {
		return DAR_FAILED;
	}

	// adapters disabled by the user stay disabled
	std::vector<SP_DEVINFO_DATA> adapters;
	SP_DEVINFO_DATA device = { sizeof(device) };
	for (DWORD i = 0; SetupDiEnumDeviceInfo(devices, i, &device); i++) {
		if (IsStarted(device.DevInst)) {
			if (bAdapter && device.DevInst == devAdapter) {
				adapters.assign(1, device);
				break;
			}
			adapters.push_back(device);
		}
		device.cbSize = sizeof(device);
	}

	bool bNeedReboot = false;
	std::vector<SP_DEVINFO_DATA> disabled;
	for (auto& adapter : adapters) {
		if (SetState(devices, adapter, DICS_DISABLE, bNeedReboot)) {
			disabled.push_back(adapter);
		}
	}

	int result = disabled.empty() ? DAR_FAILED : DAR_OK;
	if (!disabled.empty()) {
		Sleep(100);
		for (auto& adapter : disabled) {
			bool bEnabled = false;
			for (int attempt = 0; attempt < 3 && !bEnabled; attempt++) {
				if (attempt) {
					Sleep(1000);
				}
				bEnabled = SetState(devices, adapter, DICS_ENABLE, bNeedReboot) && !IsDisabled(adapter.DevInst);
			}
			if (!bEnabled) {
				result = DAR_DISABLED;
			}
		}
		Sleep(3500);
	}

	SetupDiDestroyDeviceInfoList(devices);

	return (result == DAR_OK && bNeedReboot) ? DAR_REBOOT : result;
}

} // namespace DisplayAdapterRestart
