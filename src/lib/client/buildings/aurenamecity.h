//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: aurenamecity.h,v 1.6 2022/02/19 17:59:48 daveh Exp $
// Copyright (c) 2022 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#ifndef AuRenameCity_H
#define AuRenameCity_H

#include "auclientlib.h"
#include "audialog.h"
#include "audef.h"
#include "auid.h"

class QLineEdit;
class QPushButton;

class AuNameListCombo;

class AUCLIENT_DLL AuRenameCity : public AuDialog
{
	Q_OBJECT;
private:
	QString		m_CityName;		// Final name on accept()

	// Widgets
	QLineEdit*		m_CityNameEdit;
	QPushButton*	m_Ok;
	AuNameListCombo*	m_NameList = 0;
	QPushButton*	m_SetNameList = 0;
	AuId			m_CapitolId;

public:
	AuRenameCity(CITYTYPE type, QWidget* parent=0);
	virtual ~AuRenameCity();

	// Only valid on accept()
	const QString& CityName() const
	{
		return m_CityName;
	}

protected slots:
	void EnableControls();
	void OkPressed();
	void SetNameList();
	void CityNameChanged();
	void RandomCityName();

protected:
	bool IsCityNameOk() const;													// Checks the text in the edit control.
};

#endif // AuRenameCity_H
