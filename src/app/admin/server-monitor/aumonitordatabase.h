// Copyright (c) 2026 OpenShores

#ifndef AuMonitorDatabase_H
#define AuMonitorDatabase_H

#include <QSqlDatabase>
#include <QString>

class AuMonitorDatabase
{
	QString m_ConnectionName;
	QSqlDatabase m_Database;
	QString m_Error;

public:
	AuMonitorDatabase(const QString& connectionName = QString());
	~AuMonitorDatabase();

	QSqlDatabase& Database() { return m_Database; }
	bool Open();
	const QString& ErrorString() const { return m_Error; }
};

#endif
