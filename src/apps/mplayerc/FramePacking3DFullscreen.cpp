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

#include "stdafx.h"
#include "FramePacking3DFullscreen.h"

namespace FramePacking3DFullscreen {

// Windows reports the NTSC-style rates rounded down: 23 = 23.976 Hz, 59 = 59.94 Hz, ...
static double ActualRefreshRate(DWORD hz)
{
	switch (hz) {
	case 23: case 29: case 47: case 59: case 71: case 119:
		return (hz + 1) / 1.001;
	}
	return hz;
}

bool FindFpDispMode(const CString& displayName, double fps, int videoWidth, dispmode& outDm)
{
	if (displayName.IsEmpty()) {
		return false;
	}
	if (fps <= 0.0) {
		fps = 24000.0 / 1001;
	}
	const bool b720pVideo = videoWidth > 0 && videoWidth <= 1280;

	DEVMODEW dm = {};
	dm.dmSize = sizeof(dm);
	bool bFound = false;
	bool bBestNative = false;
	double bestError = 0.0;
	for (DWORD i = 0; EnumDisplaySettingsW(displayName, i, &dm); ++i) {
		const bool b720pMode = dm.dmPelsWidth == 1280 && dm.dmPelsHeight == 1470;
		if (!(b720pMode || (dm.dmPelsWidth == 1920 && dm.dmPelsHeight == 2205))
				|| dm.dmBitsPerPel != 32 || (dm.dmDisplayFlags & DM_INTERLACED)
				|| dm.dmDisplayFrequency <= 1) {
			continue;
		}

		const double ratio = ActualRefreshRate(dm.dmDisplayFrequency) / fps;
		const double multiple = std::max(1.0, std::round(ratio));
		const double error = std::abs(ratio - multiple) / multiple;
		const bool bNative = b720pMode == b720pVideo;

		bool bBetter = !bFound || error < bestError - 1e-4;
		if (!bBetter && error < bestError + 1e-4) {
			bBetter = bNative != bBestNative ? bNative : (int)dm.dmDisplayFrequency < outDm.freq;
		}

		if (bBetter) {
			bFound = true;
			bBestNative = bNative;
			bestError = error;
			outDm.bValid         = true;
			outDm.size           = CSize(dm.dmPelsWidth, dm.dmPelsHeight);
			outDm.bpp            = (int)dm.dmBitsPerPel;
			outDm.freq           = (int)dm.dmDisplayFrequency;
			outDm.dmDisplayFlags = dm.dmDisplayFlags;
		}
	}

	return bFound;
}

} // namespace FramePacking3DFullscreen
