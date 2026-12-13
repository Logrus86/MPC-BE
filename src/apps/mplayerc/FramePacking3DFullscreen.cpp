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
#include <afxtaskdialog.h>
#include "DSUtil/std_helper.h"
#include "DSUtil/SysVersion.h"
#include "MultiMonitor.h"
#include "DisplayAdapterRestart.h"
#include "FramePacking3DFullscreen.h"

namespace FramePacking3DFullscreen {

enum : int {
	FPE_OK = 100, // not 0: a process that stops before handling /fpedid exits with 0
	FPE_ARGS,
	FPE_REGISTRY,
	FPE_RESTART,
	FPE_UNAVAILABLE,
	FPE_LAUNCH,
	FPE_CANCELLED,
	FPE_DISABLED,
	FPE_ROLLBACK,
	FPE_TIMEOUT,
};

struct Timing {
	unsigned mode;
	LPCWSTR  rate;
	DWORD    winFreq;
	WORD     clock;
	WORD     hActive, hFront, hSync, hBack;
	WORD     vActive, vFront, vSync, vBack;
	BYTE     flags;
};

// The HDMI 1.4a timings
static const Timing kTimings[FP_MODES_COUNT] = {
	{ FP_720P_5994,   L"59.94",  59, 14835, 1280, 110, 40, 220, 1470, 5, 5, 20, 0x1E },
	{ FP_720P_60,     L"60",     60, 14850, 1280, 110, 40, 220, 1470, 5, 5, 20, 0x1E },
	{ FP_1080P_23976, L"23.976", 23, 14835, 1920, 638, 44, 148, 2205, 4, 5, 36, 0x1E },
	{ FP_1080P_24,    L"24",     24, 14850, 1920, 638, 44, 148, 2205, 4, 5, 36, 0x1E },
	{ FP_1080P_47952, L"47.952", 47, 29670, 1920, 638, 44, 148, 2205, 4, 5, 36, 0x1E },
	{ FP_1080P_48,    L"48",     48, 29700, 1920, 638, 44, 148, 2205, 4, 5, 36, 0x1E },
	{ FP_1080P_5994,  L"59.94",  59, 29670, 1920,  88, 44, 148, 2205, 4, 5, 36, 0x1E },
	{ FP_1080P_60,    L"60",     60, 29700, 1920,  88, 44, 148, 2205, 4, 5, 36, 0x1E },
};

struct Blanking {
	WORD hFront, hSync, hBack;
	WORD vFront, vSync, vBack;
	BYTE flags;
};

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

bool IsFpDispMode(const dispmode& dm)
{
	for (const auto& t : kTimings) {
		if (dm.size.cx == t.hActive && dm.size.cy == t.vActive) {
			return true;
		}
	}
	return false;
}

CString GetCurrentMonitor()
{
	CString name;
	CMonitors::GetNearestMonitor(AfxGetApp()->m_pMainWnd).GetName(name);
	return name;
}

std::vector<CString> GetMonitors()
{
	std::vector<CString> monitors;
	DISPLAY_DEVICEW dd = { sizeof(dd) };
	for (DWORD dev = 0; EnumDisplayDevicesW(nullptr, dev, &dd, 0); dev++) {
		DISPLAY_DEVICEW ddMon = { sizeof(ddMon) };
		for (DWORD devMon = 0; EnumDisplayDevicesW(dd.DeviceName, devMon, &ddMon, 0); devMon++) {
			if ((ddMon.StateFlags & DISPLAY_DEVICE_ACTIVE) && !(ddMon.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)) {
				monitors.emplace_back(dd.DeviceName);
				break;
			}
		}
	}
	return monitors;
}

// The monitor the full screen window goes to; the setting is empty until the Fullscreen page is saved
CString GetFullScreenMonitor()
{
	const CAppSettings& s = AfxGetAppSettings();
	if (s.strFullScreenMonitor.IsEmpty() || s.strFullScreenMonitor == L"Current") {
		return GetCurrentMonitor();
	}

	DISPLAY_DEVICEW dd = { sizeof(dd) };
	for (DWORD dev = 0; EnumDisplayDevicesW(nullptr, dev, &dd, 0); dev++) {
		DISPLAY_DEVICEW ddMon = { sizeof(ddMon) };
		for (DWORD devMon = 0; EnumDisplayDevicesW(dd.DeviceName, devMon, &ddMon, 0); devMon++) {
			if ((ddMon.StateFlags & DISPLAY_DEVICE_ACTIVE) && !(ddMon.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)
					&& s.strFullScreenMonitorID == RegExpParse(ddMon.DeviceID, LR"(MONITOR\\(\S*?)\\)")) {
				return dd.DeviceName;
			}
		}
	}

	for (const auto& name : GetMonitors()) {
		if (!name.CompareNoCase(s.strFullScreenMonitor)) {
			return name;
		}
	}

	return GetCurrentMonitor();
}

CString GetMonitorName(const CString& displayName)
{
	UINT32 numPaths = 0;
	UINT32 numModes = 0;
	std::vector<DISPLAYCONFIG_PATH_INFO> paths;
	std::vector<DISPLAYCONFIG_MODE_INFO> modes;
	LONG res;
	do {
		res = GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &numPaths, &numModes);
		if (res == ERROR_SUCCESS) {
			paths.resize(numPaths);
			modes.resize(numModes);
			res = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &numPaths, paths.data(), &numModes, modes.data(), nullptr);
		}
	} while (res == ERROR_INSUFFICIENT_BUFFER);

	if (res == ERROR_SUCCESS) {
		paths.resize(numPaths);
		for (const auto& path : paths) {
			DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {
				{ DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source), path.sourceInfo.adapterId, path.sourceInfo.id }, {},
			};
			if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || displayName.CompareNoCase(source.viewGdiDeviceName)) {
				continue;
			}
			DISPLAYCONFIG_TARGET_DEVICE_NAME target = {
				{ DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof(target), path.sourceInfo.adapterId, path.targetInfo.id }, {},
			};
			if (DisplayConfigGetDeviceInfo(&target.header) == ERROR_SUCCESS && target.monitorFriendlyDeviceName[0]) {
				CString name;
				name.Format(L"DISPLAY (%s) - %s", RegExpParse(displayName.GetString(), LR"(DISPLAY(\d+))").GetString(), target.monitorFriendlyDeviceName);
				return name;
			}
		}
	}

	return displayName;
}

