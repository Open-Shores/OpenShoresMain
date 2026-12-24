// Copyright (c) 2026 OpenShores

#ifndef AuDbLoad_H
#define AuDbLoad_H

#include "auatom.h"
#include "auid.h"
#include <QString>

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <QVector>

class AUATOM_DLL AuDbQuery
{
public:
	explicit AuDbQuery(QSqlDatabase& db);
	bool next();
	QVariant value(int index) const;
	QSqlError lastError() const;
	int columns() const;

private:
	friend class AuDbLoad;
	QSqlQuery m_Query;
	QVector<QVector<QVariant>> m_Rows;
	int m_Row;
	int m_Columns;
	bool m_Cached;
};

class AUATOM_DLL AuDbLoad
{
public:
	static bool OneTrip();
	static bool TreeOn();
	static bool Exec(QSqlQuery& query, const QString& sq, const AuId& skipParent = AuId(), const char* table = 0);
	static bool Exec(AuDbQuery& query, const QString& sq, const AuId& skipParent = AuId(), const char* table = 0);
	static int GroupSize();
	static bool FetchGroup(QSqlDatabase& db, const QList<AuId>& roots);
	static bool InGroup(const AuId& root);
	static void GroupCounts(quint64& queries, quint64& served, quint64& mismatched);
	static bool Fetch(QSqlDatabase& db, const AuId& rootId);
	static void Clear();
	static bool Skip(const AuId& parentId, const char* table);
	static void Counts(quint64& executed, quint64& skipped, quint64& trees, quint64& failed);
};

class DaAtom;

class AUATOM_DLL AuDbBatch
{
public:
	explicit AuDbBatch(QSqlDatabase& db);
	~AuDbBatch();
	void Next(const DaAtom* atom);
	bool Flush();
	bool Finish();
	int Add(const QString& sql);
	void InsertIfMissing(int index);
	static AuDbBatch* Current();
	static int Size();
	static void SetSize(int size);
	static quint64 Trips();

private:
	Q_DISABLE_COPY(AuDbBatch)
	struct Entry
	{
		QString m_Sql;
		const DaAtom* m_Atom;
		bool m_InsertIfMissing;
	};
	bool Send(const QVector<Entry>& entries, QVector<const DaAtom*>& missing);
	QSqlDatabase& m_Db;
	QVector<Entry> m_Entries;
	const DaAtom* m_Atom;
	AuDbBatch* m_Outer;
	qint64 m_Chars;
	bool m_Failed;
};

class AUATOM_DLL AuDbStmt
{
public:
	explicit AuDbStmt(QSqlDatabase& db);
	bool prepare(const QString& sq);
	void addBindValue(const QVariant& value);
	bool exec();
	void setDirect(bool direct);
	int numRowsAffected() const;
	QSqlError lastError() const;
	static bool OneTrip();
	static bool SharedLast();
	static bool Verify();
	static void SetMode(int oneTrip, int verify);
	static void Counts(quint64& statements, quint64& verified, quint64& mismatched);

private:
	QString Rendered(bool& ok) const;
	bool VerifiedExec(const QString& sql);
	QString RowHash(const QString& table, const QString& id) const;
	QSqlDatabase& m_Db;
	QSqlQuery m_Query;
	QString m_Sql;
	QVector<QVariant> m_Values;
	bool m_Local;
	bool m_Direct;
	int m_Queued;
};

#endif
