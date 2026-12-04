//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: auscfinalizedlg.h,v 1.3 2022/05/05 15:52:43 daveh Exp $
// Copyright (c) 2022 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#ifndef AuScFinalizeDlg_H
#define AuScFinalizeDlg_H

#include "audialog.h"

#include <QImage>

class AuDesign;
class AuId;
class QLabel;
class QPushButton;
class QTextBrowser;

class AuScFinalizeDlg : public AuDialog
{
	Q_OBJECT;
private:
	bool								m_Assembly;				// On accept, true if assembly, false if design.
	AuDesign*							m_Design;				// Clone of the one passed in the constructor.
	quint32								m_DesignId;				// When specified by an agent.

	QImage								m_ScreenGrab;

	// Widgets
	QLabel*								m_Picture;
	QPushButton*						m_UsePicture;
	QPushButton*						m_UseGrab;
	QPushButton*						m_DoAssembly;
	QPushButton*						m_DoDesign;
	QPushButton*						m_DoDesignId;
	QTextBrowser*						m_Verification;

public:
	AuScFinalizeDlg(const AuDesign& design, const QImage& thumb, const AuId& archId, const QString& archName, QWidget* parent=0);
	virtual ~AuScFinalizeDlg();

	inline AuDesign* Design() const
	{
		return m_Design;
	}

	inline quint32 DesignId() const
	{
		return m_DesignId;
	}

	inline bool IsAssembly() const
	{
		return m_Assembly;
	}

	QString Report() const;

public slots:
	virtual void setVisible(bool visible);

protected:
	void RestoreGeometry();
	void SaveGeometry();

	void ShowPicture(const QImage& im);

protected slots:
	void UsePictureFile();
	void UseScreenGrab();
	void DoAssembly();
	void DoSpacecraft();
	void DoSpacecraftId();
};

#endif // AuScFinalizeDlg_H
