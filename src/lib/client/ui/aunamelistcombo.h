// Copyright (c) 2026 OpenShores

#ifndef AuNameListCombo_H
#define AuNameListCombo_H

#include "auclientlib.h"
#include "auid.h"
#include "aunamelist.h"
#include <QComboBox>

class AUCLIENT_DLL AuNameListCombo : public QComboBox
{
	Q_OBJECT
private:
	enum ROLE
	{
		RoleKind = Qt::UserRole + 1,
		RoleRef
	};

	enum ITEMKIND
	{
		ItemRef = 1,
		ItemOpenFolder,
		ItemRescan
	};

	bool								m_HasInherit;
	QString								m_InheritText;
	AuNameListRef						m_Inherited;
	QList<AuNameListRef>				m_Refs;
	int									m_Last;

public:
	AuNameListCombo(QWidget* parent = 0);

	void SetInherit(const QString& text, const AuNameListRef& resolved);
	void SetCurrent(const AuNameListRef& ref);
	AuNameListRef Current() const;
	AuNameListRef Effective() const;
	QString Suggest(AuNameList::KIND kind) const;

	static QString Folder();
	static void OpenFolder();
	static void MakeFolder();
	static quint32 ClientPlace(AuId* systemId = 0, AuId* sectorId = 0, QString* systemName = 0, QString* sectorName = 0);
	static AuNameListChoices ClientChoices(quint32 empireId);
	static QString InheritText(AuNameListChoices::LEVEL level, const QString& sectorName, const AuNameListRef& ref);

signals:
	void ListChosen();

private slots:
	void ItemActivated(int index);

private:
	void Rebuild(const AuNameListRef& current);
	void AddRef(const QString& text, const AuNameListRef& ref, const QString& tip = QString());
	void AddHeader(const QString& text);
	void AddAction(const QString& text, int kind);
	void AddBroken(const QString& text, const QString& tip);
	void SelectQuietly(int index);
};

#endif
