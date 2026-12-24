// Copyright (c) 2026 OpenShores

#include "aushroud.h"
#include "auether.h"
#include "auglobal.h"
#include "dagalaxy.h"
#include "dasector.h"
#include "dasolarsystem.h"
#include <QAtomicInt>
#include <QDate>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QReadWriteLock>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

class AuShroudRequest
{
public:
	int			m_Kind;
	ShroudKey	m_Key;
	int			m_Level;
	QString		m_Who;

	AuShroudRequest() : m_Kind(AuShroud::REQ_Tick), m_Level(0)
	{
	}

	AuShroudRequest(int kind, const ShroudKey& key, int level, const QString& who) :
		m_Kind(kind), m_Key(key), m_Level(level), m_Who(who)
	{
	}
};

static QReadWriteLock s_RowsLock;
static ShroudRows s_Rows;
static QMutex s_Mutex;
static QList<AuShroudRequest> s_Requests;
static QHash<quint32, int> s_SystemLevels;
static QAtomicInt s_Pending;
static QElapsedTimer s_PollTimer;
static int s_TickSeen = 0;
static bool s_TablesOk = false;
static bool s_TablesWarned = false;
static bool s_EdgeDone = false;
static bool s_EdgeFiltered = false;
static std::vector<ShroudKey> s_Edge;
static QHash<quint64, bool> s_Stars;

static QString ShroudDay(int day)
{
	if(day <= 0)
		return QString("-");
	return QDate::fromJulianDay(day).toString(Qt::ISODate);
}

static QString ShroudSector(const ShroudKey& k)
{
	return QString("%1,%2,%3").arg(k.x * SHROUD_SECTOR_PC).arg(k.y * SHROUD_SECTOR_PC).arg(k.z * SHROUD_SECTOR_PC);
}

static QVariant ShroudDate(int day)
{
	if(day <= 0)
		return QVariant(QVariant::Date);
	return QVariant(QDate::fromJulianDay(day));
}

static int ShroudDayOf(const QVariant& v)
{
	QDate d = v.toDate();
	return d.isValid() ? (int)d.toJulianDay() : 0;
}

static bool ShroudStars(const DaGalaxy* galaxy, const ShroudKey& k)
{
	if(!galaxy)
		return true;
	quint64 key = ((quint64)(quint16)k.x << 32) | ((quint64)(quint16)k.y << 16) | (quint64)(quint16)k.z;
	QHash<quint64, bool>::const_iterator si = s_Stars.constFind(key);
	if(si != s_Stars.constEnd())
		return si.value();
	bool stars = galaxy->StarDensity(AuPoint(k.x * SHROUD_SECTOR_PC, k.y * SHROUD_SECTOR_PC, k.z * SHROUD_SECTOR_PC)) > 0;
	s_Stars.insert(key, stars);
	return stars;
}

static bool ShroudTables(QSqlDatabase& db)
{
	if(s_TablesOk)
		return true;
	QSqlQuery q(QString(), db);
	QString count("SELECT count(*) FROM information_schema.tables WHERE table_schema=current_schema() AND "
			"table_name IN ('g_shroud','g_shroudtick');");
	if(!q.exec(count) || !q.next() || q.value(0).toInt() < 2)
	{
		q.exec("CREATE TABLE IF NOT EXISTS g_Shroud (sector_x integer NOT NULL, sector_y integer NOT NULL, "
				"sector_z integer NOT NULL, level smallint NOT NULL, changed date NOT NULL, spread_block_until date, "
				"PRIMARY KEY (sector_x, sector_y, sector_z));");
		q.exec("CREATE TABLE IF NOT EXISTS g_ShroudTick (id smallint PRIMARY KEY, tickday date NOT NULL);");
		QSqlQuery qc(QString(), db);
		if(!qc.exec(count) || !qc.next() || qc.value(0).toInt() < 2)
		{
			if(!s_TablesWarned)
				qWarning().noquote() << "AuShroud::DbWork tables g_Shroud/g_ShroudTick missing and not created:"
					<< q.lastError().text();
			s_TablesWarned = true;
			return false;
		}
		qDebug().noquote() << "AuShroud::DbWork created tables g_Shroud and g_ShroudTick";
	}
	s_TablesOk = true;
	return true;
}

