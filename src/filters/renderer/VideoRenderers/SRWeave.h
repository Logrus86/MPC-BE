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

#include "ISRWeaver.h"

// Weaving of the video rectangle for glasses-free 3D displays (LeiaSR), see ISRWeaver.h.
class CSRWeave
{
public:
	~CSRWeave();

	// pSource holds the left and right views in videoRect, one above the other or side by side.
	// Shows the left view if weaving is not possible or another application is active.
	HRESULT Weave(IDirect3DDevice9Ex* pDevice, HWND hWnd, IDirect3DTexture9* pSource, const CRect& videoRect, bool bTopBottom, IDirect3DSurface9* pRenderTarget);

	void InvalidateDeviceObjects();
	void RestoreDeviceObjects();
	void Release();

private:
	ISRWeaverDX9* m_pWeaver = nullptr;
	IDirect3DDevice9Ex* m_pWeaverDevice = nullptr; // not referenced, only to notice a new device
	HWND m_hWeaverWnd = nullptr;
	ULONGLONG m_nextCreateTime = 0;

	CComPtr<IDirect3DTexture9> m_pViewsTexture;
	CSize m_viewSize;
	D3DFORMAT m_viewFormat = D3DFMT_UNKNOWN;
	bool m_bInputSet = false;

	CComPtr<IDirect3DStateBlock9> m_pStateBlock;

	bool CreateWeaver(IDirect3DDevice9Ex* pDevice, HWND hWnd);
	void ReleaseWeaver();
};
