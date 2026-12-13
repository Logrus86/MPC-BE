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
#include "MainFrm.h"
#include "FramePacking3DFullscreen.h"
#include "PPageFramePacking.h"

IMPLEMENT_DYNAMIC(CPPageFramePacking, CPPageBase)

bool CPPageFramePacking::s_bFirstTime = false;

CPPageFramePacking::CPPageFramePacking()
	: CPPageBase(CPPageFramePacking::IDD, CPPageFramePacking::IDD)
{
}

CPPageFramePacking::~CPPageFramePacking()
{
}

void CPPageFramePacking::DoDataExchange(CDataExchange* pDX)
{
	__super::DoDataExchange(pDX);

	DDX_Control(pDX, IDC_COMBO1, m_cbMonitor);
}

BEGIN_MESSAGE_MAP(CPPageFramePacking, CPPageBase)
	ON_CBN_SELCHANGE(IDC_COMBO1, OnMonitorChange)
	ON_CONTROL_RANGE(BN_CLICKED, IDC_CHECK1, IDC_CHECK8, OnModeClicked)
	ON_CONTROL_RANGE(BN_CLICKED, IDC_RADIO1, IDC_RADIO2, OnBlankingClicked)
END_MESSAGE_MAP()

BOOL CPPageFramePacking::OnInitDialog()
{
	__super::OnInitDialog();

	const CString current = FramePacking3DFullscreen::GetCurrentMonitor();
	const CString& fsMonitor = AfxGetAppSettings().strFullScreenMonitor;
	const CString fullscreen = (fsMonitor.IsEmpty() || fsMonitor == L"Current") ? CString() : FramePacking3DFullscreen::GetFullScreenMonitor();

	m_cbMonitor.AddString(ResStr(IDS_FULLSCREENMONITOR_CURRENT));
	m_monitors.emplace_back();
	int sel = 0;
	for (const auto& name : FramePacking3DFullscreen::GetMonitors()) {
		CString label = FramePacking3DFullscreen::GetMonitorName(name);
		if (!name.CompareNoCase(current)) {
			label.AppendFormat(L" *%s", ResStr(IDS_FULLSCREENMONITOR_CURRENT).GetString());
		}
		m_cbMonitor.AddString(label);
		m_monitors.push_back(name);
		if (!fullscreen.IsEmpty() && !name.CompareNoCase(fullscreen)) {
			sel = (int)m_monitors.size() - 1;
		}
	}
	m_cbMonitor.SetCurSel(sel);
	UpdateModes();

	CheckRadioButton(IDC_RADIO1, IDC_RADIO2,
		AfxGetAppSettings().iStereo3DFPBlanking == FramePacking3DFullscreen::FP_BLANKING_STANDARD ? IDC_RADIO2 : IDC_RADIO1);

	m_bModesChanged = s_bFirstTime;

	return TRUE;
}

BOOL CPPageFramePacking::OnApply()
{
	if (m_bModesChanged) {
		// ApplyModes() pumps messages
		m_bModesChanged = false;

		const unsigned modes = GetCheckedModes();
		const int blanking = IsDlgButtonChecked(IDC_RADIO2) ? FramePacking3DFullscreen::FP_BLANKING_STANDARD : FramePacking3DFullscreen::FP_BLANKING_ADAPTIVE;
		unsigned failed = 0;
		CMainFrame* pMainFrame = AfxGetMainFrame();
		const auto status = FramePacking3DFullscreen::ApplyModes(GetParentSheet()->GetSafeHwnd(), m_strMonitor, modes, blanking, m_bBlankingChanged, failed, [pMainFrame](bool bBefore) {
			pMainFrame->OnDisplayDriverRestart(bBefore);
		});
		const int sel = m_cbMonitor.GetCurSel();
		if (sel > 0 && sel < (int)m_monitors.size()) {
			m_monitors[sel] = m_strMonitor;
		}

		if (status != FramePacking3DFullscreen::FP_APPLY_DONE) {
			// the selection stays to be applied
			m_bModesChanged = true;
			SetModified();
			if (status == FramePacking3DFullscreen::FP_APPLY_REJECTED) {
				return FALSE;
			}
		} else {
			SetCheckedModes(FramePacking3DFullscreen::GetExistingModes(m_strMonitor));
			AfxGetAppSettings().iStereo3DFPModes = modes & ~failed;
			AfxGetAppSettings().iStereo3DFPBlanking = blanking;
			m_bBlankingChanged = false;

			// Frame Packing has nothing to switch the full screen monitor to
			if (AfxGetAppSettings().iStereo3DMode == STEREO3D_FRAMEPACKING
					&& !FramePacking3DFullscreen::GetAvailableModes(FramePacking3DFullscreen::GetFullScreenMonitor())) {
				pMainFrame->OnViewStereo3DMode(ID_STEREO3D_AUTO);
			}
		}
	}

	return __super::OnApply();
}

// A check box stands for a pair of modes, the NTSC rate and the whole one, e.g. 23.976 and 24 Hz
unsigned CPPageFramePacking::GetCheckedModes()
{
	unsigned modes = 0;
	for (unsigned i = 0; i < FramePacking3DFullscreen::FP_MODES_COUNT; i += 2) {
		if (IsDlgButtonChecked(IDC_CHECK1 + i)) {
			modes |= 3u << i;
		}
	}
	return modes;
}

void CPPageFramePacking::SetCheckedModes(unsigned modes)
{
	for (unsigned i = 0; i < FramePacking3DFullscreen::FP_MODES_COUNT; i += 2) {
		CheckDlgButton(IDC_CHECK1 + i, (modes & (3u << i)) ? BST_CHECKED : BST_UNCHECKED);
	}
}

void CPPageFramePacking::UpdateModes()
{
	const int sel = m_cbMonitor.GetCurSel();
	m_strMonitor = sel > 0 && sel < (int)m_monitors.size() ? m_monitors[sel] : FramePacking3DFullscreen::GetCurrentMonitor();

	// the saved selection is offered only when Frame Packing is turned on
	unsigned modes = FramePacking3DFullscreen::GetExistingModes(m_strMonitor);
	if (s_bFirstTime) {
		modes |= AfxGetAppSettings().iStereo3DFPModes;
	}
	SetCheckedModes(modes);
}

void CPPageFramePacking::OnMonitorChange()
{
	UpdateModes();
}

void CPPageFramePacking::OnModeClicked(UINT nID)
{
	m_bModesChanged = true;
	SetModified();
}

void CPPageFramePacking::OnBlankingClicked(UINT nID)
{
	m_bBlankingChanged = true;
	m_bModesChanged = true;
	SetModified();
}
