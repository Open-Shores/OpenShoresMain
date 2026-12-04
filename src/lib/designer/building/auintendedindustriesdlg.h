// Copyright (c) 2026 OpenShores

#ifndef AuIntendedIndustriesDlg_H
#define AuIntendedIndustriesDlg_H

#include "audialog.h"
#include "dbindustry.h"
#include <QSet>

class AuBdReport;
class AuCheckBoxValue;

class AuIntendedIndustriesDlg : public AuDialog
{
	Q_OBJECT;
	// Values
	QSet<INDUSTRYID>					m_Intended;
	QSet<INDUSTRYID>					m_Possible;

	// Widgets
	QList<AuCheckBoxValue*>				m_Checks;

public:
	AuIntendedIndustriesDlg(const QSet<INDUSTRYID>& intended, const AuBdReport& report, QWidget* parent=0);
	virtual ~AuIntendedIndustriesDlg();

	inline const QSet<INDUSTRYID>& IntendedIndustries() const
	{
		return m_Intended;
	}

public slots:
	virtual void setVisible(bool visible);

protected:
	void RestoreGeometry();
	void SaveGeometry();

protected slots:
	void DeselectAll();
	void IndustryCheckChanged(int state, int iid);
	void SelectAll();
	void SelectAllPossible();
};

#endif
