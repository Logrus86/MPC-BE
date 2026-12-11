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

#include <d3d9.h>

// Weaving for glasses-free 3D displays with the LeiaSR runtime (Simulated Reality).
// The SDK is used only by MPCBESRWeaver64.dll, the player loads it when needed.

#define SRWEAVER_DLL_NAME    L"MPCBESRWeaver64.dll"
#define SRWEAVER_CREATE_FUNC "CreateSRWeaverDX9"

struct ISRWeaverDX9
{
	virtual void Release() = 0;

	// Side-by-side views: the left view is in the left half of the texture.
	virtual bool SetInput(IDirect3DTexture9* pTexture, int viewWidth, int viewHeight, D3DFORMAT format) = 0;

	// Weaves into the current render target within the current viewport.
	virtual bool Weave() = 0;

	// Before and after IDirect3DDevice9::Reset().
	virtual void InvalidateDeviceObjects() = 0;
	virtual void RestoreDeviceObjects() = 0;

	// false after the SR service has restarted: the weaver must be created again.
	virtual bool IsValid() = 0;

	virtual bool IsOnSRDisplay(HWND hWnd) = 0;

	// The lens covers the whole display.
	virtual void EnableLens(bool bEnable) = 0;
};

// Returns nullptr if the SR service or the SR display is not available.
typedef ISRWeaverDX9* (WINAPI* PFN_CREATESRWEAVERDX9)(IDirect3DDevice9* pDevice, HWND hWnd);
