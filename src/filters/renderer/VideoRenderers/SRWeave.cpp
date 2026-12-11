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
#include "SRWeave.h"
#include "DSUtil/FileHandle.h"

static PFN_CREATESRWEAVERDX9 GetCreateFunction()
{
#ifdef _WIN64
	// loaded once and never unloaded: the SR runtime keeps its own threads
	static const PFN_CREATESRWEAVERDX9 pfnCreate = [] {
		const HMODULE hModule = LoadLibraryW(GetProgramDir() + SRWEAVER_DLL_NAME);
		DLogIf(!hModule, L"CSRWeave: %s is not loaded", SRWEAVER_DLL_NAME);
		return hModule ? (PFN_CREATESRWEAVERDX9)GetProcAddress(hModule, SRWEAVER_CREATE_FUNC) : nullptr;
	}();
	return pfnCreate;
#else
	return nullptr;
#endif
}

static void SetCopyStates(IDirect3DDevice9Ex* pDevice, IDirect3DTexture9* pTexture, D3DTEXTUREFILTERTYPE filter)
{
	pDevice->SetPixelShader(nullptr);
	pDevice->SetVertexShader(nullptr);
	pDevice->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);

	pDevice->SetTexture(0, pTexture);
	pDevice->SetSamplerState(0, D3DSAMP_MAGFILTER, filter);
	pDevice->SetSamplerState(0, D3DSAMP_MINFILTER, filter);
	pDevice->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
	pDevice->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
	pDevice->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
	pDevice->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
	pDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
	pDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	pDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
	pDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
	pDevice->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
	pDevice->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

	pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
	pDevice->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
	pDevice->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
	pDevice->SetRenderState(D3DRS_LIGHTING, FALSE);
	pDevice->SetRenderState(D3DRS_ZENABLE, FALSE);
	pDevice->SetRenderState(D3DRS_STENCILENABLE, FALSE);
	pDevice->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
	pDevice->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
	pDevice->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA);
}

static void DrawQuad(IDirect3DDevice9Ex* pDevice, const CRect& srcRect, const D3DSURFACE_DESC& srcDesc, const CRect& dstRect)
{
	struct VERTEX {
		float x, y, z, rhw;
		float u, v;
	};

	// -0.5: Direct3D 9 pixel centers are at integer coordinates
	const float l = dstRect.left - 0.5f;
	const float t = dstRect.top - 0.5f;
	const float r = dstRect.right - 0.5f;
	const float b = dstRect.bottom - 0.5f;

	const float u0 = (float)srcRect.left / srcDesc.Width;
	const float v0 = (float)srcRect.top / srcDesc.Height;
	const float u1 = (float)srcRect.right / srcDesc.Width;
	const float v1 = (float)srcRect.bottom / srcDesc.Height;

	const VERTEX v[] = {
		{ l, t, 0.5f, 1.0f, u0, v0 },
		{ r, t, 0.5f, 1.0f, u1, v0 },
		{ l, b, 0.5f, 1.0f, u0, v1 },
		{ r, b, 0.5f, 1.0f, u1, v1 },
	};

	pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(VERTEX));
}

CSRWeave::~CSRWeave()
{
	Release();
}

bool CSRWeave::CreateWeaver(IDirect3DDevice9Ex* pDevice, HWND hWnd)
{
	if (const auto pfnCreate = GetCreateFunction()) {
		m_pWeaver = pfnCreate(pDevice, hWnd);
	}
	m_pWeaverDevice = pDevice;
	m_hWeaverWnd = hWnd;
	m_bInputSet = false;

	DLog(L"CSRWeave::CreateWeaver() : %s", m_pWeaver ? L"OK" : L"the SR service or display is not available");
	return m_pWeaver != nullptr;
}

void CSRWeave::ReleaseWeaver()
{
	if (m_pWeaver) {
		m_pWeaver->Release();
		m_pWeaver = nullptr;
	}
	m_pWeaverDevice = nullptr;
	m_hWeaverWnd = nullptr;
	m_bInputSet = false;
}

void CSRWeave::Release()
{
	ReleaseWeaver();
	m_pViewsTexture.Release();
	m_pStateBlock.Release();
	m_nextCreateTime = 0;
}

void CSRWeave::InvalidateDeviceObjects()
{
	if (m_pWeaver) {
		m_pWeaver->InvalidateDeviceObjects();
	}
	m_pStateBlock.Release();
}

void CSRWeave::RestoreDeviceObjects()
{
	if (m_pWeaver) {
		m_pWeaver->RestoreDeviceObjects();
	}
}