unsigned GetAvailableModes(const CString& displayName)
{
	unsigned modes = 0;
	if (displayName.IsEmpty()) {
		return modes;
	}

	DEVMODEW dm = {};
	dm.dmSize = sizeof(dm);
	for (DWORD i = 0; EnumDisplaySettingsW(displayName, i, &dm); ++i) {
		if (dm.dmBitsPerPel != 32 || (dm.dmDisplayFlags & DM_INTERLACED)) {
			continue;
		}
		for (const auto& t : kTimings) {
			if (dm.dmPelsWidth == t.hActive && dm.dmPelsHeight == t.vActive && dm.dmDisplayFrequency == t.winFreq) {
				modes |= t.mode;
			}
		}
	}

	return modes;
}

CString FormatModes(unsigned modes, LPCWSTR separator)
{
	const CString hz = ResStr(IDS_HZ);
	CString str;
	for (const auto& t : kTimings) {
		if (modes & t.mode) {
			if (!str.IsEmpty()) {
				str += separator;
			}
			str.AppendFormat(L"%dx%d %s %s", (int)t.hActive, (int)t.vActive, t.rate, hz.GetString());
		}
	}
	return str;
}

// The blanking of the monitor's main resolution: its first detailed timing
static bool GetNativeBlanking(const std::vector<BYTE>& edid, Blanking& b)
{
	if (edid.size() < 128 || !(edid[54] || edid[55])) {
		return false;
	}
	const BYTE* d = &edid[54];
	const int hBlank = d[3] | ((d[4] & 0x0F) << 8);
	const int vBlank = d[6] | ((d[7] & 0x0F) << 8);
	const int hFront = d[8] | (((d[11] >> 6) & 3) << 8);
	const int hSync  = d[9] | (((d[11] >> 4) & 3) << 8);
	const int vFront = (d[10] >> 4) | (((d[11] >> 2) & 3) << 4);
	const int vSync  = (d[10] & 0x0F) | ((d[11] & 3) << 4);
	if ((d[17] & 0x80) || !hSync || !vSync || hFront + hSync > hBlank || vFront + vSync > vBlank) {
		return false;
	}
	b = { (WORD)hFront, (WORD)hSync, (WORD)(hBlank - hFront - hSync),
		  (WORD)vFront, (WORD)vSync, (WORD)(vBlank - vFront - vSync), (BYTE)(d[17] & 0x1E) };
	return true;
}

// Sent as an ordinary display mode, without the HDMI 3D InfoFrame, the HDMI 3D formats with their exact
// timings show no picture on some HDMI chains, while the blanking of the monitor's main resolution works.
static Timing GetTiming(unsigned mode, const Blanking* adaptive = nullptr)
{
	Timing t = kTimings[0];
	for (const auto& s : kTimings) {
		if (s.mode == mode) {
			t = s;
			break;
		}
	}

	if (adaptive && (mode & FP_MODES_HDMI_3D)) {
		Timing a = t;
		a.hFront = adaptive->hFront;
		a.hSync  = adaptive->hSync;
		a.hBack  = adaptive->hBack;
		a.vFront = adaptive->vFront;
		a.vSync  = adaptive->vSync;
		a.vBack  = adaptive->vBack;
		a.flags  = adaptive->flags;
		const double rate = ActualRefreshRate(a.winFreq);
		const double clock = rate * (a.hActive + a.hFront + a.hSync + a.hBack) * (a.vActive + a.vFront + a.vSync + a.vBack) / 10000.0;
		// Windows rounds the refresh rate down: a whole one must not get below
		const double units = (rate == a.winFreq) ? std::ceil(clock - 1e-6) : std::round(clock);
		if (units >= 1 && units <= 0xFFFF) {
			a.clock = (WORD)units;
			return a;
		}
	}

	return t;
}

static double GetRate(const Timing& t)
{
	const int hTotal = t.hActive + t.hFront + t.hSync + t.hBack;
	const int vTotal = t.vActive + t.vFront + t.vSync + t.vBack;
	return t.clock * 10000.0 / (hTotal * vTotal);
}

