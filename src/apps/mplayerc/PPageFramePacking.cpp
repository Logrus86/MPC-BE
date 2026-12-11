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
	ON_COMMAND_RANGE(IDC_BUTTON2, IDC_BUTTON4, OnCheckAll)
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

	CreateToolTip();
	const CString tip = ResStr(IDS_FRAMEPACKING_EXPERIMENTAL);
	for (unsigned i = 0; i < FramePacking3DFullscreen::FP_MODES_COUNT; i++) {
		if (FramePacking3DFullscreen::FP_MODES_EXPERIMENTAL & (1u << i)) {
			m_wndToolTip.AddTool(GetDlgItem(IDC_CHECK1 + i), tip);
		}
	}
	m_wndToolTip.AddTool(GetDlgItem(IDC_BUTTON4), tip);

	m_bModesChanged = s_bFirstTime;

	return TRUE;
}

BOOL CPPageFramePacking::OnApply()
{
	if (m_bModesChanged) {
		// ApplyModes() pumps messages
		m_bModesChanged = false;

		const unsigned modes = GetCheckedModes();
		unsigned failed = 0;
		CMainFrame* pMainFrame = AfxGetMainFrame();
		const auto status = FramePacking3DFullscreen::ApplyModes(GetParentSheet()->GetSafeHwnd(), m_strMonitor, modes, failed, [pMainFrame](bool bBefore) {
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
		}
	}

	return __super::OnApply();
}

unsigned CPPageFramePacking::GetCheckedModes()
{
	unsigned modes = 0;
	for (unsigned i = 0; i < FramePacking3DFullscreen::FP_MODES_COUNT; i++) {
		if (IsDlgButtonChecked(IDC_CHECK1 + i)) {
			modes |= 1u << i;
		}
	}
	return modes;
}

void CPPageFramePacking::SetCheckedModes(unsigned modes)
{
	for (unsigned i = 0; i < FramePacking3DFullscreen::FP_MODES_COUNT; i++) {
		CheckDlgButton(IDC_CHECK1 + i, (modes & (1u << i)) ? BST_CHECKED : BST_UNCHECKED);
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

void CPPageFramePacking::OnCheckAll(UINT nID)
{
	const unsigned group = nID == IDC_BUTTON2 ? FramePacking3DFullscreen::FP_MODES_720P
						 : nID == IDC_BUTTON3 ? FramePacking3DFullscreen::FP_MODES_BASE
						 : FramePacking3DFullscreen::FP_MODES_EXPERIMENTAL;
	const bool bAllChecked = (GetCheckedModes() & group) == group;
	for (unsigned i = 0; i < FramePacking3DFullscreen::FP_MODES_COUNT; i++) {
		if (group & (1u << i)) {
			CheckDlgButton(IDC_CHECK1 + i, bAllChecked ? BST_UNCHECKED : BST_CHECKED);
		}
	}
	m_bModesChanged = true;
	SetModified();
}