static bool ShroudLoadRows(QSqlDatabase& db, ShroudRows& rows)
{
	rows.clear();
	QSqlQuery q(QString(), db);
	if(!q.exec("SELECT sector_x, sector_y, sector_z, level, changed, spread_block_until FROM g_Shroud;"))
	{
		qWarning().noquote() << "AuShroud::DbWork reading g_Shroud failed:" << q.lastError().text();
		return false;
	}
	while(q.next())
	{
		ShroudKey k(q.value(0).toInt() / SHROUD_SECTOR_PC, q.value(1).toInt() / SHROUD_SECTOR_PC,
				q.value(2).toInt() / SHROUD_SECTOR_PC);
		rows[k] = ShroudRow(q.value(3).toInt(), ShroudDayOf(q.value(4)), ShroudDayOf(q.value(5)));
	}
	return true;
}

static bool ShroudLockTick(QSqlDatabase& db, int& tickDay)
{
	QSqlQuery q(QString(), db);
	if(!q.exec("INSERT INTO g_ShroudTick (id, tickday) VALUES (1, '2000-01-01') ON CONFLICT (id) DO NOTHING;") ||
			!q.exec("SELECT tickday FROM g_ShroudTick WHERE id=1 FOR UPDATE;") || !q.next())
	{
		qWarning().noquote() << "AuShroud::DbWork locking g_ShroudTick failed:" << q.lastError().text();
		return false;
	}
	tickDay = ShroudDayOf(q.value(0));
	return true;
}

static bool ShroudWrite(QSqlDatabase& db, const ShroudRows& before, const ShroudRows& after)
{
	for(ShroudRows::const_iterator bi = before.begin(); bi != before.end(); bi++)
	{
		if(after.count(bi->first))
			continue;
		QSqlQuery q(QString(), db);
		q.prepare("DELETE FROM g_Shroud WHERE sector_x=? AND sector_y=? AND sector_z=?;");
		q.addBindValue(bi->first.x * SHROUD_SECTOR_PC);
		q.addBindValue(bi->first.y * SHROUD_SECTOR_PC);
		q.addBindValue(bi->first.z * SHROUD_SECTOR_PC);
		if(!q.exec())
		{
			qWarning().noquote() << "AuShroud::DbWork delete failed:" << q.lastError().text();
			return false;
		}
	}
	for(ShroudRows::const_iterator ai = after.begin(); ai != after.end(); ai++)
	{
		ShroudRows::const_iterator bi = before.find(ai->first);
		if(bi != before.end() && bi->second == ai->second)
			continue;
		QSqlQuery q(QString(), db);
		q.prepare("INSERT INTO g_Shroud (sector_x, sector_y, sector_z, level, changed, spread_block_until) "
				"VALUES (?, ?, ?, ?, ?, ?) ON CONFLICT (sector_x, sector_y, sector_z) DO UPDATE SET "
				"level=EXCLUDED.level, changed=EXCLUDED.changed, spread_block_until=EXCLUDED.spread_block_until;");
		q.addBindValue(ai->first.x * SHROUD_SECTOR_PC);
		q.addBindValue(ai->first.y * SHROUD_SECTOR_PC);
		q.addBindValue(ai->first.z * SHROUD_SECTOR_PC);
		q.addBindValue(ai->second.m_Level);
		q.addBindValue(ShroudDate(ai->second.m_Changed));
		q.addBindValue(ShroudDate(ai->second.m_BlockUntil));
		if(!q.exec())
		{
			qWarning().noquote() << "AuShroud::DbWork write failed:" << q.lastError().text();
			return false;
		}
	}
	return true;
}

static int ShroudActivePlayers(QSqlDatabase& db, bool& fromLogin)
{
	fromLogin = false;
	QSet<quint32> persons;
	QSqlQuery q(QString(), db);
	if(q.exec(QString("SELECT id FROM a_Person WHERE lastOnLine > (now() AT TIME ZONE 'utc') - interval '%1 days';")
			.arg(SHROUD_ACTIVE_DAYS)))
		while(q.next())
			persons.insert(q.value(0).toUInt());
	if(persons.isEmpty())
		return 0;
	QSqlDatabase dbLogin = QSqlDatabase::database("AuLogin", false);
	dbLogin.setDatabaseName("auLogin");
	dbLogin.setHostName(qEnvironmentVariable("AU_LOGIN_DB_HOST", "logindb.openshores.net"));
	if(!dbLogin.open("audog", qEnvironmentVariable("AU_DB_PASSWORD", "Gold")))
		return persons.size();
	int players = 0;
	QSqlQuery ql(QString(), dbLogin);
	if(ql.exec("SELECT idu1, idu2, idu3, idu4, idu5, idu6 FROM g_Player WHERE status<>2;"))
	{
		fromLogin = true;
		while(ql.next())
			for(int i=0; i<6; i++)
				if(persons.contains(ql.value(i).toUInt()))
				{
					players++;
					break;
				}
	}
	else
		players = persons.size();
	dbLogin.close();
	return players;
}

