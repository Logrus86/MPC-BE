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

#include "PPageBase.h"

class CPPageFramePacking : public CPPageBase
{
	DECLARE_DYNAMIC(CPPageFramePacking)

	CComboBox m_cbMonitor;
	std::vector<CString> m_monitors;
	CString m_strMonitor;
	bool m_bModesChanged = false;
	bool m_bBlankingChanged = false;

public:
	CPPageFramePacking();
	virtual ~CPPageFramePacking();

	enum { IDD = IDD_PPAGEFRAMEPACKING };

	static bool s_bFirstTime;

protected:
	virtual void DoDataExchange(CDataExchange* pDX);
	virtual BOOL OnInitDialog();
	virtual BOOL OnApply();

	DECLARE_MESSAGE_MAP()

	afx_msg void OnMonitorChange();
	afx_msg void OnModeClicked(UINT nID);
	afx_msg void OnBlankingClicked(UINT nID);

private:
	unsigned GetCheckedModes();
	void SetCheckedModes(unsigned modes);
	void UpdateModes();
};
