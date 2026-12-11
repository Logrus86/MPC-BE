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

// The 32-bit player runs this to restart the display adapter on 64-bit Windows:
// SetupAPI does not change devices from a 32-bit process there (ERROR_IN_WOW64).

#include "../mplayerc/DisplayAdapterRestart.h"
#include <shellapi.h>

int WINAPI wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int)
{
	int result = DisplayAdapterRestart::DAR_FAILED;

	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (argv) {
		if (argc == 2 && !_wcsnicmp(argv[1], L"DISPLAY\\", 8)) {
			result = DisplayAdapterRestart::RestartMonitorAdapter(argv[1]);
		}
		LocalFree(argv);
	}

	return result;
}
