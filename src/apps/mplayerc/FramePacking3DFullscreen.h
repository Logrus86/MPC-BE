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

#include <atlstr.h>
#include <functional>
#include "AppSettings.h"

namespace FramePacking3DFullscreen {
	enum : unsigned {
		FP_1080P_23976 = 1 << 0,
		FP_1080P_24    = 1 << 1,
		FP_1080P_47952 = 1 << 2,
		FP_1080P_48    = 1 << 3,
		FP_1080P_5994  = 1 << 4,
		FP_1080P_60    = 1 << 5,
		FP_720P_5994   = 1 << 6,
		FP_720P_60     = 1 << 7,

		FP_MODES_COUNT        = 8,
		FP_MODES_ALL          = (1 << FP_MODES_COUNT) - 1,
		FP_MODES_BASE         = FP_1080P_23976 | FP_1080P_24,
		FP_MODES_720P         = FP_720P_5994 | FP_720P_60,
		FP_MODES_EXPERIMENTAL = FP_1080P_47952 | FP_1080P_48 | FP_1080P_5994 | FP_1080P_60,
		FP_MODES_HDMI_3D      = FP_MODES_720P | FP_MODES_BASE, // the HDMI 1.4a 3D formats, their blanking is selectable
		FP_MODES_DEFAULT      = FP_MODES_BASE,
	};

	enum : int {
		FP_BLANKING_ADAPTIVE, // the blanking of the monitor's main resolution
		FP_BLANKING_STANDARD, // the HDMI 1.4a timings
	};

	enum ApplyStatus {
		FP_APPLY_DONE,     // the EDID has the modes, except the failed ones the monitor does not support
		FP_APPLY_FAILED,   // nothing was changed
		FP_APPLY_REJECTED, // the selection cannot be applied as it is
	};

	bool FindFpDispMode(const CString& displayName, double fps, int videoWidth, dispmode& outDm);
	bool IsFpDispMode(const dispmode& dm);

	CString GetCurrentMonitor();
	CString GetFullScreenMonitor();
	std::vector<CString> GetMonitors();
	CString GetMonitorName(const CString& displayName);
	unsigned GetAvailableModes(const CString& displayName);
	unsigned GetExistingModes(const CString& displayName);
	CString FormatModes(unsigned modes, LPCWSTR separator);
	// Makes the monitor EDID have exactly these modes. onDriverRestart(true/false) is called around the driver restart,
	// after which displayName is updated: the monitor may get another one.
	// bBlankingChanged: the existing HDMI 3D modes get the blanking too.
	ApplyStatus ApplyModes(HWND hOwner, CString& displayName, unsigned modes, int blanking, bool bBlankingChanged, unsigned& failed, const std::function<void(bool)>& onDriverRestart);

	int ApplyEdidOverride(const CString& displayName, const CString& newEdid, const CString& oldEdid);
}