static unsigned GetDtdMode(const BYTE* d)
{
	const int clock   = d[0] | (d[1] << 8);
	const int hActive = d[2] | ((d[4] & 0xF0) << 4);
	const int hBlank  = d[3] | ((d[4] & 0x0F) << 8);
	const int vActive = d[5] | ((d[7] & 0xF0) << 4);
	const int vBlank  = d[6] | ((d[7] & 0x0F) << 8);
	if (!clock || (d[17] & 0x80) || !(hActive + hBlank) || !(vActive + vBlank)) {
		return 0;
	}

	const double rate = clock * 10000.0 / ((hActive + hBlank) * (vActive + vBlank));
	unsigned mode = 0;
	double bestDiff = 0.012;
	for (const auto& t : kTimings) {
		const double diff = std::abs(rate - GetRate(t));
		if (hActive == t.hActive && vActive == t.vActive && diff < bestDiff) {
			bestDiff = diff;
			mode = t.mode;
		}
	}
	return mode;
}

static void MakeDtd(const Timing& t, const BYTE* size, BYTE* d)
{
	const int hBlank = t.hFront + t.hSync + t.hBack;
	const int vBlank = t.vFront + t.vSync + t.vBack;

	d[0]  = (BYTE)(t.clock & 0xFF);
	d[1]  = (BYTE)(t.clock >> 8);
	d[2]  = (BYTE)(t.hActive & 0xFF);
	d[3]  = (BYTE)(hBlank & 0xFF);
	d[4]  = (BYTE)(((t.hActive >> 8) << 4) | (hBlank >> 8));
	d[5]  = (BYTE)(t.vActive & 0xFF);
	d[6]  = (BYTE)(vBlank & 0xFF);
	d[7]  = (BYTE)(((t.vActive >> 8) << 4) | (vBlank >> 8));
	d[8]  = (BYTE)(t.hFront & 0xFF);
	d[9]  = (BYTE)(t.hSync & 0xFF);
	d[10] = (BYTE)(((t.vFront & 0x0F) << 4) | (t.vSync & 0x0F));
	d[11] = (BYTE)(((t.hFront >> 8) << 6) | ((t.hSync >> 8) << 4) | ((t.vFront >> 4) << 2) | (t.vSync >> 4));
	d[12] = size[0];
	d[13] = size[1];
	d[14] = size[2];
	d[15] = 0;
	d[16] = 0;
	d[17] = t.flags;
}

static size_t GetHfEeodbOffset(const std::vector<BYTE>& edid)
{
	if (edid.size() < 256 || edid[128] != 0x02) {
		return 0;
	}

	const size_t end = 128 + std::min<size_t>(edid[130], 127);
	for (size_t off = 132; off + 2 < end; off += 1 + (edid[off] & 0x1F)) {
		if ((edid[off] >> 5) == 7 && (edid[off] & 0x1F) >= 2 && edid[off + 1] == 0x78) {
			return off + 2;
		}
	}
	return 0;
}

static size_t GetDeclaredBlocks(const std::vector<BYTE>& edid)
{
	const size_t eeodb = GetHfEeodbOffset(edid);
	return 1 + (eeodb ? edid[eeodb] : edid[126]);
}

static bool IsValidEdid(const std::vector<BYTE>& edid)
{
	static const BYTE header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
	return edid.size() >= 128 && edid.size() <= 128 * 8 && edid.size() % 128 == 0
		&& memcmp(edid.data(), header, sizeof(header)) == 0
		&& GetDeclaredBlocks(edid) == edid.size() / 128;
}

static std::vector<size_t> GetDtdOffsets(const std::vector<BYTE>& edid)
{
	std::vector<size_t> offsets;
	if (edid.size() < 128) {
		return offsets;
	}
	for (size_t off = 54; off < 126; off += 18) {
		if (edid[off] || edid[off + 1]) {
			offsets.push_back(off);
		}
	}
	for (size_t b = 128; b + 128 <= edid.size(); b += 128) {
		const size_t d = edid[b + 2];
		if (edid[b] != 0x02 || d < 4) {
			continue;
		}
		for (size_t off = b + d; off + 18 <= b + 127 && (edid[off] || edid[off + 1]); off += 18) {
			offsets.push_back(off);
		}
	}
	return offsets;
}

static unsigned GetEdidModes(const std::vector<BYTE>& edid)
{
	unsigned modes = 0;
	for (const size_t off : GetDtdOffsets(edid)) {
		modes |= GetDtdMode(&edid[off]);
	}
	return modes;
}

// The modes with other timings than the ones written now
static unsigned GetMismatchedModes(const std::vector<BYTE>& edid, const Blanking* adaptive)
{
	unsigned modes = 0;
	for (const size_t off : GetDtdOffsets(edid)) {
		if (const unsigned mode = GetDtdMode(&edid[off])) {
			BYTE dtd[18];
			MakeDtd(GetTiming(mode, adaptive), &edid[off + 12], dtd);
			if (memcmp(&edid[off], dtd, 12) || edid[off + 17] != dtd[17]) {
				modes |= mode;
			}
		}
	}
	return modes;
}

static void FixChecksums(std::vector<BYTE>& edid)
{
	for (size_t b = 0; b + 128 <= edid.size(); b += 128) {
		BYTE sum = 0;
		for (size_t i = b; i < b + 127; i++) {
			sum += edid[i];
		}
		edid[b + 127] = (BYTE)(0x100 - sum);
	}
}