HRESULT CSRWeave::Weave(IDirect3DDevice9Ex* pDevice, HWND hWnd, IDirect3DTexture9* pSource, const CRect& videoRect, bool bTopBottom, IDirect3DSurface9* pRenderTarget)
{
	const CSize viewSize = bTopBottom
		? CSize(videoRect.Width(), videoRect.Height() / 2)
		: CSize(videoRect.Width() / 2, videoRect.Height());
	if (!pDevice || !pSource || !pRenderTarget || viewSize.cx <= 0 || viewSize.cy <= 0) {
		return E_INVALIDARG;
	}

	const CRect leftRect(videoRect.TopLeft(), viewSize);
	const CRect rightRect = bTopBottom ? leftRect + CPoint(0, viewSize.cy) : leftRect + CPoint(viewSize.cx, 0);

	if (m_pWeaver && (m_pWeaverDevice != pDevice || m_hWeaverWnd != hWnd || !m_pWeaver->IsValid())) {
		ReleaseWeaver();
		m_nextCreateTime = 0;
	}
	if (!m_pWeaver && GetTickCount64() >= m_nextCreateTime && !CreateWeaver(pDevice, hWnd)) {
		// the SR service may be starting
		m_nextCreateTime = GetTickCount64() + 5000;
	}

	D3DSURFACE_DESC srcDesc = {};
	D3DSURFACE_DESC rtDesc = {};
	pSource->GetLevelDesc(0, &srcDesc);
	pRenderTarget->GetDesc(&rtDesc);

	if (!m_pStateBlock) {
		pDevice->CreateStateBlock(D3DSBT_ALL, &m_pStateBlock);
	}
	if (m_pStateBlock) {
		m_pStateBlock->Capture();
	}

	bool bWoven = false;

	// the viewport must lie within the render target
	const bool bInside = videoRect.left >= 0 && videoRect.top >= 0
		&& videoRect.right <= (LONG)rtDesc.Width && videoRect.bottom <= (LONG)rtDesc.Height;

	// The lens covers the whole display and makes the rest of the screen shimmer,
	// so it is on only while the player is the active application.
	bool bActive = false;
	if (const HWND hForeground = GetForegroundWindow()) {
		DWORD processId = 0;
		GetWindowThreadProcessId(hForeground, &processId);
		bActive = processId == GetCurrentProcessId();
	}

	const bool bWeave = m_pWeaver && bInside && bActive && m_pWeaver->IsOnSRDisplay(hWnd);
	if (m_pWeaver) {
		m_pWeaver->EnableLens(bWeave);
	}

	if (bWeave) {
		if (m_pViewsTexture && (m_viewSize != viewSize || m_viewFormat != srcDesc.Format)) {
			m_pViewsTexture.Release();
		}
		if (!m_pViewsTexture && SUCCEEDED(pDevice->CreateTexture(viewSize.cx * 2, viewSize.cy, 1, D3DUSAGE_RENDERTARGET, srcDesc.Format, D3DPOOL_DEFAULT, &m_pViewsTexture, nullptr))) {
			m_viewSize = viewSize;
			m_viewFormat = srcDesc.Format;
			m_bInputSet = false;
		}

		CComPtr<IDirect3DSurface9> pViewsSurface;
		if (m_pViewsTexture && SUCCEEDED(m_pViewsTexture->GetSurfaceLevel(0, &pViewsSurface))) {
			// the weaver takes the views side by side
			pDevice->SetRenderTarget(0, pViewsSurface);
			SetCopyStates(pDevice, pSource, D3DTEXF_POINT);
			DrawQuad(pDevice, leftRect, srcDesc, CRect(CPoint(0, 0), viewSize));
			DrawQuad(pDevice, rightRect, srcDesc, CRect(CPoint(viewSize.cx, 0), viewSize));
			pDevice->SetTexture(0, nullptr);

			if (!m_bInputSet) {
				m_bInputSet = m_pWeaver->SetInput(m_pViewsTexture, viewSize.cx, viewSize.cy, srcDesc.Format);
			}

			pDevice->SetRenderTarget(0, pRenderTarget);
			// after SetRenderTarget(): it resets the viewport to the whole target
			const D3DVIEWPORT9 viewport = { (DWORD)videoRect.left, (DWORD)videoRect.top, (DWORD)videoRect.Width(), (DWORD)videoRect.Height(), 0.0f, 1.0f };
			if (m_bInputSet && SUCCEEDED(pDevice->SetViewport(&viewport))) {
				bWoven = m_pWeaver->Weave();
			}
		}
	}

	if (!bWoven) {
		// 2D: the left view on the whole video rectangle
		pDevice->SetRenderTarget(0, pRenderTarget);
		SetCopyStates(pDevice, pSource, D3DTEXF_LINEAR);
		DrawQuad(pDevice, leftRect, srcDesc, videoRect);
		pDevice->SetTexture(0, nullptr);
	}

	if (m_pStateBlock) {
		m_pStateBlock->Apply();
	}
	// the subsequent drawing goes to the whole render target
	pDevice->SetRenderTarget(0, pRenderTarget);

	return S_OK;
}