static void ShroudTick(QSqlDatabase& db, bool forced, const QString& who)
{
	QElapsedTimer timer;
	timer.start();
	AuEther& ether = g_Au.LockEtheriumDelete();
	bool loaded = ether.FindGalaxy(ShoresOfHazeron) != 0;
	g_Au.UnlockEtheriumDelete();
	if(!loaded && !forced)
		return;
	if(!db.transaction())
	{
		qWarning().noquote() << "AuShroud::Tick BEGIN failed:" << db.lastError().text();
		return;
	}
	int tickDay = 0;
	int today = AuShroud::Today();
	if(!ShroudLockTick(db, tickDay))
	{
		db.rollback();
		return;
	}
	if(!forced && tickDay >= today)
	{
		db.rollback();
		s_TickSeen = tickDay;
		return;
	}
	ShroudRows rows;
	if(!ShroudLoadRows(db, rows))
	{
		db.rollback();
		return;
	}
	ShroudRows before = rows;
	bool fromLogin;
	int players = ShroudActivePlayers(db, fromLogin);
	const int* breaks = DaSolarSystem::VekTarBreakpoints();
	ShroudFractionFn fraction = &AuShroud::Fraction;
	if(!s_EdgeDone)
	{
		ShroudLogic::CoreEdge((int)(DaGalaxy::Radius(ShoresOfHazeron) / SHROUD_SECTOR_PC), fraction, breaks, s_Edge);
		s_EdgeDone = true;
	}
	AuEther& etherTick = g_Au.LockEtheriumDelete();
	const DaGalaxy* galaxy = etherTick.FindGalaxy(ShoresOfHazeron);
	if(!galaxy)
		qWarning() << "AuShroud::Tick galaxy not loaded, spread ignores star density";
	ShroudStarsFn stars = [galaxy](const ShroudKey& k) { return ShroudStars(galaxy, k); };
	if(!s_EdgeFiltered && galaxy)
	{
		ShroudLogic::FilterEdge(s_Edge, fraction, stars, breaks);
		s_EdgeFiltered = true;
	}
	ShroudTickResult result = ShroudLogic::Tick(rows, today, players, s_Edge, fraction, stars, &AuShroud::NodesIn, breaks);
	g_Au.UnlockEtheriumDelete();
	if(!ShroudWrite(db, before, rows))
	{
		db.rollback();
		return;
	}
	QSqlQuery q(QString(), db);
	q.prepare("UPDATE g_ShroudTick SET tickday=? WHERE id=1;");
	q.addBindValue(ShroudDate(qMax(tickDay, today)));
	if(!q.exec() || !db.commit())
	{
		qWarning().noquote() << "AuShroud::Tick commit failed:" << db.lastError().text() << q.lastError().text();
		db.rollback();
		return;
	}
	s_TickSeen = qMax(tickDay, today);
	qDebug().noquote() << QString("AuShroud::Tick day %1 forced %2 vektar %3 players %4%5 cap %6 sources %7 blocked %8 "
			"raised %9 decayed %10 capped %11 band %12 L1 %13 L2 %14 L3 %15 L4 %16 edge %17 ms %18 by %19")
		.arg(ShroudDay(today)).arg(forced ? 1 : 0).arg(QString(g_Au.m_EnableVekTar ? "on" : "off")).arg(players)
		.arg(QString(fromLogin ? "" : " (avatars)")).arg(result.m_Cap).arg(result.m_Sources).arg(result.m_Blocked)
		.arg(result.m_Raised).arg(result.m_Decayed).arg(result.m_Capped).arg(result.m_Band).arg(result.m_BandAt[1])
		.arg(result.m_BandAt[2]).arg(result.m_BandAt[3]).arg(result.m_BandAt[4]).arg((int)s_Edge.size())
		.arg(timer.elapsed()).arg(who.isEmpty() ? QString("-") : who);
}