static void RemoveModes(std::vector<BYTE>& edid, unsigned modes)
{
	for (size_t off = 72; off < 126; off += 18) {
		if ((edid[off] || edid[off + 1]) && (GetDtdMode(&edid[off]) & modes)) {
			std::fill(edid.begin() + off, edid.begin() + off + 18, 0);
			edid[off + 3] = 0x10;
		}
	}

	for (size_t b = 128; b + 128 <= edid.size();) {
		const size_t d = edid[b + 2];
		if (edid[b] == 0x02 && d >= 4) {
			bool bRemoved = false;
			for (size_t off = b + d; off + 18 <= b + 127 && (edid[off] || edid[off + 1]);) {
				if (GetDtdMode(&edid[off]) & modes) {
					std::move(edid.begin() + off + 18, edid.begin() + b + 127, edid.begin() + off);
					std::fill(edid.begin() + b + 127 - 18, edid.begin() + b + 127, 0);
					bRemoved = true;
				} else {
					off += 18;
				}
			}
			if (bRemoved && d == 4 && !edid[b + 4] && !edid[b + 5]) {
				const size_t eeodb = GetHfEeodbOffset(edid);
				edid.erase(edid.begin() + b, edid.begin() + b + 128);
				edid[eeodb ? eeodb : 126]--;
				continue;
			}
		}
		b += 128;
	}

	FixChecksums(edid);
}

static std::vector<size_t> GetFreeDtdSlots(const std::vector<BYTE>& edid, bool bDtdOnlyBlocks)
{
	std::vector<size_t> slots;
	for (size_t b = 128; b + 128 <= edid.size(); b += 128) {
		const size_t d = edid[b + 2];
		if (edid[b] != 0x02 || d < 4 || (d == 4) != bDtdOnlyBlocks) {
			continue;
		}
		size_t off = b + d;
		while (off + 18 <= b + 127 && (edid[off] || edid[off + 1])) {
			off += 18;
		}
		for (; off + 18 <= b + 127; off += 18) {
			if (std::any_of(edid.begin() + off, edid.begin() + off + 18, [](BYTE x) { return x != 0; })) {
				break;
			}
			slots.push_back(off);
		}
	}
	return slots;
}

static bool PutModes(std::vector<BYTE>& edid, unsigned modes, const Blanking* adaptive)
{
	BYTE size[3] = {};
	if (edid[54] || edid[55]) {
		memcpy(size, &edid[66], sizeof(size));
	}

	for (const size_t off : GetDtdOffsets(edid)) {
		const unsigned mode = GetDtdMode(&edid[off]);
		if (mode & modes) {
			MakeDtd(GetTiming(mode, adaptive), size, &edid[off]);
			modes &= ~mode;
		}
	}

	auto fill = [&](const std::vector<size_t>& slots) {
		for (const size_t off : slots) {
			if (!modes) {
				break;
			}
			const unsigned mode = modes & (0u - modes);
			MakeDtd(GetTiming(mode, adaptive), size, &edid[off]);
			modes &= ~mode;
		}
	};

	fill(GetFreeDtdSlots(edid, true));
	while (modes && edid.size() < 128 * 4) {
		const size_t eeodb = GetHfEeodbOffset(edid);
		edid.insert(edid.end(), 128, 0);
		BYTE* block = &edid[edid.size() - 128];
		block[0] = 0x02;
		block[1] = 0x03;
		block[2] = 0x04;
		edid[eeodb ? eeodb : 126]++;
		fill(GetFreeDtdSlots(edid, true));
	}
	fill(GetFreeDtdSlots(edid, false));

	FixChecksums(edid);

	return !modes;
}

static bool IsValidDevicePath(const CString& device)
{
	static const std::wregex re(LR"(DISPLAY\\[^\\\s]+\\[^\\\s]+)", std::regex_constants::icase);
	return std::regex_match(device.GetString(), re);
}

// "\\?\DISPLAY#<model>#<instance>#{<interface>}" -> "DISPLAY\<model>\<instance>"
static CString GetDevicePath(const DISPLAY_DEVICEW& ddMon)
{
	if (!(ddMon.StateFlags & DISPLAY_DEVICE_ACTIVE) || (ddMon.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)) {
		return {};
	}
	CString path(ddMon.DeviceID);
	if (path.Left(4) == L"\\\\?\\") {
		path.Delete(0, 4);
	}
	const int pos = path.ReverseFind(L'#');
	if (pos <= 0) {
		return {};
	}
	path.Truncate(pos);
	path.Replace(L'#', L'\\');
	return IsValidDevicePath(path) ? path : CString();
}

static bool GetMonitorDevice(const CString& displayName, CString& device)
{
	DISPLAY_DEVICEW dd = { sizeof(dd) };
	for (DWORD i = 0; EnumDisplayDevicesW(displayName, i, &dd, EDD_GET_DEVICE_INTERFACE_NAME); i++) {
		device = GetDevicePath(dd);
		if (!device.IsEmpty()) {
			return true;
		}
	}
	return false;
}

// The display name of the monitor may change when the display driver restarts
static CString FindDisplayName(const CString& device)
{
	DISPLAY_DEVICEW dd = { sizeof(dd) };
	for (DWORD dev = 0; EnumDisplayDevicesW(nullptr, dev, &dd, 0); dev++) {
		DISPLAY_DEVICEW ddMon = { sizeof(ddMon) };
		for (DWORD devMon = 0; EnumDisplayDevicesW(dd.DeviceName, devMon, &ddMon, EDD_GET_DEVICE_INTERFACE_NAME); devMon++) {
			if (!GetDevicePath(ddMon).CompareNoCase(device)) {
				return dd.DeviceName;
			}
		}
	}
	return {};
}

