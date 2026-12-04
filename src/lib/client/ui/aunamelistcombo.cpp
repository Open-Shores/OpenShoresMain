// Copyright (c) 2026 OpenShores

#include "aunamelistcombo.h"
//
#include "auapp.h"
#include "auframe.h"
#include "auglobal.h"
#include "auview.h"
#include "daperson.h"
#include "dasector.h"
#include "dasolarsystem.h"
#include "dgdata.h"
#include <QCollator>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardItemModel>
#include <QUrl>
#include <algorithm>

AuNameListCombo::AuNameListCombo(QWidget* parent) : QComboBox(parent), m_HasInherit(false), m_Last(0)
{
	setSizeAdjustPolicy(QComboBox::AdjustToContents);
	connect(this, SIGNAL(activated(int)), SLOT(ItemActivated(int)));
	Rebuild(AuNameListRef::Classic());
}

QString AuNameListCombo::Folder()
{
	return QCoreApplication::applicationDirPath() + "/NameLists";
}

void AuNameListCombo::MakeFolder()
{
	if(QDir(Folder()).exists())
		return;
	if(!QDir().mkpath(Folder()))
		return;
	QFile::copy(":/data/namelists/example.txt", Folder() + "/example.txt");
	QFile::setPermissions(Folder() + "/example.txt", QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser |
			QFileDevice::WriteUser | QFileDevice::ReadGroup | QFileDevice::ReadOther);
}

void AuNameListCombo::OpenFolder()
{
	MakeFolder();
	QDesktopServices::openUrl(QUrl::fromLocalFile(Folder()));
}

quint32 AuNameListCombo::ClientPlace(AuId* systemId, AuId* sectorId, QString* systemName, QString* sectorName)
{
	quint32 empireId = 0;
	AuView* pView = auApp->Frame()->View();
	DaPerson* person;
	pView->LockSceneAtom(&person);
	if(person)
	{
		empireId = person->EmpireId();
		const DaSolarSystem* system = person->FindParentSolarSystem();
		if(system)
		{
			if(systemId)
				*systemId = system->Id();
			if(systemName)
				*systemName = system->Name();
		}
		const DaSector* sector = person->FindParentSector();
		if(sector)
		{
			if(sectorId)
				*sectorId = sector->Id();
			if(sectorName)
				*sectorName = sector->SectorName();
		}
	}
	pView->UnlockSceneAtom();
	return empireId;
}

AuNameListChoices AuNameListCombo::ClientChoices(quint32 empireId)
{
	if(!empireId)
		return AuNameListChoices();
	const DgData& gd = g_Au.LockDataForRead();
	AuNameListChoices choices = gd.EmpireNameLists(empireId);
	g_Au.UnlockData();
	return choices;
}

QString AuNameListCombo::InheritText(AuNameListChoices::LEVEL level, const QString& sectorName, const AuNameListRef& ref)
{
	QString name = ref.IsInherit() ? AuNameListRef::Classic().DisplayName() : ref.DisplayName();
	switch(level)
	{
	case AuNameListChoices::LEVEL_System:
		return tr("Solar system (%1)").arg(name);
	case AuNameListChoices::LEVEL_Sector:
		return tr("Sector %1 (%2)").arg(sectorName).arg(name);
	default:
		return tr("Empire default (%1)").arg(name);
	}
}

void AuNameListCombo::SetInherit(const QString& text, const AuNameListRef& resolved)
{
	const AuNameListRef current = Current();
	m_HasInherit = true;
	m_InheritText = text;
	m_Inherited = resolved;
	Rebuild(current);
}

void AuNameListCombo::SetCurrent(const AuNameListRef& ref)
{
	Rebuild(ref);
}

AuNameListRef AuNameListCombo::Current() const
{
	int index = currentIndex();
	if(index < 0 || itemData(index, RoleKind).toInt() != ItemRef)
		return m_HasInherit ? AuNameListRef() : AuNameListRef::Classic();
	int ref = itemData(index, RoleRef).toInt();
	return ref >= 0 && ref < m_Refs.size() ? m_Refs[ref] : AuNameListRef();
}

AuNameListRef AuNameListCombo::Effective() const
{
	const AuNameListRef ref = Current();
	if(!ref.IsInherit())
		return ref;
	return m_Inherited.IsInherit() ? AuNameListRef::Classic() : m_Inherited;
}

QString AuNameListCombo::Suggest(AuNameList::KIND kind) const
{
	return Effective().List().Name(kind, g_Au.Dice());
}

void AuNameListCombo::AddRef(const QString& text, const AuNameListRef& ref, const QString& tip)
{
	m_Refs.append(ref);
	addItem(text);
	int index = count() - 1;
	setItemData(index, ItemRef, RoleKind);
	setItemData(index, m_Refs.size() - 1, RoleRef);
	if(!tip.isEmpty())
		setItemData(index, tip, Qt::ToolTipRole);
}

