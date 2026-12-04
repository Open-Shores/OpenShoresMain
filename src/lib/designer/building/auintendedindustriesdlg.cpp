// Copyright (c) 2026 OpenShores

#include "auintendedindustriesdlg.h"
//
#include "aubdreport.h"
#include "aucheckbox.h"
#include "auglobal.h"
#include "dgdata.h"
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

AuIntendedIndustriesDlg::AuIntendedIndustriesDlg(const QSet<INDUSTRYID>& intended, const AuBdReport& report, QWidget* parent) :
	AuDialog(parent)
{
	setAuDlgTitle(tr("Intended Industries"));
	setAuDlgIcon(QIcon(":data/City.png"));

	m_Intended = intended;
	report.Industries(m_Possible);

	QLabel* lbinfo = new QLabel(tr("<html>"
				"<p>"
				"Select industries for which the building blueprint is intended to be used. "
				"</p>"
				"<p>"
				"The analysis report states why the blueprint would not work for an intended industry. "
				"The information is helpful when designing a blueprint for a specific industry. "
				"</p>"
				"<p>"
				"The <i>Construction</i> window filter can use the intended industry to restrict which blueprints are available "
				"for an industry that is being built. "
				"</p>"
				"</html>"), this);
	lbinfo->setWordWrap(true);

	QMap<QString, INDUSTRYID> ind;
	QHash<INDUSTRYID, QString> reasons;
	const DgData& gd = g_Au.LockDataForRead();
	for(DbIndustryArray::const_iterator ii = gd.m_bIndustryArray.cbegin(); ii != gd.m_bIndustryArray.cend(); ii++)
	{
		if((*ii).IndustryId() == IID_None || (*ii).Structure() == BD_Invalid)
			continue;
		ind.insert((*ii).m_name, (*ii).IndustryId());
		if(!m_Possible.contains((*ii).IndustryId()))
			reasons.insert((*ii).IndustryId(), AuBdReport::IndustryCanUseMessage(report.IndustryCanUse(*ii)));
	}
	g_Au.UnlockData();

	QGridLayout* glay = new QGridLayout;
	int row=0;
	for(QMap<QString, INDUSTRYID>::const_iterator si = ind.cbegin(); si != ind.cend(); si++)
	{
		QLabel* lbicon = new QLabel(this);
		lbicon->setPixmap(QPixmap(DbIndustry::BitmapName(*si)));

		AuCheckBoxValue* cb = new AuCheckBoxValue(si.key(), *si, this);
		cb->setCheckState(m_Intended.contains(*si) ? Qt::Checked : Qt::Unchecked);
		if(reasons.contains(*si))
			cb->setToolTip(tr("<html>"
						"Blueprint cannot be used for this industry. %1. "
						"</html>")
					.arg(reasons.value(*si)));
		connect(cb, SIGNAL(StateChanged(int, int)), SLOT(IndustryCheckChanged(int, int)));
		m_Checks.append(cb);

		glay->addWidget(lbicon, row,0);
		glay->addWidget(cb, row,1);
		row++;
	}
	glay->setColumnStretch(1,1);

	QWidget* wf = new QWidget;
	wf->setLayout(glay);
	QScrollArea* scroll = new QScrollArea(this);
	scroll->setWidget(wf);
	scroll->setWidgetResizable(true);

	QPushButton* pbok = new QPushButton(tr("Ok"), this);
	pbok->setAutoDefault(true);
	pbok->setDefault(true);
	pbok->setToolTip(tr("<html>"
				"<p>"
				"Accepts the selected industries. Applies the changes to the blueprint properties. "
				"</p>"
				"</html>"));
	connect(pbok, SIGNAL(clicked()), SLOT(accept()));

	QPushButton* pbAll = new QPushButton(tr("Select All"), this);
	pbAll->setToolTip(tr("<html>"
				"<p>"
				"Selects every industry regardless if it is possible using the current blueprint. "
				"</p>"
				"</html>"));
	connect(pbAll, SIGNAL(clicked()), SLOT(SelectAll()));

	QPushButton* pbNone = new QPushButton(tr("Deselect All"), this);
	pbNone->setToolTip(tr("<html>"
				"<p>"
				"Deselects every industry. "
				"</p>"
				"</html>"));
	connect(pbNone, SIGNAL(clicked()), SLOT(DeselectAll()));

	QPushButton* pbPossible = new QPushButton(tr("Select All Possible"), this);
	pbPossible->setToolTip(tr("<html>"
				"<p>"
				"Selects every industry that is possible using the current blueprint. "
				"</p>"
				"<p>"
				"Adds to the selection. Does not deselect industries that are not possible. "
				"</p>"
				"</html>"));
	connect(pbPossible, SIGNAL(clicked()), SLOT(SelectAllPossible()));

	QHBoxLayout* blay = new QHBoxLayout;
	blay->addWidget(pbAll);
	blay->addWidget(pbPossible);
	blay->addWidget(pbNone);
	blay->addStretch(10);
	blay->addWidget(pbok);

	QVBoxLayout* lay = new QVBoxLayout;
	lay->addWidget(lbinfo);
	lay->addWidget(scroll);
	lay->addLayout(blay);
	lay->setMargin(2);
	lay->setSpacing(2);
	setAuDlgLayout(lay);
}