static void ShroudApply(QSqlDatabase& db, const AuShroudRequest& r)
{
	if(!db.transaction())
	{
		qWarning().noquote() << "AuShroud::DbWork BEGIN failed:" << db.lastError().text();
		return;
	}
	int tickDay = 0;
	ShroudRows rows;
	if(!ShroudLockTick(db, tickDay) || !ShroudLoadRows(db, rows))
	{
		db.rollback();
		return;
	}
	ShroudRows before = rows;
	const int* breaks = DaSolarSystem::VekTarBreakpoints();
	double f = AuShroud::Fraction(r.m_Key);
	int today = AuShroud::Today();
	int old = ShroudLogic::Level(rows, r.m_Key, f, breaks);
	int level;
	if(r.m_Kind == AuShroud::REQ_Set)
		level = ShroudLogic::Set(rows, r.m_Key, r.m_Level, today, f, breaks);
	else
		level = ShroudLogic::NodeKilled(rows, r.m_Key, today, f, breaks);
	const char* what = r.m_Kind == AuShroud::REQ_Set ? "AuShroud::SetLevel" : "AuShroud::NodeKilled";
	if(!ShroudWrite(db, before, rows) || !db.commit())
	{
		qWarning().noquote() << what << "sector" << ShroudSector(r.m_Key) << "failed:" << db.lastError().text();
		db.rollback();
		return;
	}
	ShroudRows::const_iterator ri = rows.find(r.m_Key);
	qDebug().noquote() << QString("%1 sector %2 level %3 -> %4%5 block until %6 by %7")
		.arg(what).arg(ShroudSector(r.m_Key)).arg(old).arg(level)
		.arg(QString(r.m_Kind == AuShroud::REQ_Set && r.m_Level == SHROUD_RESET ? " (seeded)" : ""))
		.arg(ShroudDay(ri != rows.end() ? ri->second.m_BlockUntil : 0)).arg(r.m_Who);
}

static void ShroudLoad(QSqlDatabase& db)
{
	ShroudRows rows;
	if(!ShroudLoadRows(db, rows))
		return;
	QSqlQuery q(QString(), db);
	if(q.exec("SELECT tickday FROM g_ShroudTick WHERE id=1;") && q.next())
		s_TickSeen = ShroudDayOf(q.value(0));
	s_RowsLock.lockForWrite();
	s_Rows.swap(rows);
	s_RowsLock.unlock();
}

static void ShroudQueue(const AuShroudRequest& r)
{
	s_Mutex.lock();
	s_Requests.append(r);
	s_Mutex.unlock();
	s_Pending.storeRelaxed(1);
}

bool AuShroud::On()
{
	static bool s_On = qEnvironmentVariableIntValue("AU_SHROUD") > 0 && g_Au.IsSceneWorker();
	return s_On;
}

int AuShroud::Today()
{
	return (int)QDateTime::currentDateTimeUtc().date().toJulianDay();
}

ShroudKey AuShroud::KeyOf(const AuPoint& sectorLoc)
{
	return ShroudKey(qRound(sectorLoc.x / SHROUD_SECTOR_PC), qRound(sectorLoc.y / SHROUD_SECTOR_PC),
			qRound(sectorLoc.z / SHROUD_SECTOR_PC));
}

double AuShroud::Fraction(const ShroudKey& k)
{
	return DaSolarSystem::VekTarRadiusFraction(AuPoint(k.x * SHROUD_SECTOR_PC, k.y * SHROUD_SECTOR_PC,
			k.z * SHROUD_SECTOR_PC));
}

int AuShroud::NodesIn(const ShroudKey& k)
{
	Q_UNUSED(k);
	return 0;
}

int AuShroud::LevelOfSector(const AuPoint& sectorLoc)
{
	if(!On())
		return 0;
	ShroudKey k = KeyOf(sectorLoc);
	double f = Fraction(k);
	s_RowsLock.lockForRead();
	int level = ShroudLogic::Level(s_Rows, k, f, DaSolarSystem::VekTarBreakpoints());
	s_RowsLock.unlock();
	return level;
}