void AuNameListCombo::AddHeader(const QString& text)
{
	addItem(text);
	QStandardItemModel* m = qobject_cast<QStandardItemModel*>(model());
	if(m)
		m->item(count() - 1)->setFlags(Qt::NoItemFlags);
}

void AuNameListCombo::AddAction(const QString& text, int kind)
{
	addItem(text);
	setItemData(count() - 1, kind, RoleKind);
}

void AuNameListCombo::AddBroken(const QString& text, const QString& tip)
{
	addItem(text);
	setItemData(count() - 1, tip, Qt::ToolTipRole);
	QStandardItemModel* m = qobject_cast<QStandardItemModel*>(model());
	if(m)
		m->item(count() - 1)->setFlags(Qt::NoItemFlags);
}

void AuNameListCombo::SelectQuietly(int index)
{
	blockSignals(true);
	setCurrentIndex(index);
	blockSignals(false);
	m_Last = index;
}

static bool TitleLess(const QPair<QString, QString>& a, const QPair<QString, QString>& b)
{
	QCollator collator;
	collator.setNumericMode(true);
	collator.setCaseSensitivity(Qt::CaseInsensitive);
	return collator.compare(a.first, b.first) < 0;
}

void AuNameListCombo::Rebuild(const AuNameListRef& current)
{
	blockSignals(true);
	clear();
	m_Refs.clear();

	if(m_HasInherit)
		AddRef(m_InheritText, AuNameListRef());

	insertSeparator(count());
	AddHeader(tr("Built-in"));
	AddRef(AuNameListRef::Classic().DisplayName(), AuNameListRef::Classic());
	{
		QList<QPair<QString, QString> > builtins;
		const QStringList ids = AuNameList::BuiltinIds();
		for(QStringList::const_iterator ii = ids.cbegin(); ii != ids.cend(); ii++)
			builtins.append(qMakePair(AuNameList::BuiltinTitle(*ii), *ii));
		std::sort(builtins.begin(), builtins.end(), TitleLess);
		for(QList<QPair<QString, QString> >::const_iterator bi = builtins.cbegin(); bi != builtins.cend(); bi++)
		{
			AuNameListRef ref;
			ref.m_Builtin = (*bi).second;
			AddRef((*bi).first, ref);
		}
	}

	insertSeparator(count());
	AddHeader(tr("Custom (NameLists folder)"));
	MakeFolder();
	bool currentListed = !current.IsCustom();
	const QFileInfoList files = QDir(Folder()).entryInfoList(QStringList() << "*.txt", QDir::Files,
			QDir::Name | QDir::IgnoreCase);
	for(QFileInfoList::const_iterator fii = files.cbegin(); fii != files.cend(); fii++)
	{
		const QFileInfo& fi = *fii;
		QString error;
		AuNameList list;
		bool ok = false;
		if(fi.size() > AuNameList::MaxTextBytes)
			error = tr("the file is larger than %1 KB").arg((int)AuNameList::MaxTextBytes / 1024);
		else
		{
			QFile file(fi.absoluteFilePath());
			if(file.open(QIODevice::ReadOnly))
				ok = list.Parse(QString::fromUtf8(file.readAll()), &error);
		}
		if(ok)
		{
			const AuNameListRef ref = AuNameListRef::Custom(list, fi.completeBaseName());
			if(ref == current)
				currentListed = true;
			AddRef(ref.DisplayName(), ref, fi.fileName());
		}
		else
			AddBroken(tr("%1 (not usable, %2)").arg(fi.fileName()).arg(error), error);
	}
	if(!currentListed)
		AddRef(current.DisplayName(), current);

	insertSeparator(count());
	AddAction(tr("Open NameLists Folder..."), ItemOpenFolder);
	AddAction(tr("Rescan Folder"), ItemRescan);
	blockSignals(false);

	int select = -1;
	for(int i=0; i<count() && select < 0; i++)
	{
		if(itemData(i, RoleKind).toInt() != ItemRef)
			continue;
		int ref = itemData(i, RoleRef).toInt();
		if(ref >= 0 && ref < m_Refs.size() && m_Refs[ref] == current)
			select = i;
	}
	if(select < 0)
	{
		const AuNameListRef fallback = m_HasInherit ? AuNameListRef() : AuNameListRef::Classic();
		for(int i=0; i<count() && select < 0; i++)
			if(itemData(i, RoleKind).toInt() == ItemRef && m_Refs[itemData(i, RoleRef).toInt()] == fallback)
				select = i;
	}
	SelectQuietly(select < 0 ? 0 : select);
}

void AuNameListCombo::ItemActivated(int index)
{
	int kind = itemData(index, RoleKind).toInt();
	if(kind == ItemOpenFolder)
	{
		SelectQuietly(m_Last);
		OpenFolder();
		return;
	}
	if(kind == ItemRescan)
	{
		SelectQuietly(m_Last);
		Rebuild(Current());
		return;
	}
	if(kind != ItemRef)
	{
		SelectQuietly(m_Last);
		return;
	}
	if(index == m_Last)
		return;
	m_Last = index;
	emit ListChosen();
}