static CString GetDeviceParametersKey(const CString& device)
{
	return L"SYSTEM\\CurrentControlSet\\Enum\\" + device + L"\\Device Parameters";
}

static bool ReadEdid(const CString& device, std::vector<BYTE>& edid, std::vector<BYTE>& realEdid, bool& bOverride)
{
	edid.clear();
	realEdid.clear();
	bOverride = false;

	CRegKey key;
	if (key.Open(HKEY_LOCAL_MACHINE, GetDeviceParametersKey(device), KEY_READ) != ERROR_SUCCESS) {
		return false;
	}

	ULONG size = 0;
	if (key.QueryBinaryValue(L"EDID", nullptr, &size) == ERROR_SUCCESS && size >= 128) {
		edid.resize(size);
		if (key.QueryBinaryValue(L"EDID", edid.data(), &size) != ERROR_SUCCESS) {
			size = 0;
		}
		edid.resize(size / 128 * 128);
		if (edid.size() >= 128 && edid.size() >= GetDeclaredBlocks(edid) * 128) {
			realEdid.assign(edid.begin(), edid.begin() + GetDeclaredBlocks(edid) * 128);
		}
	}

	CRegKey keyOverride;
	if (keyOverride.Open(key, L"EDID_OVERRIDE", KEY_READ) == ERROR_SUCCESS) {
		WCHAR name[16];
		for (DWORD i = 0; ; i++) {
			DWORD nameLen = (DWORD)std::size(name);
			DWORD type = 0;
			DWORD dataSize = 0;
			const LSTATUS ls = RegEnumValueW(keyOverride, i, name, &nameLen, nullptr, &type, nullptr, &dataSize);
			if (ls != ERROR_SUCCESS && ls != ERROR_MORE_DATA) {
				break;
			}
			// ERROR_MORE_DATA: a long name, not a block number
			if (ls != ERROR_SUCCESS || type != REG_BINARY || !dataSize || dataSize % 128 || !name[0]) {
				continue;
			}
			wchar_t* end = nullptr;
			const unsigned long block = wcstoul(name, &end, 10);
			if (*end || block > 7) {
				continue;
			}
			std::vector<BYTE> data(dataSize);
			ULONG dataLen = dataSize;
			if (keyOverride.QueryBinaryValue(name, data.data(), &dataLen) != ERROR_SUCCESS || dataLen != dataSize) {
				continue;
			}
			const size_t off = block * 128;
			if (edid.size() < off + data.size()) {
				edid.resize(off + data.size());
			}
			std::copy(data.begin(), data.end(), edid.begin() + off);
			bOverride = true;
		}
	}

	if (edid.size() >= 128) {
		const size_t blocks = GetDeclaredBlocks(edid);
		if (edid.size() > blocks * 128) {
			edid.resize(blocks * 128);
		}
	}

	return IsValidEdid(edid);
}

// Windows may list one timing under two rounded rates (23 and 24 Hz), so a mode exists only if the EDID has it
unsigned GetExistingModes(const CString& displayName)
{
	const unsigned available = GetAvailableModes(displayName);

	CString device;
	std::vector<BYTE> edid;
	std::vector<BYTE> realEdid;
	bool bOverride = false;
	if (GetMonitorDevice(displayName, device) && ReadEdid(device, edid, realEdid, bOverride)) {
		return available & GetEdidModes(edid);
	}
	return available;
}

static bool HexToBytes(const CString& hex, std::vector<BYTE>& bytes)
{
	auto digit = [](wchar_t c) {
		return (c >= L'0' && c <= L'9') ? c - L'0' : (c >= L'A' && c <= L'F') ? c - L'A' + 10 : (c >= L'a' && c <= L'f') ? c - L'a' + 10 : -1;
	};

	bytes.clear();
	if (hex.GetLength() % 2) {
		return false;
	}
	for (int i = 0; i < hex.GetLength(); i += 2) {
		const int hi = digit(hex[i]);
		const int lo = digit(hex[i + 1]);
		if (hi < 0 || lo < 0) {
			return false;
		}
		bytes.push_back((BYTE)((hi << 4) | lo));
	}
	return true;
}

// false after WM_QUIT: it is posted again for the main loop, so the caller must stop waiting for messages
static bool PumpMessages()
{
	MSG msg;
	while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
		if (msg.message == WM_QUIT) {
			PostQuitMessage((int)msg.wParam);
			return false;
		}
		if ((msg.message >= WM_KEYFIRST && msg.message <= WM_KEYLAST)
				|| (msg.message >= WM_MOUSEFIRST && msg.message <= WM_MOUSELAST)
				|| (msg.message >= WM_NCMOUSEMOVE && msg.message <= WM_NCXBUTTONDBLCLK)) {
			continue;
		}
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
	return true;
}

using SavedWindows = std::vector<std::pair<HWND, WINDOWPLACEMENT>>;

static SavedWindows SaveWindows()
{
	SavedWindows windows;
	EnumThreadWindows(GetCurrentThreadId(), [](HWND hWnd, LPARAM lParam) -> BOOL {
		WINDOWPLACEMENT wp = { sizeof(wp) };
		if (IsWindowVisible(hWnd) && GetWindowPlacement(hWnd, &wp)) {
			reinterpret_cast<SavedWindows*>(lParam)->emplace_back(hWnd, wp);
		}
		return TRUE;
	}, (LPARAM)&windows);
	return windows;
}