AuIntendedIndustriesDlg::~AuIntendedIndustriesDlg()
{
}

void AuIntendedIndustriesDlg::setVisible(bool visible)
{
	if(visible)
	{
		AuDialog::setVisible(visible);
		RestoreGeometry();
	}
	else if(isVisible())
	{
		SaveGeometry();
		AuDialog::setVisible(visible);
	}
}

void AuIntendedIndustriesDlg::RestoreGeometry()
{
	int posX = g_Au.Settings().readNumEntry("Widget/IntendedIndustriesDlg/PosX",-123);
	int posY = g_Au.Settings().readNumEntry("Widget/IntendedIndustriesDlg/PosY",-123);
	QSize szdef = sizeHint();
	int sizeX = g_Au.Settings().readNumEntry("Widget/IntendedIndustriesDlg/SizeX",szdef.width());
	int sizeY = g_Au.Settings().readNumEntry("Widget/IntendedIndustriesDlg/SizeY",szdef.height());
	resize(sizeX, sizeY);
	if(posX != -123 && posY != -123)
		move(posX, posY);
}

void AuIntendedIndustriesDlg::SaveGeometry()
{
	QPoint ps = pos();
	QSize sz = size();
	g_Au.Settings().writeEntry("Widget/IntendedIndustriesDlg/PosX",ps.x());
	g_Au.Settings().writeEntry("Widget/IntendedIndustriesDlg/PosY",ps.y());
	g_Au.Settings().writeEntry("Widget/IntendedIndustriesDlg/SizeX",sz.width());
	g_Au.Settings().writeEntry("Widget/IntendedIndustriesDlg/SizeY",sz.height());
}

void AuIntendedIndustriesDlg::IndustryCheckChanged(int state, int iid)
{
	if(state == Qt::Checked)
		m_Intended.insert((INDUSTRYID)iid);
	else
		m_Intended.remove((INDUSTRYID)iid);
}

void AuIntendedIndustriesDlg::SelectAll()
{
	for(QList<AuCheckBoxValue*>::const_iterator ci = m_Checks.cbegin(); ci != m_Checks.cend(); ci++)
		(*ci)->setCheckState(Qt::Checked);
}

void AuIntendedIndustriesDlg::DeselectAll()
{
	for(QList<AuCheckBoxValue*>::const_iterator ci = m_Checks.cbegin(); ci != m_Checks.cend(); ci++)
		(*ci)->setCheckState(Qt::Unchecked);
}

void AuIntendedIndustriesDlg::SelectAllPossible()
{
	for(QList<AuCheckBoxValue*>::const_iterator ci = m_Checks.cbegin(); ci != m_Checks.cend(); ci++)
		if(m_Possible.contains((INDUSTRYID)(*ci)->Value()))
			(*ci)->setCheckState(Qt::Checked);
}
