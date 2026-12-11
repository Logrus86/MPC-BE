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

// The only module that uses the LeiaSR SDK: the player does not depend on it.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <new>

#define SRDISPLAY_LAZYBINDING
#include "sr/utility/exception.h"
#include "sr/management/srcontext.h"
#include "sr/sense/core/inputstream.h"
#include "sr/sense/system/systemsense.h"
#include "sr/sense/display/switchablehint.h"
#include "sr/world/display/display.h"
#include "sr/weaver/dx9weaver.h"

#include "../../../include/ISRWeaver.h"

namespace
{
	class CSystemEventListener : public SR::SystemEventListener
	{
	public:
		SR::InputStream<SR::SystemEventStream> stream;
		std::atomic<bool> bContextInvalid = false;

		void accept(const SR::SystemEvent& event) override
		{
			if (event.eventType == SR_eventType::ContextInvalid) {
				bContextInvalid = true;
			}
		}
	};

	class CSRWeaverDX9 final : public ISRWeaverDX9
	{
		SR::SRContext*          m_pContext  = nullptr;
		SR::IDX9Weaver1*        m_pWeaver   = nullptr;
		SR::SwitchableLensHint* m_pLensHint = nullptr; // owned by the context
		bool                    m_bLensEnabled = false;
		CSystemEventListener*   m_pListener = nullptr;

		RECT      m_rcDisplay        = {};
		bool      m_bDisplayUnknown  = false;
		ULONGLONG m_nextDisplayCheck = 0;

		void Cleanup()
		{
			if (m_pWeaver) {
				try { m_pWeaver->destroy(); } catch (...) {}
				m_pWeaver = nullptr;
			}
			if (m_pLensHint) {
				try { m_pLensHint->disable(); } catch (...) {}
				m_pLensHint = nullptr;
			}
			delete m_pListener;
			m_pListener = nullptr;
			if (m_pContext) {
				try { SR::SRContext::deleteSRContext(m_pContext); } catch (...) {}
				m_pContext = nullptr;
			}
		}

		void SetColorConversion()
		{
			// sRGB conversion in the weaver shader works with any texture and back buffer format
			m_pWeaver->setOutputSRGBWrite(false);
			m_pWeaver->setShaderSRGBConversion(true, true);
		}

	public:
		~CSRWeaverDX9()
		{
			Cleanup();
		}

		bool Init(IDirect3DDevice9* pDevice, HWND hWnd)
		{
			try {
				m_pContext = SR::SRContext::create();

				m_pListener = new CSystemEventListener();
				SR::SystemSense* pSystemSense = SR::SystemSense::create(*m_pContext);
				m_pListener->stream.set(pSystemSense->openSystemEventStream(m_pListener));

				if (SR::CreateDX9Weaver(m_pContext, pDevice, hWnd, &m_pWeaver) != WeaverSuccess || !m_pWeaver) {
					m_pWeaver = nullptr;
					Cleanup();
					return false;
				}
				SetColorConversion();

				try { m_pLensHint = SR::SwitchableLensHint::create(*m_pContext); } catch (...) { m_pLensHint = nullptr; }

				// after the weaver and the senses
				m_pContext->initialize();

				EnableLens(true);
				return true;
			}
			catch (...) {
				// SR::ServerNotAvailableException: the SR service is not running
				Cleanup();
				return false;
			}
		}

		void Release() override
		{
			delete this;
		}

		bool SetInput(IDirect3DTexture9* pTexture, int viewWidth, int viewHeight, D3DFORMAT format) override
		{
			try {
				m_pWeaver->setInputViewTexture(pTexture, viewWidth, viewHeight, format, false);
				SetColorConversion();
				return true;
			}
			catch (...) {
				return false;
			}
		}

		bool Weave() override
		{
			try {
				m_pWeaver->weave();
				return true;
			}
			catch (...) {
				return false;
			}
		}

		void InvalidateDeviceObjects() override
		{
			try { m_pWeaver->invalidateDeviceObjects(); } catch (...) {}
		}

		void RestoreDeviceObjects() override
		{
			try { m_pWeaver->restoreDeviceObjects(); } catch (...) {}
		}

		bool IsValid() override
		{
			return !(m_pListener && m_pListener->bContextInvalid);
		}

		bool IsOnSRDisplay(HWND hWnd) override
		{
			const ULONGLONG now = GetTickCount64();
			if (now >= m_nextDisplayCheck) {
				m_nextDisplayCheck = now + 1000;

				RECT rc = {};
				try {
					if (SR::IDisplayManager* pDisplayManager = SR::TryGetDisplayManagerInstance(*m_pContext)) {
						SR::IDisplay* pDisplay = pDisplayManager->getPrimaryActiveSRDisplay();
						if (pDisplay && pDisplay->isValid()) {
							const SR_recti location = pDisplay->getLocation();
							rc = { (LONG)location.left, (LONG)location.top, (LONG)location.right, (LONG)location.bottom };
						}
						m_bDisplayUnknown = false;
					} else {
						// a runtime without the display manager
						m_bDisplayUnknown = true;
					}
				}
				catch (...) {
				}
				m_rcDisplay = rc;
			}

			if (m_bDisplayUnknown) {
				return true;
			}

			RECT rcWindow;
			if (!GetWindowRect(hWnd, &rcWindow)) {
				return false;
			}
			const POINT center = { rcWindow.left + (rcWindow.right - rcWindow.left) / 2, rcWindow.top + (rcWindow.bottom - rcWindow.top) / 2 };
			return !!PtInRect(&m_rcDisplay, center);
		}

		void EnableLens(bool bEnable) override
		{
			if (m_pLensHint && bEnable != m_bLensEnabled) {
				try {
					if (bEnable) {
						m_pLensHint->enable();
					} else {
						m_pLensHint->disable();
					}
				}
				catch (...) {
				}
				m_bLensEnabled = bEnable;
			}
		}
	};
}

extern "C" __declspec(dllexport) ISRWeaverDX9* WINAPI CreateSRWeaverDX9(IDirect3DDevice9* pDevice, HWND hWnd)
{
	if (!pDevice || !hWnd) {
		return nullptr;
	}

	auto pWeaver = new(std::nothrow) CSRWeaverDX9();
	if (pWeaver && !pWeaver->Init(pDevice, hWnd)) {
		delete pWeaver;
		pWeaver = nullptr;
	}

	return pWeaver;
}