static void RestoreWindows(const SavedWindows& windows)
{
	for (const auto& [hWnd, wp] : windows) {
		WINDOWPLACEMENT cur = { sizeof(cur) };
		if (IsWindow(hWnd) && GetWindowPlacement(hWnd, &cur)
				&& (cur.showCmd != wp.showCmd || !EqualRect(&cur.rcNormalPosition, &wp.rcNormalPosition))) {
			SetWindowPlacement(hWnd, &wp);
		}
	}
}

static void ActivateWindow(HWND hWnd)
{
	const HWND hForeground = GetForegroundWindow();
	// attaching to the input of a hung window would hang this thread too
	if (!hWnd || hForeground == hWnd || SetForegroundWindow(hWnd) || !hForeground || IsHungAppWindow(hForeground)) {
		return;
	}
	const DWORD foreThread = GetWindowThreadProcessId(hForeground, nullptr);
	const DWORD thisThread = GetCurrentThreadId();
	if (foreThread && foreThread != thisThread && AttachThreadInput(foreThread, thisThread, TRUE)) {
		SetForegroundWindow(hWnd);
		AttachThreadInput(foreThread, thisThread, FALSE);
	}
}

static HWND FindOwnedDialog(HWND hOwner)
{
	std::pair<HWND, HWND> param(hOwner, nullptr);
	EnumThreadWindows(GetCurrentThreadId(), [](HWND hWnd, LPARAM lParam) -> BOOL {
		auto& p = *reinterpret_cast<std::pair<HWND, HWND>*>(lParam);
		WCHAR className[16] = {};
		if (GetWindow(hWnd, GW_OWNER) == p.first && GetClassNameW(hWnd, className, (int)std::size(className))
				&& !wcscmp(className, L"#32770")) {
			p.second = hWnd;
			return FALSE;
		}
		return TRUE;
	}, (LPARAM)&param);
	return param.second;
}

class CFramePackingWaitDlg : public CTaskDialog
{
	const HWND m_hOwner;
	const HANDLE m_hProcess;
	const SavedWindows& m_windows;
	const CSize m_screen;
	const ULONGLONG m_start;
	HWND m_hDlg = nullptr;
	bool m_bDone = false;

public:
	CFramePackingWaitDlg(HWND hOwner, HANDLE hProcess, const SavedWindows& windows)
		: CTaskDialog(ResStr(IDS_FRAMEPACKING_WAIT), L"", AfxGetAppName(), TDCBF_CANCEL_BUTTON,
					  TDF_CALLBACK_TIMER | TDF_POSITION_RELATIVE_TO_WINDOW)
		, m_hOwner(hOwner)
		, m_hProcess(hProcess)
		, m_windows(windows)
		, m_screen(GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN))
		, m_start(GetTickCount64())
	{
		SetDialogWidth(200);
		SetProgressBarMarquee(TRUE, 30);
		SetCommonButtonOptions(TDCBF_CANCEL_BUTTON);
	}

	bool IsDone() const { return m_bDone; }

private:
	HRESULT OnTimer(_In_ long) override
	{
		try {
			if (!m_hDlg) {
				m_hDlg = FindOwnedDialog(m_hOwner);
			}
			if (!m_bDone && WaitForSingleObject(m_hProcess, 0) == WAIT_OBJECT_0) {
				m_bDone = true;
				SetCommonButtonOptions(0);
				ClickCommandControl(IDCANCEL);
				return S_OK;
			}
			if (CSize(GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN)) == m_screen) {
				RestoreWindows(m_windows);
			}
			ActivateWindow(m_hDlg);
		} catch (CException* e) {
			e->Delete();
		}
		return S_OK;
	}

	HRESULT OnCommandControlClick(_In_ int) override
	{
		// interrupting the driver restart is unsafe, but a hung helper must not hang the player
		return (m_bDone || GetTickCount64() - m_start > 120000) ? S_OK : S_FALSE;
	}
};

static void Delay(DWORD ms)
{
	const ULONGLONG end = GetTickCount64() + ms;
	bool bPump = true;
	for (ULONGLONG now = GetTickCount64(); now < end; now = GetTickCount64()) {
		if (!bPump) {
			Sleep((DWORD)(end - now));
		} else if (MsgWaitForMultipleObjects(0, nullptr, FALSE, (DWORD)(end - now), QS_ALLINPUT) == WAIT_OBJECT_0) {
			bPump = PumpMessages();
		}
	}
}

// returns as soon as any of the modes appears
static unsigned WaitForModes(const CString& device, unsigned modes, DWORD timeout)
{
	for (DWORD waited = 0; ; waited += 500) {
		const CString displayName = FindDisplayName(device);
		const unsigned available = displayName.IsEmpty() ? 0 : GetAvailableModes(displayName);
		if ((available & modes) || waited >= timeout) {
			return available;
		}
		Delay(500);
	}
}

