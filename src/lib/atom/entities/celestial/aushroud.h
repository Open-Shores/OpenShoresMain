// Copyright (c) 2026 OpenShores

#ifndef AuShroud_H
#define AuShroud_H

#include "aupoint.h"
#include "shroudlogic.h"
#include <QString>

class DaAtom;
class DaSolarSystem;
class QSqlDatabase;

class AuShroud
{
public:
	enum REQUEST
	{
		REQ_Set,
		REQ_NodeKilled,
		REQ_Tick
	};

	static bool On();
	static int Today();
	static ShroudKey KeyOf(const AuPoint& sectorLoc);
	static double Fraction(const ShroudKey& k);
	static int NodesIn(const ShroudKey& k);

	static int LevelOfSector(const AuPoint& sectorLoc);
	static int LevelOfSector(const AuPoint& sectorLoc, int& seeded, bool& stored, int& changed, int& blockUntil);
	static int LevelOfSystem(const DaSolarSystem* system);
	static int LevelAt(const DaAtom* atom);
	static int SensorPercentAt(const DaAtom* atom);
	static unsigned char WireOfSystem(const DaSolarSystem* system);
	static bool NoteSystemLevel(quint32 systemId, int level);

	static int SetLevel(const AuPoint& sectorLoc, int level, const QString& who);
	static int NodeKilled(const AuPoint& sectorLoc, const QString& who);
	static void TickNow(const QString& who);

	static bool DbDue();
	static void DbWork(QSqlDatabase& db);
};

#endif // AuShroud_H