int AuShroud::LevelOfSector(const AuPoint& sectorLoc, int& seeded, bool& stored, int& changed, int& blockUntil)
{
	ShroudKey k = KeyOf(sectorLoc);
	double f = Fraction(k);
	seeded = ShroudLogic::SeededLevel(k, f, DaSolarSystem::VekTarBreakpoints());
	stored = false;
	changed = 0;
	blockUntil = 0;
	s_RowsLock.lockForRead();
	ShroudRows::const_iterator ri = s_Rows.find(k);
	int level = seeded;
	if(ri != s_Rows.end())
	{
		stored = true;
		level = ri->second.m_Level;
		changed = ri->second.m_Changed;
		blockUntil = ri->second.m_BlockUntil;
	}
	s_RowsLock.unlock();
	return level;
}

int AuShroud::LevelOfSystem(const DaSolarSystem* system)
{
	if(!On() || !system || system->Galaxy() != ShoresOfHazeron)
		return 0;
	const DaSector* sector = system->FindParentSector();
	if(!sector)
		return 0;
	return LevelOfSector(sector->Location());
}

int AuShroud::LevelAt(const DaAtom* atom)
{
	if(!On() || !atom)
		return 0;
	return LevelOfSystem(atom->FindParentSolarSystem());
}

int AuShroud::SensorPercentAt(const DaAtom* atom)
{
	return ShroudLogic::SensorPercent(LevelAt(atom));
}

unsigned char AuShroud::WireOfSystem(const DaSolarSystem* system)
{
	if(!On())
		return 0;
	return ShroudLogic::Wire(LevelOfSystem(system));
}

bool AuShroud::NoteSystemLevel(quint32 systemId, int level)
{
	s_Mutex.lock();
	QHash<quint32, int>::iterator si = s_SystemLevels.find(systemId);
	bool changed = false;
	if(si == s_SystemLevels.end())
		s_SystemLevels.insert(systemId, level);
	else if(si.value() != level)
	{
		si.value() = level;
		changed = true;
	}
	s_Mutex.unlock();
	return changed;
}

int AuShroud::SetLevel(const AuPoint& sectorLoc, int level, const QString& who)
{
	if(!On())
		return 0;
	ShroudKey k = KeyOf(sectorLoc);
	double f = Fraction(k);
	s_RowsLock.lockForWrite();
	int result = ShroudLogic::Set(s_Rows, k, level, Today(), f, DaSolarSystem::VekTarBreakpoints());
	s_RowsLock.unlock();
	ShroudQueue(AuShroudRequest(REQ_Set, k, level, who));
	return result;
}

int AuShroud::NodeKilled(const AuPoint& sectorLoc, const QString& who)
{
	if(!On())
		return 0;
	ShroudKey k = KeyOf(sectorLoc);
	double f = Fraction(k);
	s_RowsLock.lockForWrite();
	int result = ShroudLogic::NodeKilled(s_Rows, k, Today(), f, DaSolarSystem::VekTarBreakpoints());
	s_RowsLock.unlock();
	ShroudQueue(AuShroudRequest(REQ_NodeKilled, k, 0, who));
	return result;
}

void AuShroud::TickNow(const QString& who)
{
	if(On())
		ShroudQueue(AuShroudRequest(REQ_Tick, ShroudKey(), 0, who));
}

bool AuShroud::DbDue()
{
	if(!On())
		return false;
	return s_Pending.loadRelaxed() || !s_PollTimer.isValid() || s_PollTimer.elapsed() >= SHROUD_POLL_SEC * 1000LL;
}

void AuShroud::DbWork(QSqlDatabase& db)
{
	s_PollTimer.start();
	s_Mutex.lock();
	QList<AuShroudRequest> requests = s_Requests;
	s_Requests.clear();
	s_Pending.storeRelaxed(0);
	s_Mutex.unlock();
	if(!ShroudTables(db))
	{
		if(!requests.isEmpty())
			qWarning() << "AuShroud::DbWork" << requests.size() << "Shroud changes dropped, no table";
		return;
	}
	for(QList<AuShroudRequest>::const_iterator ri = requests.cbegin(); ri != requests.cend(); ri++)
	{
		if((*ri).m_Kind == REQ_Tick)
			ShroudTick(db, true, (*ri).m_Who);
		else
			ShroudApply(db, *ri);
	}
	if(g_Au.m_EnableVekTar && s_TickSeen < Today())
		ShroudTick(db, false, QString());
	ShroudLoad(db);
}