#ifndef _WIN64
// SetupAPI does not change devices from a 32-bit process on 64-bit Windows (ERROR_IN_WOW64)
static int RunRestartHelper64(const CString& device)
{
	const CString helper = GetProgramDir() + L"MPCBEDisplayRestart64.exe";
	CString cmdLine;
	cmdLine.Format(L"\"%s\" \"%s\"", helper.GetString(), device.GetString());

	STARTUPINFOW si = { sizeof(si) };
	PROCESS_INFORMATION pi = {};
	if (!CreateProcessW(helper, cmdLine.GetBuffer(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
		return DisplayAdapterRestart::DAR_FAILED;
	}
	CloseHandle(pi.hThread);
	WaitForSingleObject(pi.hProcess, INFINITE);
	DWORD code = DisplayAdapterRestart::DAR_FAILED;
	GetExitCodeProcess(pi.hProcess, &code);
	CloseHandle(pi.hProcess);
	return (int)code;
}
#endif

static int RestartAdapter(const CString& device)
{
#ifdef _WIN64
	const int result = DisplayAdapterRestart::RestartMonitorAdapter(device);
#else
	const int result = SysVersion::IsW64() ? RunRestartHelper64(device) : DisplayAdapterRestart::RestartMonitorAdapter(device);
#endif
	switch (result) {
	case DisplayAdapterRestart::DAR_OK:       return FPE_OK;
	case DisplayAdapterRestart::DAR_DISABLED: return FPE_DISABLED;
	default:                                  return FPE_RESTART;
	}
}

static bool WriteEdidOverride(const CString& device, const std::vector<BYTE>& edid)
{
	CRegKey key;
	if (key.Open(HKEY_LOCAL_MACHINE, GetDeviceParametersKey(device), KEY_READ | KEY_WRITE) != ERROR_SUCCESS) {
		return false;
	}

	const LSTATUS ls = key.RecurseDeleteKey(L"EDID_OVERRIDE");
	if (ls != ERROR_SUCCESS && ls != ERROR_FILE_NOT_FOUND) {
		return false;
	}

	if (!edid.empty()) {
		CRegKey keyOverride;
		if (keyOverride.Create(key, L"EDID_OVERRIDE") != ERROR_SUCCESS) {
			return false;
		}
		for (size_t i = 0; i < edid.size() / 128; i++) {
			if (keyOverride.SetBinaryValue(std::to_wstring(i).c_str(), &edid[i * 128], 128) != ERROR_SUCCESS) {
				return false;
			}
		}
	}

	return true;
}

int ApplyEdidOverride(const CString& displayName, const CString& newEdid, const CString& oldEdid)
{
	CString device;
	std::vector<BYTE> edid;
	std::vector<BYTE> edidOld;
	if (!GetMonitorDevice(displayName, device)
			|| (newEdid != L"-" && (!HexToBytes(newEdid, edid) || !IsValidEdid(edid)))
			|| (oldEdid != L"-" && (!HexToBytes(oldEdid, edidOld) || !IsValidEdid(edidOld)))) {
		return FPE_ARGS;
	}

	if (!WriteEdidOverride(device, edid)) {
		WriteEdidOverride(device, edidOld);
		return FPE_REGISTRY;
	}

	int result = RestartAdapter(device);
	// a slow receiver in the HDMI chain may take a while to report the modes
	const unsigned fpModes = GetEdidModes(edid);
	if (result == FPE_OK && fpModes && !(WaitForModes(device, fpModes, 20000) & fpModes)) {
		result = FPE_UNAVAILABLE;
	}
	if (result == FPE_OK) {
		return FPE_OK;
	}

	// the new EDID could not be checked or does not work: nothing of it may stay
	if (!WriteEdidOverride(device, edidOld)) {
		return FPE_ROLLBACK;
	}
	if (result == FPE_UNAVAILABLE && RestartAdapter(device) == FPE_DISABLED) {
		return FPE_DISABLED;
	}
	return result;
}

static int RunElevated(HWND hOwner, const CString& displayName, const CString& newEdid, const CString& oldEdid, const SavedWindows& windows)
{
	CString params;
	params.Format(L"/fpedid \"%s\" %s %s", displayName.GetString(), newEdid.GetString(), oldEdid.GetString());
	const CString program = GetProgramPath();

	SHELLEXECUTEINFOW sei = { sizeof(sei) };
	sei.fMask        = SEE_MASK_NOCLOSEPROCESS;
	sei.hwnd         = hOwner;
	sei.lpVerb       = L"runas";
	sei.lpFile       = program;
	sei.lpParameters = params;
	sei.nShow        = SW_HIDE;

	if (!ShellExecuteExW(&sei)) {
		return GetLastError() == ERROR_CANCELLED ? FPE_CANCELLED : FPE_LAUNCH;
	}
	if (!sei.hProcess) {
		return FPE_LAUNCH;
	}

	bool bShown = false;
	bool bDone = false;
	try {
		CFramePackingWaitDlg dlg(hOwner, sei.hProcess, windows);
		dlg.DoModal(hOwner);
		bShown = true;
		bDone = dlg.IsDone();
	} catch (CException* e) {
		e->Delete();
	}
	if (bShown && !bDone) {
		CloseHandle(sei.hProcess);
		return FPE_TIMEOUT;
	}

	bool bPump = true;
	while (bPump && MsgWaitForMultipleObjects(1, &sei.hProcess, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) {
		bPump = PumpMessages();
	}
	if (!bPump) {
		WaitForSingleObject(sei.hProcess, INFINITE);
	}

	DWORD code = FPE_LAUNCH;
	GetExitCodeProcess(sei.hProcess, &code);
	CloseHandle(sei.hProcess);
	return (int)code;
}

ApplyStatus ApplyModes(HWND hOwner, CString& displayName, unsigned modes, int blanking, bool bBlankingChanged, unsigned& failed, const std::function<void(bool)>& onDriverRestart)
{
	failed = 0;
	modes &= FP_MODES_ALL;

	CString device;
	std::vector<BYTE> edid;
	std::vector<BYTE> realEdid;
	bool bOverride = false;
	if (displayName.IsEmpty() || !GetMonitorDevice(displayName, device) || !ReadEdid(device, edid, realEdid, bOverride)) {
		AfxMessageBox(ResStr(IDS_FRAMEPACKING_NOEDID), MB_ICONERROR);
		return FP_APPLY_FAILED;
	}

	Blanking native;
	const Blanking* adaptive = (blanking == FP_BLANKING_ADAPTIVE && GetNativeBlanking(edid, native)) ? &native : nullptr;

	const unsigned edidModes = GetEdidModes(edid);
	const unsigned available = GetAvailableModes(displayName);
	const unsigned existing  = edidModes & available;
	const unsigned add       = modes & ~existing;
	// the modes the driver did not accept are removed as well, except the monitor's own ones
	const unsigned remove    = edidModes & ~modes & (available | ~GetEdidModes(realEdid));

	const unsigned mismatched = GetMismatchedModes(edid, adaptive) & modes & ~add;
	unsigned overwrite = bBlankingChanged ? (mismatched & FP_MODES_HDMI_3D) : 0;
	if (add) {
		if (const unsigned other = mismatched & ~overwrite) {
			CString msg;
			msg.Format(ResStr(IDS_FRAMEPACKING_EXISTING), FormatModes(other, L"\n").GetString());
			const int answer = AfxMessageBox(msg, MB_YESNOCANCEL | MB_ICONQUESTION);
			if (answer == IDCANCEL) {
				return FP_APPLY_REJECTED;
			}
			if (answer == IDYES) {
				overwrite |= other;
			}
		}
	}
	if (!add && !remove && !overwrite) {
		return FP_APPLY_DONE;
	}

	std::vector<BYTE> edidNew = edid;
	RemoveModes(edidNew, remove);
	if (!PutModes(edidNew, add | overwrite, adaptive)) {
		AfxMessageBox(ResStr(IDS_FRAMEPACKING_NOSPACE), MB_ICONERROR);
		return FP_APPLY_REJECTED;
	}

	if (onDriverRestart) {
		onDriverRestart(true);
	}
	const SavedWindows windows = SaveWindows();
	const int code = RunElevated(hOwner, displayName,
								 edidNew == realEdid ? CString(L"-") : BinToCString(edidNew.data(), edidNew.size()),
								 bOverride ? BinToCString(edid.data(), edid.size()) : CString(L"-"), windows);
	RestoreWindows(windows);
	ActivateWindow(hOwner);
	if (onDriverRestart) {
		onDriverRestart(false);
	}

	const CString newName = FindDisplayName(device);
	if (!newName.IsEmpty()) {
		displayName = newName;
	}

	const unsigned written = add | overwrite;
	switch (code) {
	case FPE_OK:
		break;
	case FPE_CANCELLED:
		return FP_APPLY_FAILED;
	case FPE_UNAVAILABLE: {
		// none of the modes appeared, and the old EDID is back
		const unsigned tried = written ? written : modes;
		CString msg;
		msg.Format(ResStr((tried & (tried - 1)) ? IDS_FRAMEPACKING_UNAVAILABLE2 : IDS_FRAMEPACKING_UNAVAILABLE), FormatModes(tried, L", ").GetString());
		AfxMessageBox(msg, MB_ICONERROR);
		failed = written & ~GetExistingModes(displayName);
		return FP_APPLY_DONE;
	}
	case FPE_RESTART:
		AfxMessageBox(ResStr(IDS_FRAMEPACKING_NORESTART), MB_ICONERROR);
		return FP_APPLY_FAILED;
	case FPE_DISABLED:
		AfxMessageBox(ResStr(IDS_FRAMEPACKING_DISABLED), MB_ICONERROR);
		return FP_APPLY_FAILED;
	default: {
		CString msg;
		msg.Format(ResStr(IDS_FRAMEPACKING_ERROR), code);
		AfxMessageBox(msg, MB_ICONERROR);
		return FP_APPLY_FAILED;
	}
	}

	unsigned after;
	{
		CWaitCursor wait;
		after = GetAvailableModes(displayName);
		for (int i = 0; i < 10 && (written & ~after); i++) {
			Delay(500);
			after = GetAvailableModes(displayName);
		}
	}
	RestoreWindows(windows);
	ActivateWindow(hOwner);

	failed = written & ~after;
	CString msg;
	auto append = [&](UINT id, unsigned modes) {
		if (modes) {
			CString str;
			str.Format(ResStr(id), FormatModes(modes, L"\n").GetString());
			if (!msg.IsEmpty()) {
				msg += L"\n\n";
			}
			msg += str;
		}
	};
	append(IDS_FRAMEPACKING_CREATED, written & after);
	append(IDS_FRAMEPACKING_REMOVED, remove & existing);
	append(IDS_FRAMEPACKING_NOTCREATED, failed);
	if (!msg.IsEmpty()) {
		AfxMessageBox(msg, failed ? MB_ICONWARNING : MB_ICONINFORMATION);
	}

	return FP_APPLY_DONE;
}

} // namespace FramePacking3DFullscreen
