//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: dasolarsystem.cpp,v 1.799 2022/05/19 15:55:59 daveh Exp $
// Copyright (c) 2022 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#include "dasolarsystem.h"
#include "audbload.h"
//
#include "auatomrenderinfo.h"
#include "audice.h"
#include "augleffects.h"
#include "auexpatmo.h"
#include "auexpparticles.h"
#include "auexppost.h"
#include "auglobal.h"
#include "aunoise.h"
#include "auParticleSystem.h"
#include "ausegment.h"
#include "aushroud.h"
#include "aushroudclient.h"
#include "aushroudfog.h"
#include "daarena.h"
#include "daasteroid.h"
#include "daatomlist.h"
#include "dabd.h"
#include "dadesigner.h"
#include "dagalaxy.h"
#include "daitem.h"
#include "danpc.h"
#include "daperson.h"
#include "dasc.h"
#include "dasector.h"
#include "dasolarsystem.h"
#include "auvolclouds.h"
#include "daworldll.h"
#include "dastar.h"
#include "dauniverse.h"
#include "davehicle.h"
#include "daworldgasgiant.h"
#include "daworldglobe.h"
#include "daworldring.h"
#include "daworldringsection.h"
#include "dgdata.h"
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QVariant>
#include <QVector>
#include <QElapsedTimer>
#include <QHash>
#include <QMutex>
#include <QOpenGLContext>

static int s_SystemAtoms = 1;
static int s_SystemEnv = 1;
static int s_SystemFarAtoms = 1;
static int s_SystemFarLast = 1;
static int s_SystemLast = 1;
static int s_SystemWarp = 1;

static AuPoint s_FarOccCenter;
static double s_FarOccRadius = 0;
static int s_FarFrames = 0;
static int s_FarOccFrames = 0;
static int s_FarCulled = 0;
static int s_EnvAirOff = 0;
static int s_EnvAirOffInside = 0;
static int s_EnvUnderWater = 0;
static int s_EnvUnderGround = 0;

static bool SceneGeoInAir(const DaPerson* sceneAtom, AuModelMatrixHash& rmod)
{
	const DaWorldGlobe* home = dynamic_cast<const DaWorldGlobe*>(sceneAtom->FindParentPlanetInEnv());
	return home && rmod.contains(home->Id()) && rmod.ViewLoc(home->Id()).Length() <= home->AtmosphereRadius();
}

static bool SceneInAir(const DaPerson* sceneAtom, AuModelMatrixHash& rmod)
{
	if(sceneAtom->IsInAtmosphere())
		return true;
	return SceneGeoInAir(sceneAtom, rmod);
}
static AuGLVAO* s_FarOccVAO = 0;
static QOpenGLContext* s_FarOccContext = 0;

//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

// Universe map of intergalactic wormhole connections. These are all set up to create two-way connections. There are no
// one-way intergalactic wormholes.
class AuGConn_
{
public:
	GALAXY						m_FromGalaxy;
	bool						m_OneWayOnly;	// If true there are no wormholes at the core, only one-ways at stellar blackholes.
	GALAXY						m_ToGalaxy;
	AuPoint						m_VecToDest;

public:
	/*
	inline AuGConn_(GALAXY fromGalaxy, GALAXY toGalaxy, const AuPoint& vecToDest)
	{
		m_FromGalaxy = fromGalaxy;
		m_ToGalaxy = toGalaxy;
		m_VecToDest = vecToDest;
	}
	*/

	// 'degreesToDest' is trigonometric 0 to right, 90 up, 180 left, 270 down
	inline AuGConn_(GALAXY fromGalaxy, GALAXY toGalaxy, double degreesToDest, bool oneWayOnly=false)
	{
		m_FromGalaxy = fromGalaxy;
		m_OneWayOnly = oneWayOnly;
		m_ToGalaxy = toGalaxy;
		m_VecToDest = AuPoint(1,0).RotateZ(degreesToDest*DEG2RAD);
		m_VecToDest.Unit();
	}
};

// NOTE: There are no intergalactic wormholes between dimensions.
AuGConn_ s_GConns[] =
{
	AuGConn_(ThustrasEye, RansuulsFlamingSword, -40),
	AuGConn_(RansuulsFlamingSword, ThustrasEye, 140),

	AuGConn_(RansuulsFlamingSword, BlackHole, 280),
	AuGConn_(BlackHole, RansuulsFlamingSword, 100),

	AuGConn_(BlackHole, DyrathonsRetreat, 185),
	AuGConn_(DyrathonsRetreat, BlackHole, 5),

	AuGConn_(BlackHole, SevenTen, -45),
	AuGConn_(SevenTen, BlackHole, 135),

	AuGConn_(SevenTen, FallenLegionsOfMuturon, 50),
	AuGConn_(FallenLegionsOfMuturon, SevenTen, 230),

	AuGConn_(FallenLegionsOfMuturon, HeartOfVictorus, 100),
	AuGConn_(HeartOfVictorus, FallenLegionsOfMuturon, 280),

	AuGConn_(SevenTen, AndromedaRising, -50),
	AuGConn_(AndromedaRising, SevenTen, 130),

	AuGConn_(AndromedaRising, InkarBorderRegion, 200),
	AuGConn_(InkarBorderRegion, AndromedaRising, 20),

	AuGConn_(DyrathonsRetreat, ShoresOfHazeron, -75),
	AuGConn_(ShoresOfHazeron, DyrathonsRetreat, 105),

	AuGConn_(ShoresOfHazeron, InkarBorderRegion, -30),
	AuGConn_(InkarBorderRegion, ShoresOfHazeron, 150),

	AuGConn_(EdgeOfTheRift, VeilOfTargoss, -45),
	AuGConn_(VeilOfTargoss, EdgeOfTheRift, 135),

	AuGConn_(VeilOfTargoss, VreenoxEclipse, -50),
	AuGConn_(VreenoxEclipse, VeilOfTargoss, 130),

	AuGConn_(VreenoxEclipse, Core, 195),
	AuGConn_(Core, VreenoxEclipse, 15),

	AuGConn_(Core, HouseZanathar, 135),
	AuGConn_(HouseZanathar, Core, -45),

	AuGConn_(HouseZanathar, FallasEmbrace, 125),
	AuGConn_(FallasEmbrace, HouseZanathar, -55),

	AuGConn_(FallasEmbrace, EdgeOfTheRift, 20),
	AuGConn_(EdgeOfTheRift, FallasEmbrace, 200),

	AuGConn_(HouseZanathar, MuturonEncounter, 225),
	AuGConn_(MuturonEncounter, HouseZanathar, 45),

	AuGConn_(MuturonEncounter, CrownOfOthon, -60),
	AuGConn_(CrownOfOthon, MuturonEncounter, 120),

	AuGConn_(Core, IndigoSea, -50),
	AuGConn_(IndigoSea, Core, 130),

	AuGConn_(IndigoSea, VulcansForge, -40),
	AuGConn_(VulcansForge, IndigoSea, 140),

	AuGConn_(DyrathonsRetreat, FallasEmbrace, -100),
	AuGConn_(FallasEmbrace, DyrathonsRetreat, 80),

	AuGConn_(AndromedaRising, VreenoxEclipse, -105),
	AuGConn_(VreenoxEclipse, AndromedaRising, 75),

	// One-way connections only to milky way.
	AuGConn_(InkarBorderRegion, MilkyWay, -140, true),
	AuGConn_(MilkyWay, InkarBorderRegion, 40, true),

	AuGConn_(EdgeOfTheRift, MilkyWay, 50, true),
	AuGConn_(MilkyWay, EdgeOfTheRift, -130, true),
};
int s_GConCount = sizeof(s_GConns)/sizeof(AuGConn_);

//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

DaSolarSystem::DaSolarSystem()
{
	m_CatalogNameValid = false;
	m_Final = false;
	m_GenHab = HABITABLE_Unspecified;
	m_CompanionsDescending = false;
	m_GenSeed = 0;
//	m_glModels = 0;
	m_HighestQShip = 0;
	m_isOnlyStarFieldLoaded = false;
	m_StarLight = -1.f;		// unset state.
	m_StrongGravity = 0;	// unknown
	m_WarpSignature = 0;
	m_WormholesFinalized = false;
	m_WormholesPositioned = false;
}

DaSolarSystem::~DaSolarSystem()
{
}

DaSolarSystem::DaSolarSystem(const DaSolarSystem &rhs) : DaAtom(rhs)
{
	m_StrongGravity = rhs.m_StrongGravity;
	m_Final = rhs.m_Final;
	m_GenHab = rhs.m_GenHab;
	m_CompanionsDescending = rhs.m_CompanionsDescending;
	m_GenSeed = rhs.m_GenSeed;
	m_HighestQShip = rhs.m_HighestQShip;
	m_isOnlyStarFieldLoaded = rhs.m_isOnlyStarFieldLoaded;
	m_WormholesFinalized = rhs.m_WormholesFinalized;
	m_WormholesPositioned = rhs.m_WormholesPositioned;

	rhs.m_HengeDestLock.lock();
	m_HengeDest = rhs.m_HengeDest;
	rhs.m_HengeDestLock.unlock();

	rhs.m_LastAvatarAccountActiveLock.lock();
	m_LastAvatarAccountActive = rhs.m_LastAvatarAccountActive;
	rhs.m_LastAvatarAccountActiveLock.unlock();

	rhs.m_CatalogNameLock.lockForRead();
	m_CatalogNameValid = rhs.m_CatalogNameValid;
	if(rhs.m_CatalogNameValid)
		m_CatalogName = rhs.m_CatalogName;
	rhs.m_CatalogNameLock.unlock();

	rhs.m_DetectedByLock.lockForRead();
	m_DetectedBy = rhs.m_DetectedBy;
	rhs.m_DetectedByLock.unlock();

	rhs.m_EmpiresPresentLock.lockForRead();
	m_EmpiresPresent = rhs.m_EmpiresPresent;
	rhs.m_EmpiresPresentLock.unlock();

	rhs.m_ExploredByLock.lockForRead();
	m_ExploredBy = rhs.m_ExploredBy;
	rhs.m_ExploredByLock.unlock();

	rhs.m_ScannedByLock.lockForRead();
	m_ScannedBy = rhs.m_ScannedBy;
	rhs.m_ScannedByLock.unlock();

	rhs.m_LastFlagInfluenceLock.lockForRead();
	m_LastFlagInfluence = rhs.m_LastFlagInfluence;
	rhs.m_LastFlagInfluenceLock.unlock();

	rhs.m_LastOfficerVisitLock.lockForRead();
	m_LastOfficerMod = rhs.m_LastOfficerMod;
	m_LastOfficerVisit = rhs.m_LastOfficerVisit;
	rhs.m_LastOfficerVisitLock.unlock();

	rhs.m_LastPersonVisitLock.lockForRead();
	m_LastPersonMod = rhs.m_LastPersonMod;
	m_LastPersonScene = rhs.m_LastPersonScene;
	m_LastPersonVisit = rhs.m_LastPersonVisit;
	rhs.m_LastPersonVisitLock.unlock();

	rhs.m_LastPirateLock.lockForRead();
	m_LastPirateShip = rhs.m_LastPirateShip;
	m_LastPirateStation = rhs.m_LastPirateStation;
	rhs.m_LastPirateLock.unlock();

	rhs.m_NameLock.lockForRead();
	m_sName = rhs.m_sName;
	rhs.m_NameLock.unlock();

	rhs.m_WarpSignatureLock.lock();
	m_LastWarpMod = rhs.m_LastWarpMod;
	m_WarpSignature = rhs.m_WarpSignature;
	rhs.m_WarpSignatureLock.unlock();

	rhs.m_StarLightLock.lockForRead();
	m_StarLight = rhs.m_StarLight;
	rhs.m_StarLightLock.unlock();

	rhs.m_WormholesLock.lockForRead();
	m_Wormholes = rhs.m_Wormholes;
	rhs.m_WormholesLock.unlock();

	rhs.m_CommodityExchangeLock.lockForRead();
	m_CommodityExchange = rhs.m_CommodityExchange;
	rhs.m_CommodityExchangeLock.unlock();
}

// Transmit updates to this atom to a client.
// 'tmLastRefresh' is the last time the client received an update.
void DaSolarSystem::TxUpdate(QDataStream& toClient, const AuTime& tmLastUpdate, const AuElapsedTimer& lastTx,
		const DaPerson& sceneAtom)
{
	DaAtom::TxUpdate(toClient, tmLastUpdate, lastTx, sceneAtom);

	// Do not send the name to people whose empire has not explored this system.
	if(HasName() && IsExploredBy(sceneAtom.EmpireId()))
	{
		m_NameLock.lockForRead();
		toClient << m_sName;
		m_NameLock.unlock();
	}
	else
		toClient << QString();

	m_WormholesLock.lockForRead();
	m_Wormholes.Tx(toClient);
	m_WormholesLock.unlock();

	m_ExploredByLock.lockForRead();
	toClient << m_ExploredBy;			// Empire ids that have explored this system.
	m_ExploredByLock.unlock();

	m_ScannedByLock.lockForRead();
	toClient << m_ScannedBy;			// Empire ids that have scanned this system.
	m_ScannedByLock.unlock();

	toClient << (quint8)(GenHabWire() | AuShroud::WireOfSystem(this));
	toClient << m_GenSeed;
}

// Receive updates to this atom from a server.
void DaSolarSystem::RxUpdate(QDataStream& fromServer, bool isFirstUpdate)
{
	DaAtom::RxUpdate(fromServer, isFirstUpdate);
	fromServer >> m_sName;
	m_Wormholes.Rx(fromServer);
	fromServer >> m_ExploredBy;			// Empire ids that have explored this system.
	fromServer >> m_ScannedBy;			// Empire ids that have scanned this system.
	quint8 ui8;
	fromServer >> ui8;
	m_GenHab = (HABITABILITY)(ui8 & 0x07);
	m_CompanionsDescending = (ui8 & c_GenHabDescending) != 0;
	AuShroudClient::NoteWire(Id().GetID(), ui8);
	fromServer >> m_GenSeed;
}

// Refresh data from valid counterpart.
bool DaSolarSystem::Refresh(DaAtom* pAtom, AuAtomRenderInfo* ari)
{
	DaAtom::Refresh(pAtom, ari);

	const DaSolarSystem* pA = (const DaSolarSystem*)pAtom;
	m_GenHab = pA->m_GenHab;
	m_CompanionsDescending = pA->m_CompanionsDescending;
	m_GenSeed = pA->m_GenSeed;

	pA->m_ExploredByLock.lockForRead();
	m_ExploredByLock.lockForWrite();
	m_ExploredBy = pA->m_ExploredBy;
	m_ExploredByLock.unlock();
	pA->m_ExploredByLock.unlock();

	pA->m_ScannedByLock.lockForRead();
	m_ScannedByLock.lockForWrite();
	m_ScannedBy = pA->m_ScannedBy;
	m_ScannedByLock.unlock();
	pA->m_ScannedByLock.unlock();

	pA->m_NameLock.lockForRead();
	m_NameLock.lockForWrite();
	m_sName = pA->m_sName;
	m_NameLock.unlock();
	pA->m_NameLock.unlock();

	pA->m_WormholesLock.lockForRead();
	m_WormholesLock.lockForWrite();
	m_Wormholes = pA->m_Wormholes;
	m_WormholesLock.unlock();
	pA->m_WormholesLock.unlock();

	return false;
}

DaAtom *DaSolarSystem::Clone() const
{
	return new DaSolarSystem(*this);
}

void DaSolarSystem::Create(HABITABILITY genHab, quint32 genSeed)
{
	Q_ASSERT(genHab == HABITABLE_HomeWorld || genHab == HABITABLE_System || genHab == HABITABLE_EmptySystem);
	DaAtom::Create();
	m_GenHab = genHab;
	m_GenSeed = genSeed;
}

// Returns the default name of this solar system, based on galaxy catalog code and galaxy location.
// e.g. WOU'WWK'JL'a
QString DaSolarSystem::CatalogName() const
{
	if(IsEmptySystem())
		return "";

	// It is not valid. Wait on the mutex.
	m_CatalogNameLock.lockForRead();
	if(m_CatalogNameValid)
	{
		// Whoever unlocked the mutex must have done the work.
		QString n(m_CatalogName);
		m_CatalogNameLock.unlock();
		return n;
	}
	m_CatalogNameLock.unlock();

	const DaGalaxy* galaxy = FindParentGalaxy();
	if(!galaxy)
		return "";

	// This location will be in parsecs. System locations are rounded to one decimal place so we don't expect 1/100th's.
	AuPoint gloc;
	GetLocationRelativeToParent(gloc, galaxy);
	QString n(CatalogName(gloc));
	m_CatalogNameLock.lockForWrite();
	m_CatalogName = n;
	m_CatalogNameValid = true;
	m_CatalogNameLock.unlock();
	return n;
}

//static
QString DaSolarSystem::CatalogName(const AuPoint& galaxyLoc)
{
	AuPoint gloc(galaxyLoc * 10);								// So the significant numbers are not fractional.

	// Determine octant from signs of coordinate.
	int octant;
	if(gloc.z >= 0)
	{
		// Positive Z is octants 0-3, counter-clockwise starting from top right, +,+,+.
		if(gloc.x >= 0)
		{
			if(gloc.y >= 0)
				octant = 0;
			else
				octant = 3;
		}
		else
		{
			if(gloc.y >= 0)
				octant = 1;
			else
				octant = 2;
		}
	}
	else
	{
		// Negative Z is octants 4-7, counter-clockwise starting from top right, +,+,-.
		if(gloc.x >= 0)
		{
			if(gloc.y >= 0)
				octant = 4;
			else
				octant = 7;
		}
		else
		{
			if(gloc.y >= 0)
				octant = 5;
			else
				octant = 6;
		}
	}
	QString octantNames[8] =
	{
		"a",
		"b",
		"c",
		"d",
		"e",
		"f",
		"g",
		"h"
	};

	AuId idx((quint32)fabs((double)round(gloc.x)));
	AuId idy((quint32)fabs((double)round(gloc.y)));
	AuId idz((quint32)fabs((double)round(gloc.z)));

	/*
	if(includeGalaxy)
		m_CatalogName = QString("%1'%2'%3.%4.%7")
			.arg(idx.StringId())
			.arg(idy.StringId())
			.arg(idz.StringId())
			.arg(octantNames[octant])
			.arg(GalaxyCatalog(galaxy->Galaxy()));
	else
	*/

	QString n = QString("%1'%2'%3'%4")
		.arg(idx.StringId())
		.arg(idy.StringId())
		.arg(idz.StringId())
		.arg(octantNames[octant]);
	return n;
}

QString DaSolarSystem::Name() const
{
	if(IsEmptySystem())
		return "";
	m_NameLock.lockForRead();
	if(!m_sName.isEmpty())
	{
		QString s(m_sName);
		m_NameLock.unlock();
		return s;
	}
	m_NameLock.unlock();

	QString catName = CatalogName();
	if(catName.isEmpty())
		return QString(tr("System %1")).arg(Id().StringId());
	return catName;
}

void DaSolarSystem::StarMapInfo(quint32 empireId, AuStarMapSystem& sm) const
{
	sm.m_Name = NameKnownTo(empireId);
	sm.m_Loc = Location();
	sm.m_GenHab = GenHabWire();
	sm.m_GenSeed = GenSeed();
	bool isExplored = IsExploredBy(empireId);
	if(isExplored)
	{
		sm.m_InfoBits = AuStarMapSystem::Explored;				// System was explored by 'empireId'.
		if(IsScannedBy(empireId))
			sm.m_InfoBits |= AuStarMapSystem::Scanned;			// System was scanned by 'empireId'.
	}

	if(IsCoreBlackHole())
		sm.m_InfoBits |= AuStarMapSystem::CoreBlackHole;		// System contains the galaxy's core black hole.
	if(IsEmptySystem())
		sm.m_InfoBits |= AuStarMapSystem::EmptySystem;			// System contains no sun or worlds.

	quint32 ds = DetectedSignalStrength(empireId);				// Signal strength detected by empireId.
	if(ds > 0)
		sm.SetDetectedSignalStrength(ds);						// System emissions were detected.

	if(isExplored)
	{
		// This system is explored. We know where the wormholes go, even if they are not explored by us.
		// Fill the system record with information about wormholes, both explored and unexplored.
		const AuWormholeArray& wha = LockWormholes();
		for(AuWormholeArray::const_iterator wi = wha.cbegin(); wi != wha.cend(); wi++)
		{
			// Create a wormhole record for the viewer.
			AuStarMapWormhole gvwh((*wi).IsExploredBy(empireId), (*wi).Polarity(), (*wi).SectorVecToDestination());
			sm.m_Wormholes.append(gvwh);
		}
		UnlockWormholes();
	}
}

// create the primary star and possibly one or two companions
// returns the primary star; it has not been added to the solar system's atom list
// NOTE: Does not create planets or other system contents.
DaStar* DaSolarSystem::CreateStars() const
{
	AuEther* ether = Ether();
	if(!ether)
		return 0;
	AuDice dice(m_GenSeed);
	// Determine the general nature of the system: solitary, binary, or trinary
	// The core is always at least a binary, so blackhole always has a companion star.
	bool isCoreBlackHole = IsCoreBlackHole();
	int lNature = dice.Roll(2,6, isCoreBlackHole ? 6 : 0);	// +6 guarantees a secondary star.
	bool isStellarBlackHole = false;
	if(!isCoreBlackHole && m_GenHab == HABITABLE_System)
	{
		// Check to see if this is a stellar black hole system.
		int nat = dice.Roll(1,100);
		if(nat <= 2)	// 2% chance?
		{
			isStellarBlackHole = true;
			lNature = dice.Roll(2,6, 6);	// +6 guarantees a secondary star.
		}
	}
	int lStars;
	if(lNature >= 12)
		lStars = 3;	// trinary system
	else if(lNature >= 8)
		lStars = 2;	// binary system
	else
		lStars = 1;	// solitary system

	//qDebug("DaSolarSystem::CreateStars - Creating %d stars.", lStars);

	int lCompTypeMod=0,lCompSizeMod=0;
	DaStar* pPrimary = 0;
	for(int lStar=0; lStar<lStars; lStar++)
	{
		DaStar* pStar = new DaStar;
		pStar->ConnectSignals();
		pStar->Create();
		if(lStar == 0)
		{
			// primary star
			pStar->SetPosAndOrient(AuAtomPos(Id(), AuMatrix4x4()));
			ether->AddAtom(pStar);

			pPrimary = pStar;
			if(isCoreBlackHole)
			{
				// Create the black hole star.
				GALAXY galaxy = Galaxy();
				pStar->GenSupermassiveBlackHole(dice, galaxy, lCompTypeMod, lCompSizeMod);

				// Init orbit zones now that we know the type and size of the star.
				pStar->InitBlackHoleZones(galaxy);
			}
			else if(isStellarBlackHole)
			{
				// Create the black hole star.
				pStar->GenStellarBlackHole(dice, lCompTypeMod, lCompSizeMod);

				// Init orbit zones now that we know the type and size of the star.
				pStar->InitBlackHoleZones(GALAXY_Count);
			}
			else
			{
				// 1% chance for a neutron star
				if(m_GenHab == HABITABLE_System && dice.Roll(1,100) <= 1)
					pStar->GenNeutronStar(dice, lCompTypeMod, lCompSizeMod);
				else
				{
					lCompTypeMod = pStar->GenPrimaryType(dice);
					dice.Random();
					lCompSizeMod = pStar->GenPrimarySize(dice);
				}
				pStar->InitZones();		// Init orbit zones now that we know the type and size of the star.
			}
		}
		else
		{
			// Companion stars orbit the primary.
			Q_ASSERT(pPrimary);
			pStar->SetPosAndOrient(AuAtomPos(pPrimary->Id(), AuMatrix4x4()));
			ether->AddAtom(pStar);

			int companion;
			if(m_GenHab == HABITABLE_System && (pPrimary->IsAnyBlackHole() || pPrimary->IsNeutronStar()))
				companion = lStar;	// Push companions of black holes and neutron stars farther out.
			else
				companion = lStar-1;
			char chCompanionOrbit = pPrimary->GenCompanionOrbit(dice, companion);
			dice.Random();
			Q_ASSERT(chCompanionOrbit >= 0);
			pStar->SetOrbit(chCompanionOrbit);

			// Determine maximum number of orbits.
			// Minimum orbit that can be occupied by the companion star.
			char chMinOrb = pPrimary->MinOrbitAvailableFrom(chCompanionOrbit);
			// Maximum number of orbits for companion.
			char chCompMaxOrbits = chCompanionOrbit - chMinOrb;
			if(chCompMaxOrbits > chCompanionOrbit/2)
			{
				chCompMaxOrbits = chCompanionOrbit/2;
				chMinOrb = chCompanionOrbit - chCompMaxOrbits;
			}
			pStar->SetMaxOrbits(chCompMaxOrbits);

			// Generate a companion star that fits within the orbit space available.
			do
			{
				// 1% chance for a neutron star
				if(m_GenHab == HABITABLE_System && dice.Roll(1,100) <= 1)
					pStar->GenNeutronStar(dice, lCompTypeMod, lCompSizeMod);
				else
				{
					pStar->GenCompanionType(dice, lCompTypeMod);
					dice.Random();
					pStar->GenCompanionSize(dice, lCompSizeMod);
				}
				pStar->InitZones();		// Init orbit zones now that we know the type and size of the star.
			}
			while(pStar->RadiusInOrbits() > chCompMaxOrbits);

			// reserve orbit zones around parent
			// max orbit this star might use around primary.
			char chMaxOrb = chCompanionOrbit + chCompMaxOrbits;
			pPrimary->ReserveZones(chMinOrb, chMaxOrb);
		}
		if(m_GenHab == HABITABLE_System)
			pStar->ApplyExoticType(m_GenSeed, lStar);
		pStar->SetNormal();	// New atom is ready for normal thread processing.
	}
	return pPrimary;
}

// create the primary star and possibly one or two companions
// returns the primary star; it has not been added to the solar system's atom list
// NOTE: Does not create planets or other system contents.
DaStar* DaSolarSystem::CreateStarsForScan(GALAXY galaxy) const
{
	AuEther* ether = Ether();
	if(!ether)
		return 0;
	AuDice dice(m_GenSeed);
	// Determine the general nature of the system: solitary, binary, or trinary
	// The core is always at least a binary, so blackhole always has a companion star.
	bool isCoreBlackHole = IsCoreBlackHole();
	int lNature = dice.Roll(2,6, isCoreBlackHole ? 6 : 0);	// +6 guarantees a secondary star.
	bool isStellarBlackHole = false;
	if(!isCoreBlackHole && m_GenHab == HABITABLE_System)
	{
		// Check to see if this is a stellar black hole system.
		int nat = dice.Roll(1,100);
		if(nat <= 2)	// 2% chance?
		{
			isStellarBlackHole = true;
			lNature = dice.Roll(2,6, 6);	// +6 guarantees a secondary star.
		}
	}
	int lStars;
	if(lNature >= 12)
		lStars = 3;	// trinary system
	else if(lNature >= 8)
		lStars = 2;	// binary system
	else
		lStars = 1;	// solitary system

	int lCompTypeMod=0,lCompSizeMod=0;
	DaStar* pPrimary = 0;
	for(int lStar=0; lStar<lStars; lStar++)
	{
		DaStar* pStar = new DaStar;
		pStar->CreateForScan();		// NOTE: This does not create any planets. Ids are client local, not real.
		if(lStar == 0)
		{
			// primary star
			pStar->SetPosAndOrient(AuAtomPos(Id(), AuMatrix4x4()));
			ether->AddAtom(pStar);

			pPrimary = pStar;
			if(isCoreBlackHole)
			{
				// Create the black hole star.
				pStar->GenSupermassiveBlackHole(dice, galaxy, lCompTypeMod, lCompSizeMod);

				// Init orbit zones now that we know the type and size of the star.
				pStar->InitBlackHoleZones(galaxy);
			}
			else if(isStellarBlackHole)
			{
				// Create the black hole star.
				pStar->GenStellarBlackHole(dice, lCompTypeMod, lCompSizeMod);

				// Init orbit zones now that we know the type and size of the star.
				pStar->InitBlackHoleZones(GALAXY_Count);
			}
			else
			{
				// 1% chance for a neutron star
				if(m_GenHab == HABITABLE_System && dice.Roll(1,100) <= 1)
					pStar->GenNeutronStar(dice, lCompTypeMod, lCompSizeMod);
				else
				{
					lCompTypeMod = pStar->GenPrimaryType(dice);
					dice.Random();
					lCompSizeMod = pStar->GenPrimarySize(dice);
				}
				pStar->InitZones();		// Init orbit zones now that we know the type and size of the star.
			}
		}
		else
		{
			// Companion stars orbit the primary.
			Q_ASSERT(pPrimary);
			pStar->SetPosAndOrient(AuAtomPos(pPrimary->Id(), AuMatrix4x4()));
			ether->AddAtom(pStar);

			int companion;
			if(m_GenHab == HABITABLE_System && (pPrimary->IsAnyBlackHole() || pPrimary->IsNeutronStar()))
				companion = lStar;	// Push companions of black holes and neutron stars farther out.
			else
				companion = lStar-1;
			char chCompanionOrbit = pPrimary->GenCompanionOrbit(dice, companion);
			dice.Random();
			Q_ASSERT(chCompanionOrbit >= 0);
			pStar->SetOrbit(chCompanionOrbit);

			// Determine maximum number of orbits.
			// Minimum orbit that can be occupied by the companion star.
			char chMinOrb = pPrimary->MinOrbitAvailableFrom(chCompanionOrbit);
			// Maximum number of orbits for companion.
			char chCompMaxOrbits = chCompanionOrbit - chMinOrb;
			if(chCompMaxOrbits > chCompanionOrbit/2)
			{
				chCompMaxOrbits = chCompanionOrbit/2;
				chMinOrb = chCompanionOrbit - chCompMaxOrbits;
			}
			pStar->SetMaxOrbits(chCompMaxOrbits);

			// Generate a companion star that fits within the orbit space available.
			do
			{
				// 1% chance for a neutron star
				if(m_GenHab == HABITABLE_System && dice.Roll(1,100) <= 1)
					pStar->GenNeutronStar(dice, lCompTypeMod, lCompSizeMod);
				else
				{
					pStar->GenCompanionType(dice, lCompTypeMod);
					dice.Random();
					pStar->GenCompanionSize(dice, lCompSizeMod);
				}
				pStar->InitZones();		// Init orbit zones now that we know the type and size of the star.
			}
			while(pStar->RadiusInOrbits() > chCompMaxOrbits);

			// reserve orbit zones around parent
			// max orbit this star might use around primary.
			char chMaxOrb = chCompanionOrbit + chCompMaxOrbits;
			pPrimary->ReserveZones(chMinOrb, chMaxOrb);
		}
		if(m_GenHab == HABITABLE_System)
			pStar->ApplyExoticType(m_GenSeed, lStar);
		pStar->SetNormal();	// New atom is ready for normal thread processing.
	}
	return pPrimary;
}

// Report a longer description of this atom for examination purposes.
QString DaSolarSystem::Description() const
{
	AuPoint fLoc = Location();
	return QString("(%1, %2, %3)").arg(fLoc.x).arg(fLoc.y).arg(fLoc.z);
}

// Prepare subatoms that may not exist until requested from the server.
// On the server farm this is ONLY CALLED ON THE SCENE MANAGER.
void DaSolarSystem::FinalizeContents()
{
	if(IsFinal())
		return;
	SetFinal(true);

	//qDebug() << "DaSolarSystem::FinalizeContents" << *this << "habitability =" << HabitabilityName(GenHab());
	if(IsEmptySystem())
	{
		// Notify scene master that we finalized a solar system.
		emit SolarSystemFinal(Id());
		SetModified(NOTIFY_Database);
		return;
	}
	else if(m_GenHab == HABITABLE_HomeWorld)
	{
		CreateHomeWorld();
		return;
	}

	// Create primary star and companions using the last gen seed that was set.
	DaStar* primary = CreateStars();
	if(!primary)
		return;	// wut?

	// Create planets around the stars, invoking logic to increase the prevalence of habitable worlds.
	primary->CreatePlanets(GenHab());
	if(primary->IsStellarBlackHole())
		m_StrongGravity = 3;
	else if(primary->IsNeutronStar())
		m_StrongGravity = 4;
	ApplyCustomWorlds(primary);

	// Notify the world that a solar system was finalized.
	// Signals the addition of all the nu atoms so they get saved in the db.
	AddFinalPrimary(primary);
	SetLastPersonVisited();	// Prevent immediate decay of the nuly generated system contents.
	SetModified(NOTIFY_Database);
}

void DaSolarSystem::AddFinalPrimary(DaStar* primary)
{
	//qDebug("DaSolarSystem::AddFinalPrimary %d primary %d",
			//Id().GetID(), primary->Id().GetID());
	//Q_ASSERT(g_Au.IsSceneManager());
	SetNameIncludePlanets(Name(), false);
	{
		DaAtomList named;
		primary->ListNormalSubatomsRecursive(named);
		for(DaAtomList::const_iterator it = named.cbegin(); it != named.cend(); it++)
			if(DaWorldGlobe* w = dynamic_cast<DaWorldGlobe*>(*it))
				w->ApplyCustomName();
	}

	PositionWormholes();

	// Signal the addition of all the nu atoms so they get saved in the db.
	DaAtomList allNew;
	primary->ListNormalSubatomsRecursive(allNew);
	for(DaAtomList::const_iterator it = allNew.begin(); it != allNew.end(); it++)
	{
		DaAtom* pAtom = *it;
		pAtom->InitSystemPosition();
		g_Au.AtomAdded(pAtom->Id());
	}

	// It is important to add the primary last; this causes it to be stored in
	// the database last. This cues the Scene Worker server that all of the
	// solar system's contents have been stored in the database. Otherwise, it
	// may load an assigned solar system before it has been completely stored.
	g_Au.AtomAdded(primary->Id());

	//qDebug("DaSolarSystem::AddFinalPrimary %d notifying scene master", Id().GetID());

	// Notify scene master that we finalized a solar system. It will load the primary star so the scene master knows it is explored.
	emit SolarSystemFinal(Id());

	//qDebug("DaSolarSystem::AddFinalPrimary %d done", Id().GetID());
}

void DaSolarSystem::PrepareForResourceScan(const QString& catalogName, const QString& systemName, GALAXY galaxy,
		HABITABILITY genHab, quint32 genSeed, bool isCoreBlackHole, const AuMatrix4x4& systemT, float starLight)
{
	SetFinal(true);
	m_NameLock.lockForWrite();
	m_sName = systemName;
	m_NameLock.unlock();

	m_CatalogNameLock.lockForWrite();
	m_CatalogName = catalogName;
	m_CatalogNameValid = true;
	m_CatalogNameLock.unlock();

	ChangePosAndOrientNotParent(AuAtomPos(ParentId(), systemT));

	CreateContentsForScan(galaxy, genHab, genSeed, isCoreBlackHole);

	m_StarLightLock.lockForWrite();
	m_StarLight = starLight;
	m_StarLightLock.unlock();

	DaAtomList subs;
	ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
		(*it)->PrepareForScan();
}

void DaSolarSystem::CreateContentsForScan(GALAXY galaxy, HABITABILITY genHab, quint32 genSeed, bool isCoreBlackHole)
{
	m_CompanionsDescending = ((quint8)genHab & c_GenHabDescending) != 0;
	genHab = (HABITABILITY)((quint8)genHab & 0x07);
	m_GenHab = genHab;
	m_GenSeed = genSeed;
	m_StrongGravity = isCoreBlackHole ? 2 : 1;
	if(genHab == HABITABLE_EmptySystem)
		return;

	if(genHab == HABITABLE_HomeWorld)
	{
		for(int attempt=0; attempt<64; attempt++)
		{
			DaStar* primary = CreateStarsForScan(galaxy);
			if(!primary)
				return;
			primary->CreatePlanetsForScan(GenHab(), galaxy);
			int eludium = 0;
			int lumenite = 0;
			if(primary->GetHabitableWorld(HABITABLE_HomeWorld))
				primary->FindStartupResources(eludium, lumenite);
			if(eludium >= 10 && lumenite >= 10)
			{
				if(primary->IsStellarBlackHole())
					m_StrongGravity = 3;
				else if(primary->IsNeutronStar())
					m_StrongGravity = 4;
				return;
			}
			TrashSubatom(primary->Id());
			int randFunc = m_GenSeed % 12;
			do
			{
				double noise = AuNoise::IntegerNoise(randFunc, m_GenSeed);
#if defined(Q_OS_MACOS)
				m_GenSeed += (quint32)(qint64)(noise * 0xffffffff);
#else
				m_GenSeed += (quint32)(noise * 0xffffffff);
#endif
			}
			while(!m_GenSeed);
		}
		return;
	}

	DaStar* primary = CreateStarsForScan(galaxy);	// Create primary star and companions
	if(!primary)
		return;	// wut?

	// Create planets around the stars, invoking logic to increase the prevalence of habitable worlds.
	primary->CreatePlanetsForScan(GenHab(), galaxy);
	if(primary->IsStellarBlackHole())
		m_StrongGravity = 3;
	else if(primary->IsNeutronStar())
		m_StrongGravity = 4;
	ApplyCustomWorlds(primary);
}

void DaSolarSystem::ApplyCustomWorlds(DaStar* primary)
{
	DaAtomList all;
	primary->ListNormalSubatomsRecursive(all);
	QString catalog = CatalogName();
	for(DaAtomList::const_iterator it = all.cbegin(); it != all.cend(); it++)
		if(DaWorldGlobe* w = dynamic_cast<DaWorldGlobe*>(*it))
			w->ApplyCustomWorld(catalog);

	DaWorldGlobe* hab = dynamic_cast<DaWorldGlobe*>(primary->GetHabitableWorld(HABITABLE_System));
	if(!hab)
	{
		int bestGap = 99;
		for(DaAtomList::const_iterator it = all.cbegin(); it != all.cend(); it++)
		{
			DaWorldGlobe* w = dynamic_cast<DaWorldGlobe*>(*it);
			if(!w || w->IsSatellite() || w->BodyType() != BODY_Planet)
				continue;
			int zone = (int)w->OrbitZone();
			if(zone > (int)OZONE_Frigid)
				continue;
			int gap = abs(zone - (int)OZONE_Habitable);
			bool better = !hab || gap < bestGap;
			if(!better && gap == bestGap)
				better = zone < (int)OZONE_Habitable
						? w->OrbitRadius() > hab->OrbitRadius() : w->OrbitRadius() < hab->OrbitRadius();
			if(better)
			{
				hab = w;
				bestGap = gap;
			}
		}
	}
	if(hab)
		hab->ApplyCustomWorld(catalog, true);
}

// Return a planet suitable for a homeworld.
// Regenerates the stars and planets of this system to achieve this.
// This is only called on the scene manager.
// This is also called when running in single-user off-line designer mode.
DaWorldGlobe* DaSolarSystem::CreateHomeWorld()
{
	//qDebug() << "DaSolarSystem::CreateHomeWorld" << Id() << Name();
	//Q_ASSERT(g_Au.IsSceneManager());
	//Q_ASSERT(m_GenHab == HABITABLE_HomeWorld);
	// Generate stars and planets repeatedly until we're satisfied with the result.
	DaStar* primary;
	DaWorldGlobe* pHomeWorld;
	do
	{
		// Create primary star and companions using the last gen seed that was set.
		primary = CreateStars();

		// Create planets around the stars, invoking 'homeworld' logic.
		primary->CreatePlanets(GenHab());
		//qDebug() << "DaSolarSystem::CreateHomeWorld" << Id() << Name() << "Generated system contents, primary" << primary->Id();

		// To be a valid home system, insure there is eludium and lumenite present.
		// Due to the way resources are distributed on the terrain, this test is not perfect. It is possible to detect
		// lumenite without ever finding a mineable quantity of it anywhere. Eludium is rarely a problem because when it
		// is present it tends to be abundant.
		int eludium = 0;
		int lumenite = 0;
		pHomeWorld = dynamic_cast<DaWorldGlobe*>(primary->GetHabitableWorld(HABITABLE_HomeWorld));
		if(pHomeWorld)
		{
			primary->FindStartupResources(eludium, lumenite);
			//qDebug() << "DaSolarSystem::CreateHomeWorld" << Id() << Name() << "eludium" << eludium << "lumenite" << lumenite;
		}
		//else
			//qDebug() << "DaSolarSystem::CreateHomeWorld" << Id() << Name() << "no suitable homeWorld";

		if(eludium < 10 || lumenite < 10)
		{
			// Insufficient startup resources so force regen of the system contents.
			pHomeWorld = 0;
			TrashSubatom(primary->Id());					// Delete the failed attempt in preparation for next attempt.

			// Use noise to select a nu genSeed value for the next attempt.
			int randFunc = m_GenSeed % 12;	// The random noise function is based on my initial genSeed.
			do
			{
				double noise = AuNoise::IntegerNoise(randFunc, m_GenSeed);
#if defined(Q_OS_MACOS)
				m_GenSeed += (quint32)(qint64)(noise * 0xffffffff);
#else
				m_GenSeed += (quint32)(noise * 0xffffffff);
#endif
			}
			while(!m_GenSeed);
		}
	}
	while(!pHomeWorld);

	// Notify the world that a solar system was finalized.
	// Signals the addition of all the nu atoms so they get saved in the db.
	AddFinalPrimary(primary);
	SetLastPersonVisited();	// Prevent immediate decay of the nuly generated system contents.
	SetModified(NOTIFY_Database);

	//qDebug() << "DaSolarSystem::CreateHomeWorld" << Id() << Name() << "found homeworld" << pHomeWorld->Id() << pHomeWorld->Name();
	return pHomeWorld;
}

// Returns a pointer to a habitable planet within this solar system, if there is one. NULL if not.
DaWorldLL* DaSolarSystem::FindHabitableWorld(HABITABILITY hab) const
{
	// Query the stars for a habitable world.
	DaAtomList subs;
	ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
	{
		DaStar* star = dynamic_cast<DaStar*>(*it);
		if(!star)
			continue;
		//qDebug("DaSolarSystem::FindHabitableWorld - checking star %d %s",
				//pStar->Id().GetID(), (const char*)pStar->Name().toAscii());
		DaWorldLL* pHomeWorld = star->GetHabitableWorld(hab);
		if(pHomeWorld)
			return pHomeWorld;
	}
	return 0;
}

// Returns a pointer to the primary star in this system, if there is one. 0 is returned if no star is found.
DaStar* DaSolarSystem::FindPrimaryStar() const
{
	DaAtomList subs;
	ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
	{
		// Search through my atoms for the primary star. It will be my only star subatom.
		// Companion stars are subatoms of the primary star.
		DaStar* star = dynamic_cast<DaStar*>(*it);
		if(!star)
			continue;
		Q_ASSERT(star->IsPrimary());
		return star;
	}
	return 0;
}

DaStar* DaSolarSystem::FindPrimaryStarNotBlackHole() const
{
	// Locate the primary star.
	DaStar* primary = FindPrimaryStar();
	if(primary && primary->IsAnyBlackHole())
	{
		// Primary is a black hole.
		// Locate the first companion star.
		DaAtomList stars;
		primary->ListStars(stars);
		if(!stars.isEmpty())
		{
			// We expect to find companion stars around every black hole.
			primary = (DaStar*)stars.first();
			if(primary->StarNumber() > 0)
				primary = (DaStar*)stars.last();				// Must be a trinary and the "primary" is the last one in the list.
		}
	}
	return primary;
}

struct AuShadowCandidate
{
	AuId								m_Id;
	AuPoint								m_Center;
	double								m_Radius;
	double								m_Score;
};

static void CollectShadowCandidates(const DaAtom& atom, const AuMatrix4x4& model, AuShadowCandidate* candidates, int& count, int maxCount)
{
	DaAtomList subs;
	atom.ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
	{
		const DaWorld* world = dynamic_cast<const DaWorld*>(*it);
		if(!world && !dynamic_cast<const DaStar*>(*it))
			continue;
		if((*it)->IsInstanceUniverse())
			continue;
		AuMatrix4x4 subModel = model * (*it)->Transform();
		double radius = world ? world->GlobeRadius() : 0;
		const DaWorldGasGiant* giant = dynamic_cast<const DaWorldGasGiant*>(world);
		if(giant)
		{
			double seen = giant->SeaLevelRadius();
			if(subModel.Translation().Length() > seen)
				radius = seen;
		}
		if(radius > 0 && count < maxCount)
		{
			candidates[count].m_Id = (*it)->Id();
			candidates[count].m_Center = subModel.Translation();
			candidates[count].m_Radius = radius;
			candidates[count].m_Score = 0;
			count++;
		}
		CollectShadowCandidates(**it, subModel, candidates, count, maxCount);
	}
}

static void SetShadowBodies(const DaAtom& system, const AuMatrix4x4& model, const QList<AuGLSun>& suns, AuGLEffects& re)
{
	static AuId s_Picked[MAX_SHADOW_BODIES];
	static int s_PickedCount = 0;

	int maxCandidates = 64;
	AuShadowCandidate candidates[maxCandidates];
	int count = 0;
	CollectShadowCandidates(system, model, candidates, count, maxCandidates);

	for(int c=0; c<count; c++)
	{
		AuShadowCandidate& body = candidates[c];
		double dist = body.m_Center.Length();
		if(dist <= body.m_Radius)
		{
			body.m_Score = 1000;
			continue;
		}
		double angBody = asin(body.m_Radius/dist);
		body.m_Score = angBody;
		for(QList<AuGLSun>::const_iterator si = suns.cbegin(); si != suns.cend(); si++)
		{
			AuPoint sunLoc((*si).m_LocX, (*si).m_LocY, (*si).m_LocZ);
			double sunDist = sunLoc.Length();
			if(sunDist <= dist)
				continue;
			double cosBetween = (body.m_Center.x*sunLoc.x + body.m_Center.y*sunLoc.y + body.m_Center.z*sunLoc.z)/(dist*sunDist);
			double angBetween = acos(MAX(MIN(1., cosBetween), -1.));
			double angSun = (*si).m_DiskRadius/sunDist;
			if(angBetween < angBody + 3*angSun)
				body.m_Score = angBody*8 + 1;
		}
		for(int p=0; p<s_PickedCount; p++)
			if(s_Picked[p] == body.m_Id)
				body.m_Score *= 1.25;
	}

	float bodies[4*MAX_SHADOW_BODIES];
	int picked = 0;
	while(picked < MAX_SHADOW_BODIES)
	{
		int best = -1;
		for(int c=0; c<count; c++)
			if(candidates[c].m_Score > 0 && (best < 0 || candidates[c].m_Score > candidates[best].m_Score))
				best = c;
		if(best < 0)
			break;
		bodies[4*picked] = (float)candidates[best].m_Center.x;
		bodies[4*picked+1] = (float)candidates[best].m_Center.y;
		bodies[4*picked+2] = (float)candidates[best].m_Center.z;
		bodies[4*picked+3] = (float)candidates[best].m_Radius;
		s_Picked[picked] = candidates[best].m_Id;
		candidates[best].m_Score = 0;
		picked++;
	}
	s_PickedCount = picked;
	re.GLSL().SetShadowBodies(picked, bodies);
}

static void ExpSkyBodies(const DaAtom& system, const AuMatrix4x4& model, const QList<AuGLSun>& suns)
{
	const int maxCandidates = 64;
	AuShadowCandidate candidates[maxCandidates];
	int count = 0;
	CollectShadowCandidates(system, model, candidates, count, maxCandidates);
	quint32 eyeKey = AuExpAtmo::EyeWorld();
	bool eyeFound = false;
	AuPoint eyeCenter(0, 0, 0);
	float moons[20];
	double rank[4] = { 0, 0, 0, 0 };
	int moonCount = 0;
	for(int c=0; c<count; c++)
	{
		const AuShadowCandidate& body = candidates[c];
		if(!(body.m_Radius > 0))
			continue;
		if(eyeKey && body.m_Id.GetID() == eyeKey)
		{
			eyeFound = true;
			eyeCenter = body.m_Center;
			continue;
		}
		double dist = body.m_Center.Length();
		if(dist <= body.m_Radius*1.01)
			continue;
		double lum = 0;
		for(QList<AuGLSun>::const_iterator si = suns.cbegin(); si != suns.cend(); si++)
		{
			double sx = (*si).m_LocX - body.m_Center.x, sy = (*si).m_LocY - body.m_Center.y;
			double sz = (*si).m_LocZ - body.m_Center.z;
			double ds = sqrt(sx*sx + sy*sy + sz*sz);
			if(!(ds > 0))
				continue;
			double light = MIN(1./MAX((double)(*si).m_Attenuation*ds*ds, 1e-30), 1.2)
					*(.2126*(*si).m_ColorR + .7152*(*si).m_ColorG + .0722*(*si).m_ColorB);
			double cosPh = -(sx*body.m_Center.x + sy*body.m_Center.y + sz*body.m_Center.z)/(ds*dist);
			lum += light*.5*(1. + cosPh);
		}
		lum *= .3;
		double score = lum*asin(body.m_Radius/dist);
		if(!(score > 0))
			continue;
		int at = moonCount;
		while(at > 0 && rank[at - 1] < score)
			at--;
		if(at >= 4)
			continue;
		int last = moonCount < 4 ? moonCount : 3;
		for(int i=last; i>at; i--)
		{
			rank[i] = rank[i - 1];
			for(int k=0; k<5; k++)
				moons[i*5 + k] = moons[(i - 1)*5 + k];
		}
		rank[at] = score;
		moons[at*5] = (float)body.m_Center.x;
		moons[at*5 + 1] = (float)body.m_Center.y;
		moons[at*5 + 2] = (float)body.m_Center.z;
		moons[at*5 + 3] = (float)body.m_Radius;
		moons[at*5 + 4] = (float)lum;
		if(moonCount < 4)
			moonCount++;
	}
	AuExpAtmo::SetSkyBodies(eyeFound, eyeCenter, moonCount, moons);
}

static void ExpRingGround(const DaAtom& system, DaPerson* sceneAtom, const AuMatrix4x4& model, AuGLEffects& re)
{
	static AuTimedSetting s_RingLight("/Settings/ExpRingLight", 1);
	static AuTimedSetting s_ExpAir("/Settings/ExpAtmosphere", 2);
	const DaWorldRingSection* rs = dynamic_cast<const DaWorldRingSection*>(sceneAtom->FindParentPlanetInEnv());
	const DaAtom* a = 0;
	AuMatrix4x4 m;
	if(rs && s_RingLight.Value() >= 1 && s_ExpAir.Value() >= 1 && AuExpPost::FrameActive() && sceneAtom->IsInAtmosphere()
			&& !sceneAtom->IsEyeUnderWater())
	{
		m = rs->Transform();
		for(a = rs->Parent(); a && a != &system; a = a->Parent())
			m = a->Transform()*m;
	}
	if(!a)
	{
		AuExpAtmo::SetRingGround(re, 0, 0);
		return;
	}
	m = model*m;
	double ringR = rs->OrbitRadius();
	AuPoint eye = m.UnProject(re.EyeLocation());
	AuPoint up = m.ProjectVector(AuPoint(-eye.x, 0., ringR - eye.z));
	up.Unit();
	AuExpAtmWorld w;
	w.seaRadius = ringR;
	w.atmRadius = ringR + rs->AtmosphereRadius();
	w.densityByte = qRound(rs->MSLAtmosphereDensity()*100.f);
	w.atmType = (int)rs->AtmosphereType();
	w.giant = false;
	w.frigid = rs->OrbitZone() == OZONE_Frigid;
	w.inferno = rs->OrbitZone() == OZONE_Inferno;
	QColor air = rs->AtmosphereColor();
	w.air[0] = (float)air.redF();
	w.air[1] = (float)air.greenF();
	w.air[2] = (float)air.blueF();
	w.key = rs->Id().GetID();
	float u[3] = { (float)up.x, (float)up.y, (float)up.z };
	AuExpAtmo::SetRingGround(re, &w, u);
}

// Setup light sources for lighting calculations to render a given object.
void AuGLSLExpLight(AuGLEffects& re);

void DaSolarSystem::SetupLights(DaPerson* sceneAtom, const AuMatrix4x4& model, AuGLEffects& re)
{
	// Collect information about all light sources.
	QList<AuGLSun> suns;
	QList<AuGLLight> lights;
	GetRenderLightsRecursive(*sceneAtom, model, suns, lights);
	SetRenderLights(re, suns, lights, StarLight());	// Starlight is the basis for most ambient lighting.

	if((AuGLSLShader::Shadows() && AuGLSLShader::PerPixelLighting()) || AuGLSLShader::ExpGraphics())
		SetShadowBodies(*this, model, suns, re);
	if(AuGLSLShader::ExpGraphics())
		ExpSkyBodies(*this, model, suns);
	if(AuGLSLShader::ExpGraphics())
		ExpRingGround(*this, sceneAtom, model, re);
	if(AuGLSLShader::ExpGraphics())
		AuGLSLExpLight(re);
}

float DaSolarSystem::StarLight() const
{
	m_StarLightLock.lockForRead();
	if(m_StarLight < 0.f)
	{
		m_StarLightLock.unlock();

		// Get a count of the solar systems in this sector and neighboring sectors.
		int systems = 0;
		const DaSector* parsect = dynamic_cast<const DaSector*>(Parent());	// Parent is always a sector.
		if(parsect)
		{
			AuPoint fSectorLoc = parsect->Location();	// Location of this sector in the galaxy.
			const DaGalaxy *pg = dynamic_cast<const DaGalaxy*>(parsect->Parent());
			if(pg)
			{
				for (int ix=-10; ix<=10; ix+=10)
				{
					for (int iy=-10; iy<=10; iy+=10)
					{
						for (int iz=-10; iz<=10; iz+=10)
						{
							AuPoint frel(ix, iy, iz);
							AuPoint fn = fSectorLoc + frel;
							const DaSector *pn = pg->FindSectorAt(fn);
							if(pn)
								systems += pn->SolarSystemsInSector();
						}
					}
				}
			}
		}

		// We know the maximum possible systems per sector is 50 so the 3x3x3 sector box could contain...
		const float ssmax = 50 * 27;
		float ratio = (float)systems/ssmax;

		m_StarLightLock.lockForWrite();
		m_StarLight = ratio * (AuGLLight::MaxAmbientStarlight() - AuGLLight::AmbientDarkness()) + AuGLLight::AmbientDarkness();
		//qDebug("DaSolarSystem::StarLight - %g", m_StarLight);
	}
	float s = m_StarLight;
	m_StarLightLock.unlock();
	return s;
}

static int s_SunShadowDraws = 0;
static int s_SunShadowAsked[SSF_Count] = { 0, 0, 0, 0 };
static int s_SunShadowDrawn[SSF_Count] = { 0, 0, 0, 0 };

static bool SelectSunShadowFamily(AuGLSL& glsl, int family, int variant, const AuMatrix4x4& lightProjection, AuGLEffects& re)
{
	switch(variant)
	{
	case SSV_Main:
		switch(family)
		{
		case SSF_Structures:
			glsl.ScDepthAlphaShader().Select(lightProjection, re);
			return true;
		case SSF_Terrain:
			glsl.ScDepthShader().Select(lightProjection, re);
			return true;
		case SSF_Creatures:
			glsl.AnimalDepthShader().Select(lightProjection);
			return true;
		case SSF_Plants:
			glsl.FloraDepthShader().Select(lightProjection);
			return true;
		}
		return false;
	case SSV_Body:
		glsl.BodyDepthShader().Select(lightProjection);
		return true;
	case SSV_Model:
		glsl.ModelDepthShader().Select(lightProjection);
		return true;
	case SSV_Sc:
		glsl.ScDepthShader().Select(lightProjection, re);
		return true;
	case SSV_Low:
		glsl.GlobeDepthShader().Select(lightProjection);
		return true;
	}
	return false;
}

static void DeselectSunShadowFamily(AuGLSL& glsl, int family, int variant)
{
	switch(variant)
	{
	case SSV_Main:
		switch(family)
		{
		case SSF_Structures:
			glsl.ScDepthAlphaShader().Deselect();
			break;
		case SSF_Terrain:
			glsl.ScDepthShader().Deselect();
			break;
		case SSF_Creatures:
			glsl.AnimalDepthShader().Deselect();
			break;
		case SSF_Plants:
			glsl.FloraDepthShader().Deselect();
			break;
		}
		break;
	case SSV_Body:
		glsl.BodyDepthShader().Deselect();
		break;
	case SSV_Model:
		glsl.ModelDepthShader().Deselect();
		break;
	case SSV_Sc:
		glsl.ScDepthShader().Deselect();
		break;
	case SSV_Low:
		glsl.GlobeDepthShader().Deselect();
		break;
	}
}

static void ShadowCasterVariants(const DaAtomList& casters, unsigned int variants[SSF_Count])
{
	for(int family=0; family<SSF_Count; family++)
		variants[family] = 0;
	for(DaAtomList::const_iterator ci = casters.cbegin(); ci != casters.cend(); ci++)
	{
		unsigned int families = (*ci)->SunShadowFamilies();
		for(int family=0; family<SSF_Count; family++)
			if(families & (1u << family))
				variants[family] |= (*ci)->SunShadowVariants(family);
	}
}

static void DrawShadowCasters(AuGLSL& glsl, const AuMatrix4x4& lightProjection, DaAtomList& casters,
		const unsigned int variants[SSF_Count], AuAtomRenderInfo& ari, AuModelMatrixHash& rmod, const DaPerson* sceneAtom,
		AuSunShadowPass& sp, unsigned int families = ~0u)
{
	for(int family=0; family<SSF_Count; family++)
	{
		if(!(AuGLSLShader::ShadowCasters() & families & (1u << family)))
			continue;
		sp.m_Family = family;
		for(int variant=0; variant<SSV_Count; variant++)
		{
			if(!(variants[family] & (1u << variant)) || !SelectSunShadowFamily(glsl, family, variant, lightProjection, *ari.re))
				continue;
			sp.m_Variant = variant;
			for(DaAtomList::const_iterator ci = casters.cbegin(); ci != casters.cend(); ci++)
				if(((*ci)->SunShadowFamilies() & (1u << family)) && ((*ci)->SunShadowVariants(family) & (1u << variant)))
				{
					DaSc::CloakContentsSaved cloakSaved;
					bool cloakScoped = DaSc::CloakContentsBegin((*ci)->Parent(), rmod, lightProjection, cloakSaved);
					(*ci)->RenderSunShadowDepth(ari, rmod, sceneAtom, sp);
					if(cloakScoped)
						DaSc::CloakContentsEnd(cloakSaved);
				}
			DeselectSunShadowFamily(glsl, family, variant);
		}
	}
}

#define LIGHT_SHADOW_REFRESH_MS 250
#define LIGHT_SHADOW_CASTER_REACH 300.
#define LIGHT_SHADOW_MOVE_FT .01

struct AuLightShadowCache
{
	bool								m_Valid;
	AuId								m_Parent;
	int									m_Size;
	int									m_Lamps;
	bool								m_ForwardOnly;
	double								m_Far;
	AuPoint								m_Pos;
	double								m_Rot[9];
	quint64								m_Casters;
	quint64								m_FaceCasters[LIGHT_SHADOW_FACES];
	qint64								m_FaceMs[LIGHT_SHADOW_FACES];

	AuLightShadowCache() : m_Valid(false), m_Size(0), m_Lamps(0), m_ForwardOnly(false), m_Far(0), m_Casters(0)
	{
		for(int f=0; f<LIGHT_SHADOW_FACES; f++)
			m_FaceCasters[f] = 0;
	}
};

static AuLightShadowCache s_LightShadows[LIGHT_SHADOW_SLOTS];

static bool LightShadowCacheOn()
{
	static AuTimedSetting s_On("/Settings/ShadowCache", 1);
	return s_On.Value() != 0;
}

static qint64 LightShadowClockMs()
{
	static QElapsedTimer s_Clock;
	if(!s_Clock.isValid())
		s_Clock.start();
	return s_Clock.elapsed();
}

static void LightShadowCacheReset()
{
	for(int s=0; s<LIGHT_SHADOW_SLOTS; s++)
		s_LightShadows[s].m_Valid = false;
}

static void LightShadowParentAxes(const AuMatrix4x4& ref, double rot[9])
{
	AuPoint axes[3] = { ref.ProjectVector(1, 0, 0), ref.ProjectVector(0, 1, 0), ref.ProjectVector(0, 0, 1) };
	for(int i=0; i<3; i++)
		if(axes[i].IsZero())
			return;
	for(int i=0; i<3; i++)
	{
		axes[i].Unit();
		rot[3*i] = axes[i].x;
		rot[3*i + 1] = axes[i].y;
		rot[3*i + 2] = axes[i].z;
	}
}

static void LightShadowSideAxis(const AuPoint& dir, AuPoint& side, const AuMatrix4x4* ref)
{
	if(ref)
	{
		AuPoint dirRef = ref->UnProjectVector(dir);
		AuPoint sideRef;
		if(!dirRef.IsZero())
		{
			dirRef.Unit();
			if(dirRef.ArbitraryAxis(sideRef))
			{
				side = ref->ProjectVector(sideRef);
				side = side - dir*side.Dot(dir);
				if(!side.IsZero())
					return;
			}
		}
	}
	dir.ArbitraryAxis(side);
}

static void LightShadowRotInParent(const AuLightShadowSlot& slot, const AuMatrix4x4& ref, double rot[9])
{
	for(int i=0; i<3; i++)
	{
		AuPoint row = ref.UnProjectVector(AuPoint(slot.m_Rot[3*i], slot.m_Rot[3*i + 1], slot.m_Rot[3*i + 2]));
		if(!row.IsZero())
			row.Unit();
		rot[3*i] = row.x;
		rot[3*i + 1] = row.y;
		rot[3*i + 2] = row.z;
	}
}

static quint64 LightShadowMix(quint64 h)
{
	h ^= h >> 33;
	h *= 0xff51afd7ed558ccdULL;
	h ^= h >> 33;
	h *= 0xc4ceb9fe1a85ec53ULL;
	h ^= h >> 33;
	return h;
}

static quint64 LightShadowCasterKey(const AuLightShadowSlot& slot, const AuMatrix4x4& ref, AuModelMatrixHash& rmod,
		const DaAtomList& casters)
{
	const AuPoint lamp(slot.m_Pos[0], slot.m_Pos[1], slot.m_Pos[2]);
	double reach = slot.m_Far + LIGHT_SHADOW_CASTER_REACH;
	quint64 key = 0;
	quint64 count = 0;
	for(DaAtomList::const_iterator ci = casters.cbegin(); ci != casters.cend(); ci++)
	{
		const DaAtom* atom = *ci;
		if(!rmod.contains(atom->Id()))
			continue;
		const AuMatrix4x4& m = rmod.Matrix(atom->Id());
		bool world = dynamic_cast<const DaWorld*>(atom) != 0;
		if(!world && m.Translation().Distance(lamp) > reach)
			continue;
		AuPoint p = ref.UnProject(m.Translation());
		AuPoint ax = ref.UnProjectVector(m.ProjectVector(1, 0, 0));
		AuPoint az = ref.UnProjectVector(m.ProjectVector(0, 0, 1));
		const double q[9] = { p.x*20, p.y*20, p.z*20, ax.x*10000., ax.y*10000., ax.z*10000., az.x*10000., az.y*10000., az.z*10000. };
		quint64 h = LightShadowMix((quint64)atom->Id().GetID() + 1);
		for(int i=0; i<9; i++)
			h = LightShadowMix(h ^ (quint64)(qint64)floor(q[i] + .5));
		if(world)
			h = LightShadowMix(h ^ AuTerrainShadowSerial());
		key += h;
		count++;
	}
	return LightShadowMix(key ^ count);
}

static void LightShadowFaceKeys(const AuLightShadowSlot& slot, const AuMatrix4x4& ref, AuModelMatrixHash& rmod,
		const DaAtomList& casters, quint64 keys[LIGHT_SHADOW_FACES])
{
	const AuPoint lamp(slot.m_Pos[0], slot.m_Pos[1], slot.m_Pos[2]);
	double reach = slot.m_Far + LIGHT_SHADOW_CASTER_REACH;
	double creatureReach = 42.;
	AuSunShadowFit probeFit;
	AuSunShadowPass probe(probeFit);
	double plane[LIGHT_SHADOW_FACES][4][4];
	for(int f=0; f<LIGHT_SHADOW_FACES; f++)
	{
		double eyeToClip[16];
		AuLightShadowFaceMatrix(slot, f, eyeToClip);
		probe.SetFaceCull(eyeToClip);
		for(int p=0; p<4; p++)
			for(int c=0; c<4; c++)
				plane[f][p][c] = probe.m_FacePlane[p][c];
	}
	quint64 count[LIGHT_SHADOW_FACES];
	for(int f=0; f<LIGHT_SHADOW_FACES; f++)
		keys[f] = count[f] = 0;
	for(DaAtomList::const_iterator ci = casters.cbegin(); ci != casters.cend(); ci++)
	{
		const DaAtom* atom = *ci;
		if(!rmod.contains(atom->Id()))
			continue;
		const AuMatrix4x4& m = rmod.Matrix(atom->Id());
		bool world = dynamic_cast<const DaWorld*>(atom) != 0;
		AuPoint at = m.Translation();
		if(!world && at.Distance(lamp) > reach)
			continue;
		AuPoint p = ref.UnProject(at);
		AuPoint ax = ref.UnProjectVector(m.ProjectVector(1, 0, 0));
		AuPoint az = ref.UnProjectVector(m.ProjectVector(0, 0, 1));
		const double q[9] = { p.x*20, p.y*20, p.z*20, ax.x*10000., ax.y*10000., ax.z*10000., az.x*10000., az.y*10000., az.z*10000. };
		quint64 h = LightShadowMix((quint64)atom->Id().GetID() + 1);
		for(int i=0; i<9; i++)
			h = LightShadowMix(h ^ (quint64)(qint64)floor(q[i] + .5));
		if(world)
			h = LightShadowMix(h ^ AuTerrainShadowSerial());
		bool creature = !world && dynamic_cast<const DaCreature*>(atom) != 0;
		for(int f=0; f<LIGHT_SHADOW_FACES; f++)
		{
			bool in = true;
			for(int k=0; creature && in && k<4; k++)
				in = plane[f][k][0]*at.x + plane[f][k][1]*at.y + plane[f][k][2]*at.z + plane[f][k][3] >= -creatureReach - 1.;
			if(!in)
				continue;
			keys[f] += h;
			count[f]++;
		}
	}
	for(int f=0; f<LIGHT_SHADOW_FACES; f++)
		keys[f] = LightShadowMix(keys[f] ^ count[f]);
}

static bool LightShadowSlotKept(const AuLightShadowCache& c, const AuLightShadowSlot& slot, const AuMatrix4x4& ref,
		const AuId& parentId, int size, int lamps, quint64 casterKey)
{
	if(!c.m_Valid || c.m_Parent != parentId || c.m_Size != size || c.m_Lamps != lamps || c.m_ForwardOnly != slot.m_ForwardOnly ||
			fabs(c.m_Far - slot.m_Far) > .000001 || c.m_Casters != casterKey)
		return false;
	if(ref.UnProject(AuPoint(slot.m_Pos[0], slot.m_Pos[1], slot.m_Pos[2])).Distance(c.m_Pos) > LIGHT_SHADOW_MOVE_FT)
		return false;
	double rot[9];
	LightShadowRotInParent(slot, ref, rot);
	for(int i=0; i<9; i++)
		if(fabs(rot[i] - c.m_Rot[i]) > .00001)
			return false;
	return true;
}

static void LightShadowRemember(AuLightShadowCache& c, const AuLightShadowSlot& slot, const AuMatrix4x4& ref,
		const AuId& parentId, int size, int lamps, quint64 casterKey, qint64 nowMs)
{
	c.m_Valid = true;
	c.m_Parent = parentId;
	c.m_Size = size;
	c.m_Lamps = lamps;
	c.m_ForwardOnly = slot.m_ForwardOnly;
	c.m_Far = slot.m_Far;
	c.m_Pos = ref.UnProject(AuPoint(slot.m_Pos[0], slot.m_Pos[1], slot.m_Pos[2]));
	LightShadowRotInParent(slot, ref, c.m_Rot);
	c.m_Casters = casterKey;
	for(int f=0; f<LIGHT_SHADOW_FACES; f++)
		c.m_FaceMs[f] = nowMs;
}

static void LightShadowKeepSlots(AuLightShadowMaps& maps, const AuMatrix4x4& ref)
{
	int n = maps.m_Count;
	AuPoint pos[LIGHT_SHADOW_SLOTS];
	int from[LIGHT_SHADOW_SLOTS];
	bool taken[LIGHT_SHADOW_SLOTS];
	for(int i=0; i<LIGHT_SHADOW_SLOTS; i++)
	{
		from[i] = -1;
		taken[i] = false;
	}
	for(int i=0; i<n; i++)
		pos[i] = ref.UnProject(AuPoint(maps.m_Slot[i].m_Pos[0], maps.m_Slot[i].m_Pos[1], maps.m_Slot[i].m_Pos[2]));
	for(int s=0; s<n; s++)
	{
		const AuLightShadowCache& c = s_LightShadows[s];
		if(!c.m_Valid)
			continue;
		for(int i=0; i<n; i++)
			if(!taken[i] && pos[i].Distance(c.m_Pos) <= LIGHT_SHADOW_MOVE_FT && fabs(maps.m_Slot[i].m_Far - c.m_Far) <= .000001)
			{
				from[s] = i;
				taken[i] = true;
				break;
			}
	}
	int next = 0;
	for(int s=0; s<n; s++)
		if(from[s] < 0)
		{
			while(taken[next])
				next++;
			from[s] = next;
			taken[next] = true;
		}
	AuLightShadowSlot sorted[LIGHT_SHADOW_SLOTS];
	for(int s=0; s<n; s++)
		sorted[s] = maps.m_Slot[from[s]];
	for(int s=0; s<n; s++)
		maps.m_Slot[s] = sorted[s];
}

static void RenderLightShadowMaps(const DaPerson* sceneAtom, AuModelMatrixHash& rmod, DaAtomList& casters, AuAtomRenderInfo& ari)
{
	AuGLSL& glsl = ari.re->GLSL();
	int want = MIN(AuGLSLShader::ShadowLights(), LIGHT_SHADOW_SLOTS);
	if(want < 1 || casters.empty())
	{
		LightShadowCacheReset();
		glsl.ClearLightShadowMaps();
		return;
	}

	const DaAtom* lampParent = sceneAtom->Parent();
	bool haveLampRef = LightShadowCacheOn() && lampParent && rmod.contains(lampParent->Id());
	AuMatrix4x4 lampRef;
	if(haveLampRef)
		lampRef = rmod.Matrix(lampParent->Id());
	AuId lampParentId = lampParent ? lampParent->Id() : AuId();

	AuLightShadowMaps maps;
	maps.m_Count = 0;
	maps.m_Size = MIN(AuGLSLShader::ShadowMapSize(), 1024);
	double scores[LIGHT_SHADOW_SLOTS];
	int lights = (int)ari.re->MaxLights();
	for(int l=0; l<lights; l++)
	{
		const AuGLLight& light = ari.re->Light(l);
		if(!light.m_bEnabled || light.m_Role == AuGLLight::Effect || !(light.m_kL > 0 || light.m_kQ > 0))
			continue;
		double range = AuLightShadowRange(light.m_kL, light.m_kQ);
		if(!(range > 2*LIGHT_SHADOW_NEAR))
			continue;
		double dist = light.m_Position.Length();
		if(dist > range + AuGLSLShader::ShadowMapRadiusFeet())
			continue;
		double score = range/(dist + 10);
		if(light.m_Role == AuGLLight::ScenePerson)
			score *= 4;

		int at = maps.m_Count < want ? maps.m_Count : want - 1;
		if(maps.m_Count >= want && score <= scores[at])
			continue;
		while(at > 0 && score > scores[at - 1])
		{
			scores[at] = scores[at - 1];
			maps.m_Slot[at] = maps.m_Slot[at - 1];
			at--;
		}
		scores[at] = score;
		AuLightShadowSlot& slot = maps.m_Slot[at];
		slot.m_Light = l;
		slot.m_Near = LIGHT_SHADOW_NEAR;
		slot.m_Far = range;
		slot.m_Pos[0] = light.m_Position.x;
		slot.m_Pos[1] = light.m_Position.y;
		slot.m_Pos[2] = light.m_Position.z;
		for(int i=0; i<9; i++)
			slot.m_Rot[i] = (i % 4) ? 0 : 1;
		if(haveLampRef)
			LightShadowParentAxes(lampRef, slot.m_Rot);
		slot.m_ForwardOnly = false;
		AuPoint dir = light.m_Direction;
		if(light.m_cosOuter > -1 && !dir.IsZero())
		{
			dir.Unit();
			AuPoint side;
			LightShadowSideAxis(dir, side, haveLampRef ? &lampRef : 0);
			side.Unit();
			AuPoint third = dir.Cross(side);
			third.Unit();
			slot.m_Rot[0] = side.x;		slot.m_Rot[1] = side.y;		slot.m_Rot[2] = side.z;
			slot.m_Rot[3] = third.x;	slot.m_Rot[4] = third.y;	slot.m_Rot[5] = third.z;
			slot.m_Rot[6] = dir.x;		slot.m_Rot[7] = dir.y;		slot.m_Rot[8] = dir.z;
			slot.m_ForwardOnly = light.m_cosOuter >= .7072f;
		}
		if(maps.m_Count < want)
			maps.m_Count++;
	}
	if(maps.m_Count < 1)
	{
		LightShadowCacheReset();
		glsl.ClearLightShadowMaps();
		return;
	}

	bool keepSlot[LIGHT_SHADOW_SLOTS];
	quint64 casterKey[LIGHT_SHADOW_SLOTS];
	bool keepFace[LIGHT_SHADOW_SLOTS][LIGHT_SHADOW_FACES];
	quint64 faceKey[LIGHT_SHADOW_SLOTS][LIGHT_SHADOW_FACES];
	for(int s=0; s<LIGHT_SHADOW_SLOTS; s++)
	{
		keepSlot[s] = false;
		casterKey[s] = 0;
		for(int f=0; f<LIGHT_SHADOW_FACES; f++)
		{
			keepFace[s][f] = false;
			faceKey[s][f] = 0;
		}
	}
	int refreshSlot = -1;
	int refreshFace = -1;
	qint64 nowMs = LightShadowClockMs();
	if(haveLampRef)
	{
		LightShadowKeepSlots(maps, lampRef);
		qint64 oldest = LIGHT_SHADOW_REFRESH_MS;
		for(int s=0; s<maps.m_Count; s++)
		{
			const AuLightShadowSlot& slot = maps.m_Slot[s];
			casterKey[s] = LightShadowCasterKey(slot, lampRef, rmod, casters);
			LightShadowFaceKeys(slot, lampRef, rmod, casters, faceKey[s]);
			keepSlot[s] = LightShadowSlotKept(s_LightShadows[s], slot, lampRef, lampParentId, maps.m_Size, want,
					s_LightShadows[s].m_Casters);
			for(int f=0; f<LIGHT_SHADOW_FACES; f++)
				keepFace[s][f] = keepSlot[s] && s_LightShadows[s].m_FaceCasters[f] == faceKey[s][f];
			if(!keepSlot[s])
				continue;
			for(int face=0; face<LIGHT_SHADOW_FACES; face++)
				if(keepFace[s][face] && (!slot.m_ForwardOnly || face == 4) && nowMs - s_LightShadows[s].m_FaceMs[face] >= oldest)
				{
					oldest = nowMs - s_LightShadows[s].m_FaceMs[face];
					refreshSlot = s;
					refreshFace = face;
				}
		}
	}
	else
		LightShadowCacheReset();

	if(!glsl.BeginLightShadowMaps(maps.m_Size, want))
	{
		LightShadowCacheReset();
		glsl.ClearLightShadowMaps();
		return;
	}
	unsigned int variants[SSF_Count];
	ShadowCasterVariants(casters, variants);
	for(int s=0; s<maps.m_Count; s++)
	{
		const AuLightShadowSlot& slot = maps.m_Slot[s];

		AuSunShadowFit fit;
		for(int i=0; i<16; i++)
			fit.m_EyeToClip[i] = fit.m_EyeToTex[i] = 0;
		for(int i=0; i<3; i++)
		{
			fit.m_Center[i] = slot.m_Pos[i];
			fit.m_AxisX[i] = i == 0 ? 1 : 0;
			fit.m_AxisY[i] = i == 1 ? 1 : 0;
			fit.m_Dir[i] = i == 2 ? 1 : 0;
		}
		fit.m_Radius = slot.m_Far;
		fit.m_CasterReach = slot.m_Far;
		fit.m_TexelWorld = 0;
		fit.m_TexelUV = 0;
		fit.m_DepthBias = 0;
		AuSunShadowPass sp(fit);
		sp.m_Cascade = 1000;
		for(int family=0; family<SSF_Count; family++)
			sp.m_Limit[family] = AuGLSLShader::ShadowCasterLimitFeet(family);

		for(int face=0; face<LIGHT_SHADOW_FACES; face++)
		{
			if(slot.m_ForwardOnly && face != 4)
				continue;
			if(keepFace[s][face] && !(s == refreshSlot && face == refreshFace))
				continue;
			if(haveLampRef)
			{
				s_LightShadows[s].m_FaceMs[face] = nowMs;
				s_LightShadows[s].m_FaceCasters[face] = faceKey[s][face];
			}
			AuLightShadowFaceMatrix(slot, face, fit.m_EyeToClip);
			sp.SetFaceCull(fit.m_EyeToClip);
			glsl.LightShadowMapLayer(LIGHT_SHADOW_FACES*s + face);
			AuMatrix4x4 lightProjection(fit.m_EyeToClip);
			DrawShadowCasters(glsl, lightProjection, casters, variants, ari, rmod, sceneAtom, sp);
		}
		if(haveLampRef && !keepSlot[s])
		{
			LightShadowRemember(s_LightShadows[s], slot, lampRef, lampParentId, maps.m_Size, want, casterKey[s], nowMs);
			for(int f=0; f<LIGHT_SHADOW_FACES; f++)
				s_LightShadows[s].m_FaceCasters[f] = faceKey[s][f];
		}
		else if(haveLampRef)
			s_LightShadows[s].m_Casters = casterKey[s];
	}
	glsl.EndLightShadowMaps(maps);
}

struct AuShadowLayerCache
{
	bool								m_Valid;
	quint64								m_Frame;
	int									m_Age;
	AuId								m_Parent;
	int									m_Size;
	int									m_Layers;
	double								m_Radius;
	AuPoint								m_Center;
	AuPoint								m_Dir;
	AuPoint								m_AxisX;
	AuPoint								m_AxisY;

	AuShadowLayerCache() : m_Valid(false), m_Frame(0), m_Age(0), m_Size(0), m_Layers(0), m_Radius(0)
	{
	}
};

static AuShadowLayerCache s_ShadowLayers[SUN_SHADOW_CASCADES*SUN_SHADOW_SUNS];

struct AuTerrainLayerCache
{
	bool								m_Valid;
	quint64								m_Serial;
	AuId								m_World;
	int									m_Size;
	int									m_Layers;
	double								m_Radius;
	AuPoint								m_Center;
	AuPoint								m_Dir;
	int									m_Stale;

	AuTerrainLayerCache() : m_Valid(false), m_Serial(0), m_Size(0), m_Layers(0), m_Radius(0), m_Stale(0)
	{
	}
};

static AuTerrainLayerCache s_TerrainLayers[SUN_SHADOW_CASCADES*SUN_SHADOW_SUNS];
static int s_TerrainKept = 0;
static int s_TerrainRedrawn = 0;
static quint64 s_ShadowFrame = 0;

#define SUN_SHADOW_SPREAD_DRIFT 4.
#define SUN_SHADOW_SPREAD_DIR_COS .99996
#define SUN_SHADOW_TERRAIN_STALE_FRAMES 8
#define SUN_SHADOW_COVER_MIN_SIN .1

static int s_SunShadowFrames = 0;
static int s_SunShadowLayersSum = 0;
static int s_SunShadowLayersMax = 0;
static int s_SunShadowTerrainMax = 0;
static int s_SunShadowTerrainStale = 0;
static int s_SunShadowWaited = 0;
static int s_SunShadowCovered = 0;
static qint64 s_SunShadowCpuNs = 0;
static qint64 s_SunShadowCpuMaxNs = 0;
static int s_SunShadowFrameLayers = 0;
static int s_SunShadowFrameTerrain = 0;

struct AuShadowFrameClock
{
	QElapsedTimer						m_Timer;

	AuShadowFrameClock()
	{
		m_Timer.start();
		s_SunShadowFrameLayers = 0;
		s_SunShadowFrameTerrain = 0;
	}

	~AuShadowFrameClock()
	{
		qint64 ns = m_Timer.nsecsElapsed();
		s_SunShadowFrames++;
		s_SunShadowLayersSum += s_SunShadowFrameLayers;
		s_SunShadowLayersMax = MAX(s_SunShadowFrameLayers, s_SunShadowLayersMax);
		s_SunShadowTerrainMax = MAX(s_SunShadowFrameTerrain, s_SunShadowTerrainMax);
		s_SunShadowCpuNs += ns;
		s_SunShadowCpuMaxNs = MAX(ns, s_SunShadowCpuMaxNs);
	}
};

static bool TerrainCopyFits(const AuTerrainLayerCache& terrain, const AuSunShadowFit& fit, const AuMatrix4x4& worldMatrix,
		const AuId& world, int mapLayers, AuPoint& centerWorld, AuPoint& dirWorld)
{
	centerWorld = worldMatrix.UnProject(AuPoint(fit.m_Center[0], fit.m_Center[1], fit.m_Center[2]));
	dirWorld = worldMatrix.UnProjectVector(AuPoint(fit.m_Dir[0], fit.m_Dir[1], fit.m_Dir[2]));
	dirWorld.Unit();
	return terrain.m_Valid && terrain.m_World == world && terrain.m_Size == AuGLSLShader::ShadowMapSize() &&
			terrain.m_Layers == mapLayers && terrain.m_Radius == fit.m_Radius &&
			centerWorld.Distance(terrain.m_Center) < fit.m_TexelWorld*.25 && dirWorld.Dot(terrain.m_Dir) > 1. - .000001;
}

#define SUN_SHADOW_DIR_STEP_DEG .05
#define SUN_SHADOW_DIR_JUMP_STEPS 4.
#define SUN_SHADOW_ANCHOR_FEET 2048.
#define SUN_SHADOW_STAGGER_LIMIT 3

static int SunShadowMaxAge(int k)
{
	static QElapsedTimer s_Clock;
	static quint64 s_Frame = ~(quint64)0;
	static qint64 s_LastNs = 0;
	static double s_FrameMs = 1000./60.;
	int base = k == 1 ? 2 : 5;
	if(s_Frame != s_ShadowFrame)
	{
		s_Frame = s_ShadowFrame;
		if(!s_Clock.isValid())
			s_Clock.start();
		qint64 now = s_Clock.nsecsElapsed();
		if(s_LastNs)
			s_FrameMs = s_FrameMs*.9 + MAX(MIN(100., (now - s_LastNs)/1000000.), 1.)*.1;
		s_LastNs = now;
	}
	return MAX((int)floor(base*(1000./60.)/s_FrameMs + .5), base);
}

struct AuShadowSunHold
{
	bool								m_Valid;
	AuId								m_Parent;
	int									m_Sun;
	AuPoint								m_Dir;

	AuShadowSunHold() : m_Valid(false), m_Sun(-1)
	{
	}
};

static AuShadowSunHold s_SunHold[SUN_SHADOW_SUNS][SUN_SHADOW_CASCADES];
static quint64 s_SunHoldStepFrame = 0;

static AuPoint ShadowSnapAnchor(const AuMatrix4x4& ref)
{
	AuPoint eye = ref.UnProject(AuVolClouds::LightEye());
	double g = SUN_SHADOW_ANCHOR_FEET;
	return AuPoint(floor(eye.x/g + .5)*g, floor(eye.y/g + .5)*g, floor(eye.z/g + .5)*g);
}

static bool ShadowCascadesHeld(int s, int sunIndex, const AuId& parentId, const AuMatrix4x4& ref, bool haveUp, const AuPoint& up,
		const double sunLoc[3], const double refOrigin[3], const double refAxisA[3], const double refAxisB[3],
		AuSunShadowCascades& cascades)
{
	cascades.m_Count = 0;
	AuPoint toSun(sunLoc[0], sunLoc[1], sunLoc[2]);
	double dist = toSun.Length();
	if(!(dist > 0))
		return false;
	toSun /= dist;
	AuPoint toSunRef = ref.UnProjectVector(toSun);
	if(toSunRef.IsZero())
		return false;
	toSunRef.Unit();
	double step = SUN_SHADOW_DIR_STEP_DEG*3.14159265358979/180.;
	if(haveUp)
		step *= MAX(MIN(1., up.Dot(toSun)/.25), .25);
	double stepCos = cos(step);
	double jumpCos = cos(step*SUN_SHADOW_DIR_JUMP_STEPS);
	int stepAt = -1;
	double worst = 2;
	for(int k=0; k<SUN_SHADOW_CASCADES; k++)
	{
		AuShadowSunHold& hold = s_SunHold[s][k];
		double c = hold.m_Dir.Dot(toSunRef);
		if(!hold.m_Valid || hold.m_Parent != parentId || hold.m_Sun != sunIndex || c < jumpCos)
		{
			hold.m_Valid = true;
			hold.m_Parent = parentId;
			hold.m_Sun = sunIndex;
			hold.m_Dir = toSunRef;
		}
		else if(c < stepCos && c < worst)
		{
			worst = c;
			stepAt = k;
		}
	}
	if(stepAt >= 0 && s_SunHoldStepFrame != s_ShadowFrame)
	{
		s_SunHold[s][stepAt].m_Dir = toSunRef;
		s_SunHoldStepFrame = s_ShadowFrame;
	}

	double farRadius = AuGLSLShader::ShadowMapRadiusFeet();
	for(int k=0; k<SUN_SHADOW_CASCADES; k++)
	{
		AuPoint held = ref.ProjectVector(s_SunHold[s][k].m_Dir);
		if(held.IsZero())
			return false;
		held.Unit();
		const double dir[3] = { held.x, held.y, held.z };
		double radius = farRadius;
		for(int j=k; j<SUN_SHADOW_CASCADES-1; j++)
			radius /= SUN_SHADOW_CASCADE_RATIO;
		if(!AuSunShadowFitCompute(dir, refOrigin, refAxisA, refAxisB, radius, AuGLSLShader::ShadowMapSize(),
				AuGLSLShader::ShadowMapBias(), cascades.m_Fit[k]))
			return false;
		cascades.m_Fit[k].m_CasterReach = SUN_SHADOW_MAP_CASTER_REACH*farRadius;
	}
	cascades.m_Count = SUN_SHADOW_CASCADES;
	return true;
}

static void ShadowFitCenterAt(AuSunShadowFit& fit, const AuPoint& at)
{
	double x[3], y[3], z[3];
	for(int i=0; i<3; i++)
	{
		x[i] = fit.m_AxisX[i];
		y[i] = fit.m_AxisY[i];
		z[i] = fit.m_Dir[i];
	}
	double t = fit.m_TexelWorld;
	double cx0 = fit.m_Center[0]*x[0] + fit.m_Center[1]*x[1] + fit.m_Center[2]*x[2];
	double cy0 = fit.m_Center[0]*y[0] + fit.m_Center[1]*y[1] + fit.m_Center[2]*y[2];
	double ax = at.x*x[0] + at.y*x[1] + at.z*x[2];
	double ay = at.x*y[0] + at.y*y[1] + at.z*y[2];
	double az = at.x*z[0] + at.y*z[1] + at.z*z[2];
	double cx = cx0 + floor((ax - cx0)/t + .5)*t;
	double cy = cy0 + floor((ay - cy0)/t + .5)*t;
	double c[3];
	for(int i=0; i<3; i++)
		c[i] = cx*x[i] + cy*y[i] + az*z[i];
	AuSunShadowFitFromFrame(x, y, z, c, fit.m_Radius, AuGLSLShader::ShadowMapSize(), AuGLSLShader::ShadowMapBias(),
			fit.m_CasterReach, fit);
}

struct AuLightEyeScope
{
	inline ~AuLightEyeScope()
	{
		AuVolClouds::SetLightEye(AuPoint(0, 0, 0), false);
	}
};

static void RenderSunShadowMap(const DaPerson* sceneAtom, const AuMatrix4x4& tmodel, AuModelMatrixHash& rmod,
		DaAtomList& casters, AuAtomRenderInfo& ari)
{
	AuShadowFrameClock frameClock;
	static QElapsedTimer s_CacheClock;
	static qint64 s_CacheReadMs = -10000;
	static int s_CacheOn = 1;
	if(!s_CacheClock.isValid())
		s_CacheClock.start();
	if(s_CacheClock.elapsed() - s_CacheReadMs >= 1000)
	{
		s_CacheReadMs = s_CacheClock.elapsed();
		s_CacheOn = g_Au.Settings().readNumEntry("/Settings/ShadowCache", 1);
	}
	s_ShadowFrame++;
	s_SunShadowDraws = 0;
	for(int f=0; f<SSF_Count; f++)
		s_SunShadowAsked[f] = s_SunShadowDrawn[f] = 0;
	if(casters.empty())
		return;

	if(!ari.IsViewTopDown() && !sceneAtom->IsInAtmosphere())
	{
		const DaSc* craft = dynamic_cast<const DaSc*>(sceneAtom->Parent());
		if(craft && !craft->HasSunlitRooms())
		{
			float ambientR, ambientG, ambientB, fogDensity, fogR, fogG, fogB;
			bool sunsBlocked = false;
			sceneAtom->SceneRenderParameters(sceneAtom, ambientR, ambientG, ambientB, fogDensity, fogR, fogG, fogB, false, sunsBlocked);
			if(sunsBlocked)
				return;
		}
	}

	bool haveUp = false;
	AuPoint up;
	if(SceneInAir(sceneAtom, rmod))
	{
		const DaWorld* world = sceneAtom->FindParentPlanetInEnv();
		if(world && !dynamic_cast<const DaWorldRingSection*>(world) && rmod.contains(world->Id()))
		{
			AuPoint center = rmod.Matrix(world->Id()).Translation();
			up = AuPoint(-center.x, -center.y, -center.z);
			if(!up.IsZero())
			{
				up.Unit();
				haveUp = true;
			}
		}
	}

	int order[MAX_SUNS];
	double lightOf[MAX_SUNS];
	int ranked = 0;
	for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
	{
		const AuGLSun& sun = ari.re->Sun(sunIndex);
		if(!sun.m_Enabled || !(sun.m_Attenuation > 0))
			continue;
		double dist2 = (double)sun.m_LocX*sun.m_LocX + (double)sun.m_LocY*sun.m_LocY + (double)sun.m_LocZ*sun.m_LocZ;
		if(!(dist2 > 0))
			continue;
		if(haveUp)
		{
			AuPoint toSun(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
			toSun.Unit();
			if(up.x*toSun.x + up.y*toSun.y + up.z*toSun.z < -.2)
				continue;
		}
		double light = MAX(MAX(sun.m_ColorB, sun.m_ColorG), sun.m_ColorR)/(sun.m_Attenuation*dist2);
		int at = ranked;
		while(at > 0 && light > lightOf[at-1])
		{
			order[at] = order[at-1];
			lightOf[at] = lightOf[at-1];
			at--;
		}
		order[at] = sunIndex;
		lightOf[at] = light;
		ranked++;
	}
	if(ranked == 0)
		return;

	int suns = 1;
	if(AuGLSLShader::ShadowSecondSun() && ranked > 1 && lightOf[1] >= lightOf[0]*.05)
	{
		const AuGLSun& sun0 = ari.re->Sun(order[0]);
		const AuGLSun& sun1 = ari.re->Sun(order[1]);
		AuPoint dir0(sun0.m_LocX, sun0.m_LocY, sun0.m_LocZ);
		AuPoint dir1(sun1.m_LocX, sun1.m_LocY, sun1.m_LocZ);
		dir0.Unit();
		dir1.Unit();
		if(dir0.x*dir1.x + dir0.y*dir1.y + dir0.z*dir1.z < .995)
			suns = 2;
	}

	const DaAtom* par = sceneAtom->Parent();
	const AuMatrix4x4& ref = (par && rmod.contains(par->Id())) ? rmod.Matrix(par->Id()) : tmodel;
	AuPoint o = ref.Project(ShadowSnapAnchor(ref));
	AuPoint a = ref.ProjectVector(0,0,1);
	AuPoint b = ref.ProjectVector(1,0,0);
	a.Unit();
	b.Unit();
	double refOrigin[3] = { o.x, o.y, o.z };
	double refAxisA[3] = { a.x, a.y, a.z };
	double refAxisB[3] = { b.x, b.y, b.z };

	AuSunShadowCascades cascades[SUN_SHADOW_SUNS];
	for(int s=0; s<SUN_SHADOW_SUNS; s++)
		cascades[s].m_Count = 0;
	for(int s=0; s<suns; s++)
	{
		const AuGLSun& sun = ari.re->Sun(order[s]);
		double sunLoc[3] = { sun.m_LocX, sun.m_LocY, sun.m_LocZ };
		if(!ShadowCascadesHeld(s, order[s], par ? par->Id() : AuId(), ref, haveUp, up, sunLoc, refOrigin, refAxisA, refAxisB,
				cascades[s]))
		{
			cascades[s].m_Count = 0;
			if(s == 0)
				return;
			suns = 1;
		}
	}

	if(AuVolClouds::LightEyeOn())
		for(int s=0; s<suns; s++)
			for(int k=0; k<cascades[s].m_Count; k++)
				ShadowFitCenterAt(cascades[s].m_Fit[k], AuVolClouds::LightEye());

	AuGLSL& glsl = ari.re->GLSL();
	if(!glsl.BeginSunShadowMap(AuGLSLShader::ShadowMapSize(), AuGLSLShader::ShadowSecondSun() ? SUN_SHADOW_SUNS : 1))
		return;
	quint64 drawsBefore = AuRenderCounters::ThreadDraws();
	AuSunShadowPass sp(cascades[0].m_Fit[0]);
	sp.m_Origin[0] = AuVolClouds::LightEye().x;
	sp.m_Origin[1] = AuVolClouds::LightEye().y;
	sp.m_Origin[2] = AuVolClouds::LightEye().z;
	for(int family=0; family<SSF_Count; family++)
		sp.m_Limit[family] = AuGLSLShader::ShadowCasterLimitFeet(family);
	unsigned int variants[SSF_Count];
	ShadowCasterVariants(casters, variants);
	AuId parentId = par ? par->Id() : AuId();
	int mapLayers = SUN_SHADOW_CASCADES*(AuGLSLShader::ShadowSecondSun() ? SUN_SHADOW_SUNS : 1);
	const DaWorld* terrainWorld = sceneAtom->FindParentPlanetInEnv();
	if(terrainWorld && !rmod.contains(terrainWorld->Id()))
		terrainWorld = 0;
	bool terrainShadows = (AuGLSLShader::ShadowCasters() & (1u << SSF_Terrain)) != 0;

	bool stagger = s_CacheOn;
	bool spread = stagger;
	sp.m_Frame = s_ShadowFrame;
	sp.m_FarCasters = 1;
	int ageRefresh = -1;
	if(stagger && !spread)
	{
		bool forcedFar = false;
		double mostDue = 0;
		for(int at=0; at<SUN_SHADOW_CASCADES*suns; at++)
		{
			const AuSunShadowCascades& atOf = cascades[at/SUN_SHADOW_CASCADES];
			int atK = at % SUN_SHADOW_CASCADES;
			if(atK == 0 || atK >= atOf.m_Count)
				continue;
			const AuSunShadowFit& atFit = atOf.m_Fit[atK];
			const AuShadowLayerCache& atCache = s_ShadowLayers[at];
			int atMaxAge = SunShadowMaxAge(atK);
			AuPoint atCenter = ref.UnProject(AuPoint(atFit.m_Center[0], atFit.m_Center[1], atFit.m_Center[2]));
			AuPoint atDir = ref.UnProjectVector(AuPoint(atFit.m_Dir[0], atFit.m_Dir[1], atFit.m_Dir[2]));
			atDir.Unit();
			bool same = atCache.m_Valid && atCache.m_Frame + 1 == s_ShadowFrame && atCache.m_Parent == parentId &&
					atCache.m_Size == AuGLSLShader::ShadowMapSize() && atCache.m_Layers == mapLayers &&
					atCache.m_Radius == atFit.m_Radius && atCenter.Distance(atCache.m_Center) < atFit.m_TexelWorld*.25 &&
					atDir.Dot(atCache.m_Dir) > 1. - .000001;
			if(!same || atCache.m_Age >= SUN_SHADOW_STAGGER_LIMIT*atMaxAge)
				forcedFar = true;
			else if(atCache.m_Age >= atMaxAge && (atCache.m_Age + 1.)/(atMaxAge + 1.) > mostDue)
			{
				mostDue = (atCache.m_Age + 1.)/(atMaxAge + 1.);
				ageRefresh = at;
			}
		}
		if(forcedFar)
			ageRefresh = -1;
	}

	bool s5Keep[SUN_SHADOW_CASCADES*SUN_SHADOW_SUNS];
	bool s5Moved[SUN_SHADOW_CASCADES*SUN_SHADOW_SUNS];
	for(int at=0; at<SUN_SHADOW_CASCADES*SUN_SHADOW_SUNS; at++)
		s5Keep[at] = s5Moved[at] = false;
	if(spread)
	{
		bool forcedFar = false;
		int pick = -1;
		double best = 0;
		for(int at=0; at<SUN_SHADOW_CASCADES*suns; at++)
		{
			const AuSunShadowCascades& atOf = cascades[at/SUN_SHADOW_CASCADES];
			int atK = at % SUN_SHADOW_CASCADES;
			if(atK == 0 || atK >= atOf.m_Count)
				continue;
			const AuSunShadowFit& atFit = atOf.m_Fit[atK];
			const AuShadowLayerCache& atCache = s_ShadowLayers[at];
			int atMaxAge = SunShadowMaxAge(atK);
			AuPoint atCenter = ref.UnProject(AuPoint(atFit.m_Center[0], atFit.m_Center[1], atFit.m_Center[2]));
			AuPoint atDir = ref.UnProjectVector(AuPoint(atFit.m_Dir[0], atFit.m_Dir[1], atFit.m_Dir[2]));
			atDir.Unit();
			double drift = atCenter.Distance(atCache.m_Center);
			double turn = atDir.Dot(atCache.m_Dir);
			bool usable = atCache.m_Valid && atCache.m_Frame + 1 == s_ShadowFrame && atCache.m_Parent == parentId &&
					atCache.m_Size == AuGLSLShader::ShadowMapSize() && atCache.m_Layers == mapLayers &&
					atCache.m_Radius == atFit.m_Radius && atCache.m_Age < SUN_SHADOW_STAGGER_LIMIT*atMaxAge &&
					drift < SUN_SHADOW_SPREAD_DRIFT*atFit.m_TexelWorld && turn > SUN_SHADOW_SPREAD_DIR_COS;
			if(!usable)
			{
				forcedFar = true;
				continue;
			}
			bool same = drift < atFit.m_TexelWorld*.25 && turn > 1. - .000001;
			s5Keep[at] = true;
			s5Moved[at] = !same;
			double due = !same ? 1000. + 100.*(SUN_SHADOW_CASCADES - atK) + atCache.m_Age :
					(atCache.m_Age >= atMaxAge ? (atCache.m_Age + 1.)/(atMaxAge + 1.) : 0.);
			if(due > best)
			{
				best = due;
				pick = at;
			}
		}
		if(pick >= 0 && !forcedFar)
			s5Keep[pick] = s5Moved[pick] = false;
	}
	int terrainPick = -1;
	if(spread && terrainWorld && terrainShadows)
	{
		const AuMatrix4x4& worldMatrix = rmod.Matrix(terrainWorld->Id());
		bool forcedTerrain = false;
		int longest = -1;
		for(int at=0; at<SUN_SHADOW_CASCADES*suns; at++)
		{
			int atK = at % SUN_SHADOW_CASCADES;
			if(atK >= cascades[at/SUN_SHADOW_CASCADES].m_Count || (atK > 0 && s5Keep[at]))
				continue;
			const AuTerrainLayerCache& atTerrain = s_TerrainLayers[at];
			AuPoint atCenterWorld, atDirWorld;
			if(!TerrainCopyFits(atTerrain, cascades[at/SUN_SHADOW_CASCADES].m_Fit[atK], worldMatrix, terrainWorld->Id(), mapLayers,
					atCenterWorld, atDirWorld))
				forcedTerrain = true;
			else if(atTerrain.m_Serial != AuTerrainShadowSerial() && atTerrain.m_Stale > longest)
			{
				longest = atTerrain.m_Stale;
				terrainPick = at;
			}
		}
		if(forcedTerrain)
			terrainPick = -1;
	}

	for(int layer=0; layer<SUN_SHADOW_CASCADES*suns; layer++)
	{
		const AuSunShadowCascades& of = cascades[layer/SUN_SHADOW_CASCADES];
		int k = layer % SUN_SHADOW_CASCADES;
		if(k >= of.m_Count)
			continue;
		const AuSunShadowFit& fit = of.m_Fit[k];
		AuShadowLayerCache& cache = s_ShadowLayers[layer];
		AuPoint centerRef = ref.UnProject(AuPoint(fit.m_Center[0], fit.m_Center[1], fit.m_Center[2]));
		AuPoint dirRef = ref.UnProjectVector(AuPoint(fit.m_Dir[0], fit.m_Dir[1], fit.m_Dir[2]));
		dirRef.Unit();
		int maxAge = k == 0 ? 0 : SunShadowMaxAge(k);
		bool waits = stagger && k > 0 && layer != ageRefresh && cache.m_Age < SUN_SHADOW_STAGGER_LIMIT*maxAge;
		if(spread && k > 0)
		{
			if(s5Keep[layer])
			{
				if(s5Moved[layer])
				{
					AuPoint x = ref.ProjectVector(cache.m_AxisX);
					AuPoint y = ref.ProjectVector(cache.m_AxisY);
					AuPoint z = ref.ProjectVector(cache.m_Dir);
					AuPoint c = ref.Project(cache.m_Center);
					x.Unit();
					y.Unit();
					z.Unit();
					const double xa[3] = { x.x, x.y, x.z };
					const double ya[3] = { y.x, y.y, y.z };
					const double za[3] = { z.x, z.y, z.z };
					const double ca[3] = { c.x, c.y, c.z };
					AuSunShadowFitFromFrame(xa, ya, za, ca, fit.m_Radius, AuGLSLShader::ShadowMapSize(), AuGLSLShader::ShadowMapBias(),
							fit.m_CasterReach, cascades[layer/SUN_SHADOW_CASCADES].m_Fit[k]);
					s_SunShadowWaited++;
				}
				cache.m_Frame = s_ShadowFrame;
				cache.m_Age++;
				continue;
			}
		}
		else if(s_CacheOn && maxAge > 0 && cache.m_Valid && cache.m_Frame + 1 == s_ShadowFrame && (cache.m_Age < maxAge || waits) &&
				cache.m_Parent == parentId && cache.m_Size == AuGLSLShader::ShadowMapSize() && cache.m_Layers == mapLayers &&
				cache.m_Radius == fit.m_Radius && centerRef.Distance(cache.m_Center) < fit.m_TexelWorld*.25 &&
				dirRef.Dot(cache.m_Dir) > 1. - .000001)
		{
			cache.m_Frame = s_ShadowFrame;
			cache.m_Age++;
			continue;
		}
		sp.m_Fit = &fit;
		sp.m_Cascade = layer;
		s_SunShadowFrameLayers++;
		sp.m_Inner = 0;
		if(sp.m_FarCasters > 0 && k > 0 && haveUp)
		{
			double sinE = up.x*fit.m_Dir[0] + up.y*fit.m_Dir[1] + up.z*fit.m_Dir[2];
			if(sinE > SUN_SHADOW_COVER_MIN_SIN)
			{
				const AuSunShadowFit& inner = of.m_Fit[k - 1];
				double lag = spread ? SUN_SHADOW_SPREAD_DRIFT : .25;
				double cos2E = MAX(1. - sinE*sinE, 0.);
				sp.m_Inner = &inner;
				sp.m_InnerWide = 1. + 2.*sqrt(cos2E);
				sp.m_InnerDrop = MAX(4.*cos2E/sinE, 1.);
				sp.m_InnerMargin = (lag + 1.)*fit.m_TexelWorld + ((k > 1 ? lag : 0.) + 3.5)*inner.m_TexelWorld;
			}
		}
		AuMatrix4x4 lightProjection(fit.m_EyeToClip);
		AuTerrainLayerCache& terrain = s_TerrainLayers[layer];
		bool split = false;
		if(s_CacheOn && terrainWorld && terrainShadows)
		{
			const AuMatrix4x4& worldMatrix = rmod.Matrix(terrainWorld->Id());
			AuPoint centerWorld, dirWorld;
			bool fits = TerrainCopyFits(terrain, fit, worldMatrix, terrainWorld->Id(), mapLayers, centerWorld, dirWorld);
			bool kept = fits && terrain.m_Serial == AuTerrainShadowSerial();
			bool reused = spread && fits && !kept && layer != terrainPick
					&& terrain.m_Stale < SUN_SHADOW_TERRAIN_STALE_FRAMES;
			if(kept || reused)
			{
				split = true;
				if(kept)
					s_TerrainKept++;
				else
				{
					terrain.m_Stale++;
					s_SunShadowTerrainStale++;
				}
			}
			else if(glsl.SunTerrainMapLayer(layer))
			{
				s_TerrainRedrawn++;
				s_SunShadowFrameTerrain++;
				DrawShadowCasters(glsl, lightProjection, casters, variants, ari, rmod, sceneAtom, sp, 1u << SSF_Terrain);
				terrain.m_Valid = true;
				terrain.m_Serial = AuTerrainShadowSerial();
				terrain.m_World = terrainWorld->Id();
				terrain.m_Size = AuGLSLShader::ShadowMapSize();
				terrain.m_Layers = mapLayers;
				terrain.m_Radius = fit.m_Radius;
				terrain.m_Center = centerWorld;
				terrain.m_Dir = dirWorld;
				terrain.m_Stale = 0;
				split = true;
			}
		}
		if(split)
		{
			glsl.SunShadowMapLayerFromTerrain(layer);
			DrawShadowCasters(glsl, lightProjection, casters, variants, ari, rmod, sceneAtom, sp, ~(1u << SSF_Terrain));
		}
		else
		{
			terrain.m_Valid = false;
			glsl.SunShadowMapLayer(layer);
			DrawShadowCasters(glsl, lightProjection, casters, variants, ari, rmod, sceneAtom, sp);
		}
		cache.m_Valid = true;
		cache.m_Frame = s_ShadowFrame;
		cache.m_Age = 0;
		cache.m_Parent = parentId;
		cache.m_Size = AuGLSLShader::ShadowMapSize();
		cache.m_Layers = mapLayers;
		cache.m_Radius = fit.m_Radius;
		cache.m_Center = centerRef;
		cache.m_Dir = dirRef;
		cache.m_AxisX = ref.UnProjectVector(AuPoint(fit.m_AxisX[0], fit.m_AxisX[1], fit.m_AxisX[2]));
		cache.m_AxisY = ref.UnProjectVector(AuPoint(fit.m_AxisY[0], fit.m_AxisY[1], fit.m_AxisY[2]));
	}
	s_SunShadowCovered += sp.m_Covered;
	glsl.EndSunShadowMap(cascades[0], cascades[1]);

	s_SunShadowDraws = (int)(AuRenderCounters::ThreadDraws() - drawsBefore);
	for(int f=0; f<SSF_Count; f++)
	{
		s_SunShadowAsked[f] = sp.m_Asked[f];
		s_SunShadowDrawn[f] = sp.m_Drawn[f];
	}
}

static void ReportRenderCounters()
{
	static QElapsedTimer timer;
	static quint64 lastDrawCalls = 0;
	static quint64 lastVertices = 0;
	static quint64 lastAllDraws = 0;
	static quint64 lastAllVertices = 0;
	static int frames = 0;
	AuRenderCounters::FrameBoundary();
	if(!timer.isValid())
	{
		timer.start();
		lastDrawCalls = AuRenderCounters::ThreadDraws();
		lastVertices = AuRenderCounters::ThreadVertices();
		lastAllDraws = AuRenderCounters::AllDraws();
		lastAllVertices = AuRenderCounters::AllVertices();
		AuRenderCounters::TakeProgramReport(1);
		AuRenderCounters::TakeWorstFrameReport();
		AuPerfTimers::TakeGpuReport();
		return;
	}
	frames++;
	if(timer.elapsed() < 1000)
		return;
	quint64 threadDraws = AuRenderCounters::ThreadDraws() - lastDrawCalls;
	quint64 threadVertices = AuRenderCounters::ThreadVertices() - lastVertices;
	quint64 draws = threadDraws/frames;
	quint64 triangles = threadVertices/3/frames;
	QString logFile = g_Au.CacheApp() + "/soh.txt";
	g_Au.Log(logFile, QString("DaSolarSystem::ReportRenderCounters %1 fps %2 draws %3 tris, sun shadows %4 draws, "
			"structures %5/%6 terrain %7/%8 creatures %9/%10 plants %11/%12, %13 maps %14 %15 m")
			.arg(frames*1000./timer.elapsed(), 0, 'f', 1).arg(draws).arg(triangles).arg(s_SunShadowDraws)
			.arg(s_SunShadowDrawn[SSF_Structures]).arg(s_SunShadowAsked[SSF_Structures])
			.arg(s_SunShadowDrawn[SSF_Terrain]).arg(s_SunShadowAsked[SSF_Terrain])
			.arg(s_SunShadowDrawn[SSF_Creatures]).arg(s_SunShadowAsked[SSF_Creatures])
			.arg(s_SunShadowDrawn[SSF_Plants]).arg(s_SunShadowAsked[SSF_Plants]).arg(SUN_SHADOW_CASCADES)
			.arg(AuGLSLShader::ShadowMaps() ? AuGLSLShader::ShadowMapSize() : 0)
			.arg(AuGLSLShader::ShadowMapRadiusFeet()/FeetPerMeter(), 0, 'f', 0));
	g_Au.Log(logFile, QString("DaSolarSystem::ReportRenderCounters shaders %1").arg(AuRenderCounters::TakeProgramReport(frames)));
	qint64 otherDraws = MAX((qint64)(AuRenderCounters::AllDraws() - lastAllDraws - threadDraws), (qint64)0);
	qint64 otherVertices = MAX((qint64)(AuRenderCounters::AllVertices() - lastAllVertices - threadVertices), (qint64)0);
	g_Au.Log(logFile, QString("DaSolarSystem::ReportRenderCounters worst %1, other threads %2 draws %3k tris")
			.arg(AuRenderCounters::TakeWorstFrameReport()).arg(otherDraws).arg((otherVertices/3 + 500)/1000));
	g_Au.Log(logFile, QString("DaSolarSystem::ReportRenderCounters gpu ms %1").arg(AuPerfTimers::TakeGpuReport()));
	static quint64 s_LastTerrainSerial = 0;
	g_Au.Log(logFile, QString("DaSolarSystem::ReportRenderCounters terrain shadows %1 kept %2 redrawn %3 changes")
			.arg(s_TerrainKept).arg(s_TerrainRedrawn).arg(AuTerrainShadowSerial() - s_LastTerrainSerial));
	s_TerrainKept = 0;
	s_TerrainRedrawn = 0;
	s_LastTerrainSerial = AuTerrainShadowSerial();
	g_Au.Log(logFile, QString("DaSolarSystem::ReportRenderCounters sun shadows %1 layers (most %2), terrain %3 (stale %4), "
			"deferred %5, covered %6, cpu %7 ms (most %8)")
			.arg(s_SunShadowLayersSum/(double)MAX(s_SunShadowFrames, 1), 0, 'f', 2).arg(s_SunShadowLayersMax).arg(s_SunShadowTerrainMax)
			.arg(s_SunShadowTerrainStale).arg(s_SunShadowWaited).arg(s_SunShadowCovered/MAX(s_SunShadowFrames, 1))
			.arg(s_SunShadowCpuNs/1000000./MAX(s_SunShadowFrames, 1), 0, 'f', 2).arg(s_SunShadowCpuMaxNs/1000000., 0, 'f', 2));
	s_SunShadowFrames = 0;
	s_SunShadowLayersSum = 0;
	s_SunShadowLayersMax = 0;
	s_SunShadowTerrainMax = 0;
	s_SunShadowTerrainStale = 0;
	s_SunShadowWaited = 0;
	s_SunShadowCovered = 0;
	s_SunShadowCpuNs = 0;
	s_SunShadowCpuMaxNs = 0;
	g_Au.Log(logFile, QString("DaSolarSystem::ReportRenderCounters far %1/%2 occluded, %3 culled")
			.arg(s_FarOccFrames).arg(s_FarFrames).arg(s_FarCulled/(double)MAX(s_FarFrames, 1), 0, 'f', 1));
	g_Au.Log(logFile, QString("DaSolarSystem::ReportRenderCounters viewer %1/%2 out of air (%3 inside), %4 under water, "
			"%5 under ground").arg(s_EnvAirOff).arg(s_FarFrames).arg(s_EnvAirOffInside).arg(s_EnvUnderWater)
			.arg(s_EnvUnderGround));
	s_EnvAirOff = 0;
	s_EnvAirOffInside = 0;
	s_EnvUnderWater = 0;
	s_EnvUnderGround = 0;
	s_FarFrames = 0;
	s_FarOccFrames = 0;
	s_FarCulled = 0;
	timer.restart();
	lastDrawCalls = AuRenderCounters::ThreadDraws();
	lastVertices = AuRenderCounters::ThreadVertices();
	lastAllDraws = AuRenderCounters::AllDraws();
	lastAllVertices = AuRenderCounters::AllVertices();
	frames = 0;
}

// Renders an entire scene from the perspective of this object.
// View transformation has already been set up.
void AuGLSLLandData(AuOpenGLFunctions& GLf, const float* block);

static void SendLandLook(const DaPerson* sceneAtom, AuModelMatrixHash& rmod, AuGLEffects& re)
{
	static quint32 s_World = 0;
	static float s_Wet = 0.f;
	static QElapsedTimer s_Timer;
	float block[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
	const DaWorld* world = sceneAtom->FindParentPlanetInEnv();
	const DaWorldLL* ground = dynamic_cast<const DaWorldLL*>(world);
	if(ground && ground->HasAtmosphere() && rmod.contains(ground->Id()) && !sceneAtom->IsEyeUnderWater())
	{
		const AuMatrix4x4& model = rmod.Matrix(ground->Id());
		bool ring = dynamic_cast<const DaWorldRingSection*>(ground) != 0;
		quint32 id = ring ? ground->ParentId().GetID() : ground->Id().GetID();
		float rh = 0.f, oat = 0.f, bar = 0.f, intensity = 0.f;
		ground->WeatherAt(sceneAtom->GlobeLL(), (float)sceneAtom->AltitudeMSL(), rh, oat, bar);
		QPointF wind = ground->WindAt(sceneAtom->GlobeLL());
		const AuWxProfile wx = ground->WxProfile();
		int condition = wx.Condition(rh, oat, (float)sqrt(wind.x()*wind.x() + wind.y()*wind.y()), intensity);
		float seconds = s_Timer.isValid() ? (float)s_Timer.nsecsElapsed()/1000000000.f : 0.f;
		s_Timer.start();
		s_Wet *= expf(-seconds/780.f);
		if(id != s_World || oat <= 0.f)
			s_Wet = 0.f;
		s_World = id;
		if(oat > 0.f && (condition == AuWxProfile::WXC_Rain || condition == AuWxProfile::WXC_Storm))
		{
			float now = MIN(1.f, .4f + intensity);
			s_Wet = MAX(now, s_Wet);
		}
		AuVolCloudWorld w;
		w.ring = ring;
		if(ring)
			w.ringR = (float)ground->OrbitRadius();
		re.VolClouds()->FillLights(w, model, ground->Id().GetID(), 0., 0.f);
		AuPoint eye = model.UnProject(re.EyeLocation());
		AuPoint up = eye;
		if(ring)
			up = AuPoint(-eye.x, 0., w.ringR - eye.z);
		up.Unit();
		AuPoint toSun(w.ambientSun[0] - eye.x, w.ambientSun[1] - eye.y, w.ambientSun[2] - eye.z);
		toSun.Unit();
		float cosZ = (float)(up.x*toSun.x + up.y*toSun.y + up.z*toSun.z);
		float low = 1.f - MAX(MIN(1.f, cosZ/.35f), 0.f);
		low *= cosZ > -.1f ? 1.f : 0.f;
		QColor air = ground->AtmosphereColor();
		double peak = MAX(MAX(air.blueF(), air.greenF()), air.redF());
		const float n[3] = { (float)(air.redF()/peak), (float)(air.greenF()/peak), (float)(air.blueF()/peak) };
		float l = n[0]*.3f + n[1]*.59f + n[2]*.11f;
		const float warm[3] = { 1.f, .78f, .58f };
		float illum = MAX(MIN(1.f, sceneAtom->Illumination()), 0.f);
		block[0] = 1.f;
		block[1] = s_Wet;
		block[2] = .3f*sqrtf(illum) + w.airLift*.05f;
		const DaWorldGlobe* seaWorld = dynamic_cast<const DaWorldGlobe*>(ground);
		const DaWorldGasGiant* giant = dynamic_cast<const DaWorldGasGiant*>(ground);
		bool beach = ground->Hydrographics() && ground->OrbitZone() != OZONE_Inferno && AuVolClouds::WaterMode() > 0;
		if(seaWorld)
			block[3] = (beach ? 1.f : -1.f)*(float)seaWorld->SeaLevelRadius();
		else if(giant)
			block[3] = (beach ? 1.f : -1.f)*(float)giant->SeaLevelRadius();
		else if(ring)
			block[3] = (beach ? 1.f : -1.f)*w.ringR;
		for(int c=0; c<3; c++)
			block[4 + c] = n[c]/l*(1.f - low) + warm[c]*low;
		block[7] = .12f;
		block[8] = (float)eye.x;
		block[9] = (float)eye.y;
		block[10] = (float)eye.z;
		block[11] = ring ? 0.f : MAX(seaWorld && ground->OrbitZone() >= OZONE_Habitable ? AuVolClouds::LandPeak() : 0.f, 1.f);
	}
	AuGLSLLandData(re, block);
}

static void CollectVolBodies(const DaAtom& atom, const AuMatrix4x4& model, AuVolClouds& vol)
{
	DaAtomList subs;
	atom.ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
	{
		const DaWorld* world = dynamic_cast<const DaWorld*>(*it);
		if(!world && !dynamic_cast<const DaStar*>(*it))
			continue;
		if((*it)->IsInstanceUniverse())
			continue;
		const AuMatrix4x4 subModel = model * (*it)->Transform();
		if(world && !dynamic_cast<const DaWorldRingSection*>(world) && !dynamic_cast<const DaWorldRing*>(world))
		{
			double radius = world->GlobeRadius();
			const DaWorldGasGiant* giant = dynamic_cast<const DaWorldGasGiant*>(world);
			if(giant)
				radius = giant->SeaLevelRadius();
			if(radius > 0)
				vol.AddBody(subModel.Translation(), radius, world->Id().GetID());
		}
		CollectVolBodies(**it, subModel, vol);
	}
}

bool DaSolarSystem::FarHidden(const AuPoint& viewLoc, double radius)
{
	if(s_FarOccRadius <= 0)
		return false;
	double d = s_FarOccCenter.Length();
	double p = viewLoc.Length();
	if(d <= s_FarOccRadius || p <= 0 || p - radius <= d)
		return false;
	double occCone = asin(MIN(1., s_FarOccRadius/d));
	double objCone = asin(MIN(1., radius/p));
	double apart = acos(MAX(MIN(1., s_FarOccCenter.Dot(viewLoc)/(d*p)), -1.));
	if(apart + objCone >= occCone - .0001)
		return false;
	s_FarCulled++;
	return true;
}

static void FarViewBegin(DaPerson* sceneAtom, const AuMatrix4x4& farProjection, AuModelMatrixHash& rmod, AuAtomRenderInfo& ari)
{
	s_FarOccRadius = 0;
	s_FarFrames++;
	if(!sceneAtom->IsInAtmosphere())
	{
		s_EnvAirOff++;
		if(SceneGeoInAir(sceneAtom, rmod))
			s_EnvAirOffInside++;
	}
	if(sceneAtom->IsEyeUnderWater())
		s_EnvUnderWater++;
	if(sceneAtom->IsUnderGround())
		s_EnvUnderGround++;
	if(!SceneInAir(sceneAtom, rmod) || sceneAtom->IsEyeUnderWater() || sceneAtom->IsUnderGround() || ari.IsViewTopDown() ||
			(g_Au.m_DebugSwitches & 0x00001000))
		return;
	const DaWorldGlobe* home = dynamic_cast<const DaWorldGlobe*>(sceneAtom->FindParentPlanetInEnv());
	if(!home)
		return;
	double radius = home->FarOccluderRadius();
	AuPoint center = rmod.ViewLoc(home->Id());
	double d = center.Length();
	if(radius <= 0 || d <= radius*1.0001 || sqrt(d*d - radius*radius) > rmod.FarDistance())
		return;
	s_FarOccCenter = center;
	s_FarOccRadius = radius;

	QOpenGLContext* context = QOpenGLContext::currentContext();
	if(!s_FarOccVAO)
	{
		int slices = 48;
		int stacks = 24;
		AuPointArray verts;
		for(int st=0; st<stacks; st++)
		{
			double lat0 = -PI/2 + PI*st/stacks;
			double lat1 = -PI/2 + PI*(st + 1)/stacks;
			for(int sl=0; sl<slices; sl++)
			{
				double lon0 = 2*PI*sl/slices;
				double lon1 = 2*PI*(sl + 1)/slices;
				const AuPoint a(cos(lat0)*cos(lon0), cos(lat0)*sin(lon0), sin(lat0));
				const AuPoint b(cos(lat0)*cos(lon1), cos(lat0)*sin(lon1), sin(lat0));
				const AuPoint c(cos(lat1)*cos(lon1), cos(lat1)*sin(lon1), sin(lat1));
				const AuPoint e(cos(lat1)*cos(lon0), cos(lat1)*sin(lon0), sin(lat1));
				verts.append(a);
				verts.append(b);
				verts.append(c);
				verts.append(a);
				verts.append(c);
				verts.append(e);
			}
		}
		s_FarOccVAO = new AuGLVAO();
		s_FarOccVAO->CreateForLines(*ari.re, verts, false, GL_STATIC_DRAW);
		s_FarOccContext = context;
	}
	if(context != s_FarOccContext || !s_FarOccVAO->VAO())
		return;

	AuMatrix4x4 occModel(rmod.Matrix(home->Id()));
	occModel.Scale(radius, radius, radius);
	AuGLEffects& re = *ari.re;
	GLboolean colorMask[4] = { GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE };
	GLboolean depthMask = GL_TRUE;
	re.glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
	re.glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
	const GLboolean depthTest = re.glIsEnabled(GL_DEPTH_TEST);
	const GLboolean cullFace = re.glIsEnabled(GL_CULL_FACE);
	const GLboolean depthClamp = re.glIsEnabled(GL_DEPTH_CLAMP);
	re.glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
	re.glDepthMask(GL_TRUE);
	re.glEnable(GL_DEPTH_TEST);
	re.glDisable(GL_CULL_FACE);
	re.glEnable(GL_DEPTH_CLAMP);
	re.GLSL().LineShader().Select();
	re.GLSL().LineShader().SetProjectionModelView(farProjection * occModel);
	s_FarOccVAO->SelectGL();
	s_FarOccVAO->DrawGL(GL_TRIANGLES);
	s_FarOccVAO->DeselectGL();
	re.GLSL().LineShader().Deselect();
	if(!depthClamp)
		re.glDisable(GL_DEPTH_CLAMP);
	if(cullFace)
		re.glEnable(GL_CULL_FACE);
	if(!depthTest)
		re.glDisable(GL_DEPTH_TEST);
	re.glDepthMask(depthMask);
	re.glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
	s_FarOccFrames++;
}

void DaSolarSystem::NewModesBegin(AuAtomRenderInfo& ari)
{
	if(AuRenderCounters::s_On)
		ReportRenderCounters();

	ari.re->SetVolCloudView(g_Au.CloudMode() == 1 && g_Au.DrawClouds() > 0);
	if(!ari.re->VolCloudView())
	{
		DaWorldRingSection::VolRingRelease(*ari.re);
		if(AuVolClouds::WaterMode() <= 0 && AuVolClouds::GiantMode() != 1 && AuVolClouds::AtmMode() != 1 &&
				AuVolClouds::BeltMode() != 1 && AuVolClouds::NebulaMode() != 1 && AuVolClouds::WormholeMode() != 1)
			ari.re->ReleaseVolClouds();
	}
}

void DaSolarSystem::NewModesEye(const DaAtom& root, const AuMatrix4x4& model, const AuMatrix4x4& tmodel, AuAtomRenderInfo& ari, DaPerson* sceneAtom)
{
	AuVolClouds::SetLightEye(model.Project(sceneAtom->CameraOffset()), !ari.IsViewFirstPerson() && !sceneAtom->RemoteCameraId());
	if(ari.re->VolCloudView())
	{
		ari.re->VolClouds()->ClearBodies();
		CollectVolBodies(root, tmodel, *ari.re->VolClouds());
	}
}

void DaSolarSystem::NewModesShadowBodies(const DaAtom& root, const AuMatrix4x4& tmodel, AuGLEffects& re)
{
	if(!AuGLSLShader::Shadows() || !AuGLSLShader::PerPixelLighting())
		return;
	QList<AuGLSun> suns;
	for(int i=0; i<MAX_SUNS; i++)
		if(re.Sun(i).m_Enabled)
			suns.append(re.Sun(i));
	SetShadowBodies(root, tmodel, suns, re);
}

void DaSolarSystem::NewModesCollect(DaAtom& root, const AuMatrix4x4& tmodel, AuModelMatrixHash& rmod, AuAtomRenderInfo& ari, DaPerson* sceneAtom)
{
	DaAtomList sunShadowCasters;
	bool sunShadowMap = AuGLSLShader::ShadowMaps();
	if(sunShadowMap)
		rmod.SetSunShadowCasters(&sunShadowCasters);
	root.CollectModelMatrices(tmodel, rmod);
	rmod.SetSunShadowCasters(0);
	if(ari.re->VolCloudView())
		SendLandLook(sceneAtom, rmod, *ari.re);

	if(sunShadowMap)
	{
		AuCpuPhaseScope cpuShadow(AuPerfTimers::CP_Shadow);
		{
			AuGpuPassScope gpuSun(AuPerfTimers::GP_SunShadow);
			RenderSunShadowMap(sceneAtom, tmodel, rmod, sunShadowCasters, ari);
		}
		AuGpuPassScope gpuLights(AuPerfTimers::GP_LightShadow);
		RenderLightShadowMaps(sceneAtom, rmod, sunShadowCasters, ari);
	}
}

void DaSolarSystem::NewModesFarBegin(DaPerson* sceneAtom, const AuMatrix4x4& farProjection, AuModelMatrixHash& rmod, AuAtomRenderInfo& ari)
{
	FarViewBegin(sceneAtom, farProjection, rmod, ari);
}

void DaSolarSystem::NewModesFarEnd()
{
	s_FarOccRadius = 0;
}

void DaSolarSystem::NewModesEnd(AuAtomRenderInfo& ari)
{
	if(ari.re->VolCloudView())
	{
		const float nothing[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
		AuGLSLLandData(*ari.re, nothing);
	}
	ari.re->SetVolCloudView(false);
	AuVolClouds::SetLightEye(AuPoint(0, 0, 0), false);
}

void DaSolarSystem::RenderEnvironment(const AuMatrix4x4& projection, const AuMatrix4x4& farProjection, const AuMatrix4x4& model,
		AuAtomRenderInfo& ari, DaPerson* sceneAtom)
{
	NewModesBegin(ari);

	// Set up lighting for the scene.
	// Must include inverse camera projection so world location of lights is proper
	// with respect to the camera. This is where vertices will end up projected in
	// the shader.
	AuMatrix4x4 tmodel = model * sceneAtom->EnvTransform().Inverse();
	SetupLights(sceneAtom, tmodel, *ari.re);

	AuLightEyeScope lightEyeScope;
	NewModesEye(*this, model, tmodel, ari, sceneAtom);
	AuShroudFog::SetFrame(AuShroudClient::LevelAt(sceneAtom), AuShroudClient::FogFadeAt(sceneAtom));

	// Render the solar system's environment first.
	if(!sceneAtom->IsEyeUnderWater())
	{
		DaAtom* env = FindEnvironmentAtom();
		if(env && s_SystemEnv)
		{
			AuGpuPassScope gpuFar(AuPerfTimers::GP_Backdrop);
			env->RenderEnvironment(projection, farProjection, model, ari, sceneAtom);
			if(AuGLSLShader::ExpGraphics())
				ari.re->ExpPost()->DimSky();
			AuShroudFog::DrawSky(*ari.re);
			ari.re->glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
		}
	}

	AuModelMatrixHash rmod;
	DaVessel::CloakResetEnemyLookSeen();
	NewModesCollect(*this, tmodel, rmod, ari, sceneAtom);

	DaAtomList shadSc;
	DaAtomList shadScFog;
	DaAtomList shadScGlobe;
	DaAtomList shadScGlobeFog;
	DaAtomList shadScRingworld;
	DaAtomList shadScRingworldFog;

	// Render atoms in this solar system.
	// The renderLast map accumulates info about atoms that must be rendered in a final pass, usually due to blending effects.
	// The map is keyed by z-depth so the resulting contents are z-sorted, farthest to nearest.
	DaAtomList subs;
	ListSubatoms(subs);
	if(s_SystemFarAtoms)
	{
		AuGpuPassScope gpuFar(AuPerfTimers::GP_Far);
		FarViewBegin(sceneAtom, farProjection, rmod, ari);
		// Render distant objects.
		// Far atoms are drawn with a different near clip distance, so they don't have Z collisions. Then we clear the Z buffer.
		AuRenderLastMap renderFarLast;
		for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
			(*it)->RenderEnvironmentObject(farProjection, ari, rmod, sceneAtom, renderFarLast, PASS_Far, shadSc, shadScFog,
					shadScGlobe, shadScGlobeFog, shadScRingworld, shadScRingworldFog);

		RenderSc(farProjection, ari, rmod, sceneAtom, shadSc, shadScFog, shadScGlobe, shadScGlobeFog, shadScRingworld,
				shadScRingworldFog, PASS_Far);

		// RenderLast worlds.
		// Render worlds that must be drawn last. The render last map is sorted by z-depth so the farthest items render first.
		if(s_SystemFarLast)
		{
			for(AuRenderLastMap::iterator flri = renderFarLast.begin(); flri != renderFarLast.end(); flri++)
				if(dynamic_cast<DaWorldRing*>((*flri).second))
					(*flri).second->RenderLast(farProjection, ari, rmod, sceneAtom, shadSc, shadScFog, shadScGlobe, shadScGlobeFog,
							shadScRingworld, shadScRingworldFog);

			RenderSc(farProjection, ari, rmod, sceneAtom, shadSc, shadScFog, shadScGlobe, shadScGlobeFog, shadScRingworld,
					shadScRingworldFog, PASS_FarBlend);
		}

		// Render warp tunnel effect or nebula cloud around scene atom before RenderLast objects.
		// Find scene-atom's top-most spaceship.
		if(s_SystemWarp)
		{
			AuGpuPassScope gpuNebula(AuPerfTimers::GP_Nebula);
			DaVessel* ship = sceneAtom->Parent()->FindParentVesselInEnv();
			while(ship && ship->Parent()->FindParentVesselInEnv())
				ship = ship->Parent()->FindParentVesselInEnv();
			if(ship)
				ship->RenderWarpOrNebula(farProjection, rmod.Matrix(ship->Id()), ari);
			else
			{
				DaVehicle* vehicle = dynamic_cast<DaVehicle*>(sceneAtom->Parent());
				if(vehicle)
					vehicle->RenderWarpOrNebula(farProjection, rmod.Matrix(vehicle->Id()), ari);
				else
					sceneAtom->RenderWarpOrNebula(farProjection, model, ari);
			}
		}

		// Render non-worlds that must be drawn last. The render last map is sorted by z-depth so the farthest items render first.
		if(s_SystemFarLast)
		{
			for(AuRenderLastMap::iterator flri = renderFarLast.begin(); flri != renderFarLast.end(); flri++)
				if(!dynamic_cast<DaWorldRing*>((*flri).second))
					(*flri).second->RenderLast(farProjection, ari, rmod, sceneAtom, shadSc, shadScFog, shadScGlobe, shadScGlobeFog,
							shadScRingworld, shadScRingworldFog);

			RenderSc(farProjection, ari, rmod, sceneAtom, shadSc, shadScFog, shadScGlobe, shadScGlobeFog, shadScRingworld,
					shadScRingworldFog, PASS_FarBlend);
		}

		AuVolClouds::SetWormholeViewerInside(sceneAtom->IsInsideSpacecraft());
		// Don't render wormholes unless the person is outside the atmosphere range of a planet.
		if(!sceneAtom->IsInAtmosphere())
			RenderWormholes(farProjection, tmodel, PASS_Far, *ari.re, ari.Models(), rmod);

		// Clear the depth buffer for the remainder of the scene rendering. The depth buffer is not compatible with the rendering
		// of near objects using a different near clip distance. The contents of the scene so far simple fall into the backdrop.
		s_FarOccRadius = 0;
		ari.re->glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
	}

	AuRenderLastMap renderLast;
	if(s_SystemAtoms)
	{
		for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
			(*it)->RenderEnvironmentObject(projection, ari, rmod, sceneAtom, renderLast, PASS_Near, shadSc, shadScFog, shadScGlobe,
					shadScGlobeFog, shadScRingworld, shadScRingworldFog);

		RenderSc(projection, ari, rmod, sceneAtom, shadSc, shadScFog, shadScGlobe, shadScGlobeFog, shadScRingworld,
				shadScRingworldFog, PASS_Near);
	}

	AuVolClouds::SetWormholeViewerInside(sceneAtom->IsInsideSpacecraft());
	// Don't render wormholes unless the person is outside the atmosphere range of a planet.
	if(!sceneAtom->IsInAtmosphere())
		RenderWormholes(projection, tmodel, PASS_Near, *ari.re, ari.Models(), rmod);

	// Render atoms that must be drawn last. The render last map is sorted by z-depth so the farthest items render first.
	if(s_SystemLast)
	{
		for(AuRenderLastMap::iterator lri = renderLast.begin(); lri != renderLast.end(); lri++)
		{
			DaSc::CloakContentsSaved cloakSaved;
			bool cloakScoped = DaSc::CloakContentsBegin((*lri).second->Parent(), rmod, projection, cloakSaved);
			(*lri).second->RenderLast(projection, ari, rmod, sceneAtom, shadSc, shadScFog, shadScGlobe, shadScGlobeFog,
					shadScRingworld, shadScRingworldFog);
			if(cloakScoped)
				DaSc::CloakContentsEnd(cloakSaved);
		}

		RenderSc(projection, ari, rmod, sceneAtom, shadSc, shadScFog, shadScGlobe, shadScGlobeFog, shadScRingworld,
				shadScRingworldFog, PASS_NearBlend);
	}
	if(AuGLSLShader::ExpGraphics() && g_Au.DrawSpecks() && !sceneAtom->IsInAtmosphere() && !sceneAtom->IsEyeUnderWater())
	{
		const DaWorld* expWorld = dynamic_cast<const DaWorld*>(sceneAtom->Parent());
		if(!expWorld || !expWorld->IsPlanetoidSize())
		{
			static AuTimedSetting s_ExpParticles("/Settings/ExpParticles", 2);
			static GLuint s_ExpSmoke = 0;
			if(!s_ExpSmoke)
				s_ExpSmoke = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "StarGlow", ":data/smoketransparent.png",
						GL_LINEAR, GL_LINEAR, false, 2);
			AuExpParticles::Draw(*ari.re, projection, tmodel, s_ExpParticles.Value(), s_ExpSmoke,
					sceneAtom->IsInsideSpacecraft(), ((quintptr)this*31u) ^ (quintptr)sceneAtom->Parent());
		}
	}
	AuShroudFog::DrawLayers(*ari.re, projection);
	NewModesEnd(ari);
}

void DaSolarSystem::RenderWormholes(const AuMatrix4x4& projection, const AuMatrix4x4& model, RENDERPASS pass, AuGLEffects& re,
		AuGLModelCache& mc, const AuModelMatrixHash& rmod)
{
	static AuTimedGate s_WormSettingsRead;
	if(s_WormSettingsRead.Due())
	{
		AuVolClouds::SetWormholeMode(g_Au.Settings().readNumEntry("/Settings/WormholeMode", 1));
		AuVolClouds::SetWormholeQuality(g_Au.Settings().readNumEntry("/Settings/WormholeQuality", 1));
	}
	AuMatrix4x4 whmodel = model;
	if(HasBlackHole())
	{
		const DaStar* ps = FindPrimaryStarNotBlackHole();
		if(ps)
			whmodel.Translate(ps->Location());	// Move to companion "primary" star location.
	}

	// Render positive and intergalactic wormholes.
	bool negWorm = false;	// true if we find a negative wormhole
	for(AuWormholeArray::iterator it = m_Wormholes.begin(); it != m_Wormholes.end();it++)
		if((*it).Polarity() == AuWormhole::Positive)
		{
			AuPoint wloc = (whmodel * (*it).Transform()).Translation();
			if(!rmod.RenderThisPass(pass, wloc.Length()))
				continue;
			(*it).Render(projection, whmodel, re, mc, Id().GetID());	// Positive wh offset to companion in black hole system.
		}
		else if((*it).IsIntergalactic())
		{
			AuPoint wloc = (whmodel * (*it).Transform()).Translation();
			if(!rmod.RenderThisPass(pass, wloc.Length()))
				continue;
			(*it).Render(projection, model, re, mc, Id().GetID());		// Intergalactic wormhole not offset to companion star.
		}
		else
			negWorm = true;

	// Render negative wormholes.
	if(negWorm)
		for(AuWormholeArray::iterator it = m_Wormholes.begin(); it != m_Wormholes.end();it++)
			if((*it).Polarity() == AuWormhole::Negative)
			{
				AuPoint wloc = (whmodel * (*it).Transform()).Translation();
				if(!rmod.RenderThisPass(pass, wloc.Length()))
					continue;
				(*it).Render(projection, whmodel, re, mc, Id().GetID());
			}
}

DaAtom *DaSolarSystem::FindClosestAtom(const QPoint &pxFind, const AuMatrix4x4 &tDevicePersp, const AuMatrix4x4 &tDeviceOrtho,
		const AuMatrix4x4 &tModel) const
{
	DaAtom *pClosest = DaAtom::FindClosestAtom(pxFind, tDevicePersp, tDeviceOrtho, tModel);

	AuPoint fpxFind(pxFind);
	double rClosest = -1.0;
	if (pClosest)
	{
		AuPoint fLoc = tModel.Project(pClosest->Location());
		rClosest = tDevicePersp.Project(fLoc).Distance_2D(fpxFind);
	}

	DaAtomList subs;
	ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
	{
		DaStar* pAtom = dynamic_cast<DaStar*>(*it);
		if(!pAtom)
			continue;

		AuMatrix4x4 tSub = tModel * pAtom->Transform();
		DaAtom *pSubSub = pAtom->FindClosestAtom(pxFind, tDevicePersp, tDeviceOrtho, tSub);
		if (!pSubSub)
			continue;

		AuPoint fLoc = tSub.Project(pSubSub->Location());
		AuPoint fpxLocOrtho = tDeviceOrtho.Project(fLoc);
		if (fpxLocOrtho.z >= 0.0)
			continue;	// Atom is behind the camera.

		AuPoint fpxLoc = tDevicePersp.Project(fLoc);
		double rdist = fpxLoc.Distance_2D(fpxFind);
		if (rClosest == -1.0 || rdist < rClosest)
		{
			rClosest = rdist;
			pClosest = pSubSub;
		}
	}
	return(pClosest);
}

// List atoms that should be in the scene when this atom is the scene atom.
void DaSolarSystem::ListSceneSubatoms(const DaPerson *pSceneAtom, const AuPoint& cameraEnvLoc, DaAtomList& sceneAtoms)
{
	if(pSceneAtom->FindParentSolarSystem() == this || pSceneAtom->IsMonitoringSystem(Id()))
	{
		// The scene atom is in this solar system.
		// OR
		// The scene atom is monitoring this solar system.
		DaAtom::ListSceneSubatoms(pSceneAtom, cameraEnvLoc, sceneAtoms);
	}
}

// Returns false if a known component of the starfield is missing. i.e. a sector isn't loaded yet that we need.
bool DaSolarSystem::ListStarFieldSubatoms(const DaAtom* pSceneAtom, DaAtomList& sceneAtoms) const
{
	Q_UNUSED(pSceneAtom);
	Q_UNUSED(sceneAtoms);
	// Do not look below the solar system level when listing star field atoms.
	return true;
}

void DaSolarSystem::ListLocationAndWormholes(DqAtomLocArray &aSystems, const AuPoint &fOffset, AuSegmentArray& exploredWormholes,
		AuSegmentArray& knownWormholes, quint32 empire)
{
	// Add my offset location to the solar systems array.
	DqAtomLoc al;
	al.m_fLocation = Location() + fOffset;
	al.m_pA = this;
	aSystems.append(al);

	// Add my "explored" and "known" wormhole segments to the wormholes arrays.
	if(empire)
	{
		bool sysExplored = IsExploredBy(empire);
		m_WormholesLock.lockForRead();
		for(AuWormholeArray::const_iterator it = m_Wormholes.cbegin(); it != m_Wormholes.cend();it++)
		{
			if((*it).IsIntergalactic())
				continue;
			if((*it).IsExploredBy(empire))
			{
				AuSegment seg(al.m_fLocation, al.m_fLocation + (*it).SectorVecToDestination());
				exploredWormholes.append(seg);
			}
			else if(sysExplored)
			{
				AuSegment seg(al.m_fLocation, al.m_fLocation + (*it).SectorVecToDestination());
				knownWormholes.append(seg);
			}
		}
		m_WormholesLock.unlock();
	}
}

bool DaSolarSystem::IsWormholeAt(const AuPoint& loc) const
{
	//if(IsCoreBlackHole())
	//{
		// Use a large search radius because of the moving wormholes.
		m_WormholesLock.lockForRead();
		for(AuWormholeArray::const_iterator it = m_Wormholes.cbegin(); it != m_Wormholes.cend(); it++)
			if((*it).Location(this).Distance2(loc) < 2500.*2500.)
			{
				m_WormholesLock.unlock();
				return true;
			}
		m_WormholesLock.unlock();
	//}
	//else
	//{
		//for(AuWormholeArray::const_iterator it = m_Wormholes.cbegin(); it != m_Wormholes.cend(); it++)
			//if((*it).Location(this).FuzzyEquals(loc))
				//return true;
	//}
	return false;
}

AuWormhole DaSolarSystem::FindWormhole(const AuPoint& systemLoc) const
{
	//if(IsCoreBlackHole())
	//{
		// Use a large search radius because of the moving wormholes.
		m_WormholesLock.lockForRead();
		for(AuWormholeArray::const_iterator it = m_Wormholes.cbegin(); it != m_Wormholes.cend(); it++)
			if((*it).Location(this).Distance2(systemLoc) < 2500.*2500.)
			{
				m_WormholesLock.unlock();
				return *it;
			}
		m_WormholesLock.unlock();
	//}
	//else
	//{
		//for(AuWormholeArray::const_iterator it = m_Wormholes.cbegin(); it != m_Wormholes.cend(); it++)
			//if((*it).Location(this).FuzzyEquals(systemLoc))
				//return *it;
	//}
	return AuWormhole();	// Invalid wormhole.
}

QString DaSolarSystem::WormholeName(const AuWormhole& wh) const
{
	AuEther* ether = Ether();
	if(!ether)
		return "";
	if(!wh.IsValid())
		return "";

	// Determine the name of the destination solar system.
	QString destName;
	// All galaxies are rarely available when this code is called, i.e. on the client.
	if(wh.IsIntergalactic())
	{
		// Locate the wormhole in the galaxy map of wormhole connections based on its source galaxy and direction.
		const DaGalaxy* galaxy = FindParentGalaxy();
		if(!galaxy)
			return "";
		for(int gcon=0; gcon<s_GConCount; gcon++)
		{
			if(s_GConns[gcon].m_FromGalaxy == galaxy->Galaxy())
			{
				if(s_GConns[gcon].m_VecToDest == wh.SectorVecToDestination())
				{
					destName = GalaxyName(s_GConns[gcon].m_ToGalaxy);
					break;
				}
			}
		}
	}
	else
	{
		// pdest could be a solar system or a galaxy
		const DaAtom* pdest = ether->FindNormalAtom(wh.ToSystem());
		if(pdest)
			destName = pdest->Name();
	}

	// Determine the sign of the wormhole.
	QString sign;
	if(wh.Polarity() == AuWormhole::Positive)
		sign = "(+)";
	else if(wh.Polarity() == AuWormhole::Negative)
		sign = "(-)";
	else
		sign = "(=)";

	if(wh.HasName())
		return QString("%1 %2 %3").arg(wh.Name()).arg(sign).arg(destName);
	else
		return tr("Wormhole %1 %2").arg(sign).arg(destName);
}

QString DaSolarSystem::WormholeNameAt(const AuPoint& loc) const
{
	AuWormhole wh = FindWormhole(loc);
	return WormholeName(wh);
}

void DaSolarSystem::AddWormholeConnection(const AuId &idSolarSystem, const AuPoint &vToThere, AuWormhole::POLARITY polarity)
{
	if(polarity == AuWormhole::Intergalactic || polarity == AuWormhole::IntergalacticOneWay)
	{
		const DaUniverse* universe = FindParentUniverse();
		const DaGalaxy* galaxy = FindParentGalaxy();
		if(!universe || !galaxy || galaxy->Is(idSolarSystem) || !universe->FindGalaxy(idSolarSystem.Galaxy()))
			return;
	}

	// Check to see if we already have a wormhole connected to that destination.
	if(FindWormhole(idSolarSystem, polarity).IsValid())
		return;

	AuWormhole wh("", polarity, idSolarSystem, vToThere);
	if(polarity == AuWormhole::Intergalactic || polarity == AuWormhole::IntergalacticOneWay)
	{
		const DaStar* ps = FindPrimaryStar();
		if(ps)
		{
			float rdist = ps->IntergalacticWormholeDistance();
			wh.SetStarDistance(rdist, Rotation());
		}
	}
	else
	{
		const DaStar* ps = FindPrimaryStarNotBlackHole();
		if(ps)
		{
			float rdist;
			if(polarity == AuWormhole::Positive)
				rdist = ps->Radius() * 2.f;
			else
				rdist = ps->Radius() * 2.f * 1.1f ;
			wh.SetStarDistance(rdist, Rotation());
		}
	}
	m_WormholesLock.lockForWrite();
	m_Wormholes.append(wh);
	m_WormholesLock.unlock();
}

AuWormhole DaSolarSystem::FindClosestWormhole(const AuPoint& systemLoc) const
{
	AuWormhole closestWorm;		// Invalid until set
	double closestDist = -1;	// Negative until set. Will be the square of the distance to the closest wormhole.
	m_WormholesLock.lockForRead();
	for(AuWormholeArray::const_iterator it = m_Wormholes.cbegin(); it != m_Wormholes.cend(); it++)
	{
		double dist = (*it).Location(this).Distance2(systemLoc);	// distance squared
		if(closestDist < 0 || dist < closestDist)
		{
			closestWorm = *it;
			closestDist = dist;
		}
	}
	m_WormholesLock.unlock();
	return closestWorm;
}

// Find wormhole pointing in a specific destination direction.
AuWormhole DaSolarSystem::FindWormholeDir(const AuPoint &dir, AuWormhole::POLARITY polarity) const
{
	m_WormholesLock.lockForRead();
	for(AuWormholeArray::const_iterator it = m_Wormholes.cbegin(); it != m_Wormholes.cend(); it++)
	{
		if((*it).Polarity() == polarity)
		{
			AuPoint wdir = (*it).SystemVecToDestination();
			wdir.Unit();
			if(wdir.FuzzyEquals(dir))
			{
				AuWormhole w(*it);
				m_WormholesLock.unlock();
				return w;
			}
		}
	}
	m_WormholesLock.unlock();
	return AuWormhole();	// Invalid wormhole.
}

// Returns the wormhole in this system that connects 'system' with a 'polarity'.
AuWormhole DaSolarSystem::FindWormhole(const AuId& system, AuWormhole::POLARITY polarity) const
{
	m_WormholesLock.lockForRead();
	for(AuWormholeArray::const_iterator it = m_Wormholes.cbegin(); it != m_Wormholes.cend(); it++)
		if((*it).Polarity() == polarity && (*it).ToSystem() == system)
		{
			AuWormhole w(*it);
			m_WormholesLock.unlock();
			return w;
		}
	m_WormholesLock.unlock();
	return AuWormhole();	// Invalid wormhole.
}

// Flag the wormhole as "explored" when a spacecraft moves through it for the first time.
void DaSolarSystem::WormholeExplored(const AuWormhole& wh, DaVessel* ship, bool isEmerging)
{
	// The allegiance of the ship determines which empire now "knows" about the wormhole.
	quint32 empire = ship->EmpireId();
	if(!empire)
		return;	// Not really possible.

	if(wh.IsExploredBy(empire) && wh.HasName())
		return;	// Already explored and named so don't change anything.

	// Determine the nu name of the wormhole if it hasn't been named yet.
	// The captain of the ship gets the glory of naming the wormhole.
	QString exploredName;
	if(!wh.HasName() && !ship->CaptainId().IsNull())
	{
		// The captain or an officer only gets to rename the wormhole if they are aboard the ship and on line.
		// Locate an officer aboard the ship who is on line, preferably the captain.
		DaPerson* officer = ship->FindOfficerOnLineRecursive();
		if(officer)
		{
			int seq;
			if(isEmerging)
				seq = officer->WormholesExplored();
			else
				seq = officer->ExploredWormhole();
			exploredName = QString("%1 %2").arg(officer->Name()).arg(seq);
		}
		//else
			//qDebug("DaSolarSystem::WormholeExplored System %d No player gets to name the wormhole.", Id().GetID());
	}

	// Find the actual wormhole data in my list of wormholes that corresponds to the one passed.
	if(WormholeExplored(wh.ToSystem(), wh.Polarity(), empire, exploredName))
	{
		// On entry, reward the ship's crew with its empire's posted reward for discovering a wormhole.
		if(!isEmerging)
			ship->RewardShip(1, REW_ExploreWormhole, 0);

		// Kick database to save the changes to this solar system.
		//Q_ASSERT(g_Au.IsSceneWorker());
		SetModified();

		// Exploration of wormholes is propagated to all servers so they
		// can maintain the explored status of wormholes in their star fields.
		emit DaAtom::WormholeExplored(Id(), wh.ToSystem(), wh.Polarity(), empire, exploredName);
	}
	//else
		//qDebug("DaSolarSystem::WormholeExplored System %d The 'explored' wormhole was not found.", Id().GetID());
}

// Returns true if the wormhole is actually changed.
bool DaSolarSystem::WormholeExplored(const AuId& toSystem, AuWormhole::POLARITY polarity, quint32 empire, const QString& nuName)
{
	if(g_Au.m_LogMessages & LOG_Travel)
		qDebug("DaSolarSystem::WormholeExplored toSystem %d polarity %d empire %d nuName %s wormholes %d this id %d",
				toSystem.GetID(), polarity, empire, (const char*)nuName.toLatin1(), m_Wormholes.count(), Id().GetID());
	// Find the identified wormhole data in my list of wormholes.
	m_WormholesLock.lockForWrite();
	for(AuWormholeArray::iterator it = m_Wormholes.begin(); it != m_Wormholes.end(); it++)
	{
		if(g_Au.m_LogMessages & LOG_Travel)
			qDebug("DaSolarSystem::WormholeExplored test wormhole polarity %d toSystem %d",
					(*it).Polarity(), (*it).ToSystem().GetID());
		if((*it).Polarity() == polarity && (*it).ToSystem() == toSystem)
		{
			if(g_Au.m_LogMessages & LOG_Travel)
				qDebug("DaSolarSystem::WormholeExplored found wormhole");
			if(!(*it).IsExploredBy(empire) || !(*it).HasName())
			{
				if(g_Au.m_LogMessages & LOG_Travel)
					qDebug("DaSolarSystem::WormholeExplored explore wormhole");
				(*it).ExploredBy(empire, nuName);
				m_WormholesLock.unlock();
				if(g_Au.m_LogMessages & LOG_Travel)
					qDebug("DaSolarSystem::WormholeExplored explore wormhole done");
				return true;
			}
			break;
		}
	}
	m_WormholesLock.unlock();
	return false;
}

// Set the location of the wormholes based on the primary star size.
// NOTE: This is called in DtDb.
bool DaSolarSystem::PositionWormholes()
{
	if(IsEmptySystem())
	{
		m_WormholesPositioned = true;
		return false;
	}

	DaStar* ps = FindPrimaryStarNotBlackHole();
	if(!ps)
		return false;
	m_WormholesPositioned = true;

	// Distances for interstellar wormholes.
	const float rWormOrgDist = ps->Radius() * 2.f;
	const float rWormDestDist = rWormOrgDist * 1.1f;

	DaStar* blackHole = FindPrimaryStar();					// In a black hole system, this will be the black hole.
	const float rWormIntDist = blackHole->IntergalacticWormholeDistance();

	bool anyChange = false;
	if(IsCoreBlackHole())
	{
		// We expect to find intergalactic wormholes here.
		Q_ASSERT(blackHole);
		bool anyInt = false;
		m_WormholesLock.lockForWrite();
		for(AuWormholeArray::iterator it = m_Wormholes.begin(); it != m_Wormholes.end();it++)
			if((*it).IsIntergalactic())
			{
				if((*it).SetStarDistance(rWormIntDist, Rotation()))
					anyChange = true;
				anyInt = true;
			}
			else if((*it).Polarity() == AuWormhole::Positive)
			{
				if((*it).SetStarDistance(rWormOrgDist, Rotation()))
					anyChange = true;
			}
			else
			{
				if((*it).SetStarDistance(rWormDestDist, Rotation()))
					anyChange = true;
			}
		m_WormholesLock.unlock();

		// If we find any intergalactic wormholes then we're done.
		if(anyInt)
			return anyChange;

		// This is a core black hole system. There needs to be intergalactic wormholes here.
		const DaGalaxy* galaxy = FindParentGalaxy();
		if(!galaxy)
			return anyChange;
		const DaUniverse* universe = galaxy->FindParentUniverse();
		if(!universe)
			return anyChange;

		for(int gcon=0; gcon<s_GConCount; gcon++)
		{
			if(s_GConns[gcon].m_OneWayOnly)
				continue;	// One-way only connections do not have wormholes at the core.
			if(s_GConns[gcon].m_FromGalaxy == galaxy->Galaxy())
			{
				// Found a connection from my current galaxy.
				const DaGalaxy* destGalaxy = universe->FindGalaxy(s_GConns[gcon].m_ToGalaxy);
				if(!destGalaxy)
					continue;
				AddWormholeConnection(destGalaxy->Id(), s_GConns[gcon].m_VecToDest, AuWormhole::Intergalactic);
				anyChange = true;
			}
		}
	}
	else if(blackHole && blackHole != ps && blackHole->IsStellarBlackHole())
	{
		// System with a stellar black hole will have one intergalactic wormhole that goes only one way to another galaxy.
		bool anyInt = false;
		m_WormholesLock.lockForWrite();
		for(AuWormholeArray::iterator it = m_Wormholes.begin(); it != m_Wormholes.end();it++)
			if((*it).IsIntergalactic())
			{
				if((*it).SetStarDistance(rWormIntDist, Rotation()))
					anyChange = true;
				anyInt = true;
			}
			else if((*it).Polarity() == AuWormhole::Positive)
			{
				if((*it).SetStarDistance(rWormOrgDist, Rotation()))
					anyChange = true;
			}
			else
			{
				if((*it).SetStarDistance(rWormDestDist, Rotation()))
					anyChange = true;
			}
		m_WormholesLock.unlock();

		// If we find any intergalactic wormholes then we're done.
		if(anyInt)
			return anyChange;

		// This is a black hole system. There needs to be a one-way intergalactic wormhole here.
		const DaGalaxy* galaxy = FindParentGalaxy();
		if(!galaxy)
			return anyChange;
		const DaUniverse* universe = galaxy->FindParentUniverse();
		if(!universe)
			return anyChange;

		QList<int> holeidxs;
		for(int gcon=0; gcon<s_GConCount; gcon++)
			if(s_GConns[gcon].m_FromGalaxy == galaxy->Galaxy() && universe->FindGalaxy(s_GConns[gcon].m_ToGalaxy))
				holeidxs.append(gcon);	// Found a connection from my current galaxy.
		if(holeidxs.empty())
			return anyChange;	// No intergalactic wormholes depart from my galaxy.
		int gcon = GenSeed() % holeidxs.size();	// Choose one based on my genseed.
		int didx = holeidxs[gcon];	// Index of galaxy connection.
		const DaGalaxy* destGalaxy = universe->FindGalaxy(s_GConns[didx].m_ToGalaxy);
		if(!destGalaxy)
			return anyChange;
		AddWormholeConnection(destGalaxy->Id(), s_GConns[didx].m_VecToDest, AuWormhole::IntergalacticOneWay);
		anyChange = true;
	}
	else
	{
		m_WormholesLock.lockForWrite();
		for(AuWormholeArray::iterator it = m_Wormholes.begin(); it != m_Wormholes.end();it++)
			if((*it).Polarity() == AuWormhole::Positive)
			{
				if((*it).SetStarDistance(rWormOrgDist, Rotation()))
					anyChange = true;
			}
			else
			{
				if((*it).SetStarDistance(rWormDestDist, Rotation()))
					anyChange = true;
			}
		m_WormholesLock.unlock();
	}
	return anyChange;
}

AuWormhole DaSolarSystem::CheckWormholeEntry(const AuPoint& oldloc, const AuPoint& nuloc, float& entryAngle) const
{
	m_WormholesLock.lockForRead();
	for(AuWormholeArray::const_iterator it = m_Wormholes.cbegin(); it != m_Wormholes.cend(); it++)
	{
		float angle = (*it).CheckEntry(this, oldloc, nuloc);
		if(angle >= 0)
		{
			AuWormhole w(*it);
			m_WormholesLock.unlock();
			entryAngle = angle;
			return w;
		}
	}
	m_WormholesLock.unlock();
	entryAngle = -1;
	return AuWormhole();	// Invalid return object.
}

// Returns true if 'loc' is in the domain of this solar system atom.
// false if 'loc' is more than a sector away.
// false if CheckChildExit says no.
bool DaSolarSystem::IsInSystem(const AuPoint& loc) const
{
	// false if 'loc' is more than a sector away.
	if(fabs(loc.x) > FeetPerSector()*2 ||
			fabs(loc.y) > FeetPerSector()*2 ||
			fabs(loc.z) > FeetPerSector()*2)
		return false;

	// CheckChildExit returns true when 'loc' is NOT in this system; it returns false when 'loc' IS in this system.
	return !CheckChildExit(AuPoint(0,0), loc, 0);
}

// Returns true if a child moving to 'fnuloc' from 'foldloc' departs the influence of this atom.
bool DaSolarSystem::CheckChildExit(const AuPoint& foldloc, const AuPoint &fnuloc, const DaAtom* who) const
{
	// Ships in tow are managed by their parent so they don't get separated.
	const DaVessel* ship = dynamic_cast<const DaVessel*>(who);
	if(ship && ship->IsInTow())
		return false;

	Q_ASSERT(Parent());
	const DaSector* ps = (const DaSector*)Parent();
	if(!ps)
		return false;
	const DaGalaxy* galaxy = ps->FindParentGalaxy();
	if(!galaxy)
		return false;

	// Convert the nu system-relative location into a galaxy location, in parsecs.
	AuMatrix4x4 sysRot;
	sysRot.Rotate(Rotation());
	AuPoint galaxyLoc = Location() + sysRot.Project(fnuloc) / FeetPerParsec();	// sector location
	galaxyLoc += ps->Location();		// Convert from relative to my sector to relative to the galaxy.

	// Locate the closest solar system to the destination location if there is one. This test prevents us from moving into
	// the perimeter sectors that contain no solar systems; the test finds the sector that contains the loc and then returns its
	// closest solar system to that location.
	const DaSolarSystem* pcss = galaxy->FindClosestSolarSystemInSector(galaxyLoc);
	if(pcss == this)
		return false;					// Still closest to this solar system.
	if(!pcss)
	{
		AuPoint oldGalaxyLoc = Location() + sysRot.Project(foldloc) / FeetPerParsec() + ps->Location();
		return galaxy->FindClosestSolarSystemInSector(oldGalaxyLoc) != 0;
	}

	if(ship && ship->HasWarpFTLDrive() && ship->IsFTLDriveHot(ship->FTLWarpDrive()))
	{
		// A ship traveling at warp speed is not released until it leaves the sector. This reduces system transitions.
		if(pcss->ParentId() == ParentId())
			return false;				// Ship is still in my sector.
	}

	return true;
}

// Returns true if movement from foldloc to fnuloc would enter the area of influence of this atom.
// 'foldloc' and 'fnuloc' are relative to the parent.
bool DaSolarSystem::CheckPeerJoin(const AuPoint& /*foldloc*/, const AuPoint &fnuloc, const DaAtom*)
{
	const DaGalaxy* galaxy = FindParentGalaxy();
	if(!galaxy)
		return false;

	// Convert the nu sector-relative location into a galaxy location, in parsecs.
	AuPoint galaxyLoc = Location() + fnuloc / FeetPerParsec();

	// Locate the closest solar system to the destination location if there is one. This test prevents us from moving into
	// the perimeter sectors that contain no solar systems; the test finds the sector that contains the loc and then returns its
	// closest solar system to that location.
	const DaSolarSystem* pcss = galaxy->FindClosestSolarSystemInSector(galaxyLoc);
	if(!pcss)
		return false;					// Prohibit movement into sectors with no solar systems.

	if(pcss == this)
		return true;					// Closest to this solar system so enter.

	return false;
}

bool DaSolarSystem::GetTransformRelativeToParent(AuMatrix4x4 &tModel, const DaAtom *pParent) const
{
	if(Is(pParent->Id()))
	{
		// "I" am the desired parent atom. Return the model projection transformation as is.
		return true;
	}
	const DaAtom* parent = Parent();
	if(!parent)
		return false;	// Didn't find the real parent.

	// "I" am not the desired parent so prepend my transformation on the one passed and work my way up the chain.
	AuMatrix4x4 tSectorScaling;
	tSectorScaling.Scale(1.0/FeetPerParsec(), 1.0/FeetPerParsec(), 1.0/FeetPerParsec());
	tModel = Transform() * tSectorScaling * tModel;
	return parent->GetTransformRelativeToParent(tModel, pParent);
}

bool DaSolarSystem::MoveSubatom(DaAtom *pMove, const AuPoint &vMove, int /*elapsedMs*/)
{
	// Do not move subatoms when I'm only loaded for the starfield.
	if(IsOnlyStarFieldLoaded())
		return true;

	// Only the server checks for wormhole emergence when moving in a solar system.
	if(!g_Au.IsSceneClient())
	{
		// When a spacecraft is at exactly 1 or 2 units from the center, it is emerging from a wormhole.
		DaVessel* ship = dynamic_cast<DaVessel*>(pMove);
		if(ship && ship->EmergeFromWormhole(this))
			return true;
	}

	// Determine the destination point of the move.
	AuPoint foldloc(pMove->Location());
	AuPoint fnuloc = foldloc + vMove;

#if !defined(QT_NO_DEBUG)
	if(fnuloc.IsNaN())
	{
		qDebug() << "DaSolarSystem::MoveSubatom" << Id() << Name() << "atom" << pMove->Id() << pMove->Name()
			<< "fnuloc" << fnuloc << fnuloc.IsNaN() << "vMove" << vMove << vMove.IsNaN() << "IsNaN ERROR!";
	}
#endif

	// Determine the result of attempting to move to the nu location.
	DaAtom *pHit = NULL;
	AuPoint hitLoc, hitNormal;
	COLLISION_TYPE eCollide = pMove->CheckCollision(foldloc, fnuloc, pHit, hitLoc, hitNormal);
	pMove->SetMoveResult(eCollide);
	/*
	if(pMove->Name() == "AtlatlTest")
	{
		qDebug() << "DaSolarSystem::MoveSubatom" << Id() << Name() << "atom" << pMove->Id() << pMove->Name()
			<< "collide" << eCollide << "oldloc" << foldloc << "nuloc" << fnuloc;
		if(pHit)
			qDebug() << " hit" << pHit->Id() << pHit->Name() << "hitNormal" << hitNormal;
	}
	*/
	switch (eCollide)
	{
	case CT_HitParent:
//		qDebug("Hit parent %s", pHit->Name());
		return false;
	case CT_HitPeer:
	case CT_HitPeerShield:
//		qDebug("Hit Peer %s", pHit->Name());
		{
			// Reflect its movement vector.
			// Calculate surface normal relative to the hit atom's parent, which is this atom.
			hitNormal = pHit->Transform().ProjectVector(hitNormal);

			// Calculate surface normal relative to the moving atom.
			hitNormal = pMove->Transform().UnProjectVector(hitNormal);
			hitNormal.Unit();
			if(!FuzzyEquals(hitNormal.Length(), 1))
				hitNormal = AuPoint(0,0,1);
			pMove->MovementBlocked(pHit, hitLoc, hitNormal, eCollide == CT_HitPeerShield);
		}
		return false;
	case CT_JoinedPeer:
		// Move the atom subordinate to its nu parent.
		if(pHit)
		{
			//qDebug("DaSolarSystem::MoveSubatom - Entered %s",
					//(const char *)pHit->Name().toAscii());
			// Change the world transformation to be subordinate to the nu parent atom.
			AuMatrix4x4 tBody;
			tBody.Translate(fnuloc);
			tBody.Rotate(pMove->Rotation());
			AuMatrix4x4 t = pHit->Transform().Inverse() * tBody;

			// Combine the movement vectors.
			AuPoint nuMove(pMove->Vector());
			if(!pHit->Vector().IsZero())
				nuMove -= pMove->Transform().UnProjectVector(pHit->Transform().ProjectVector(pHit->Vector()));
			pMove->ForcePosMove(AuAtomPos(pHit->Id(), t), nuMove);
			pMove->SetModified();
			pMove->InvalidateEnvironment();	// Refresh environment on atom when it moves, in this thread.
		}
		return true;
	case CT_Miss:
		{
			// The moving atom did not hit anything.
			// Move the atom to the nu location relative to 'this' atom.
			// Determine a vector for movement.
			AuAtomPos savePos(pMove->Pos());
			if(!vMove.IsZero())
			{
				AuAtomPos pos(savePos);
				AuPoint fmove = pos.Transform().Inverse().ProjectVector(vMove);
				AuMatrix4x4 t;
				t.Translate(fmove);
				pos.TransformBy(t);
				if(!pMove->ChangePosNotParent(pos))
					return false;
				pMove->InvalidateEnvironmentRecursive();
			}

			// Check to see if the nu location is outside the scope of influence of this atom.
			if(CheckChildExit(foldloc, fnuloc, pMove))
			{
				//qDebug() << "DaSolarSystem::MoveSubatom" << Id() << Name() << "move" << pMove->Id() << pMove->Name() << "exited";
				if(!DepartedOnDeadHeading(pMove, fnuloc))
				{
					// The atom has reached the barrier at the edge of the galaxy or it was destroyed.
					// Restore atom's previous position and stop it from moving.
					if(pMove->IsNormal())
					{
						pMove->ForcePosStop(savePos);
						pMove->InvalidateEnvironmentRecursive();
					}
				}
			}
			else
				pMove->InvalidateEnvironment();	// Refresh environment on atom when it moves, in this thread.
			pMove->SetModified();
			return true;
		}
		return false;
	}
	return false;
}

// Insert first time database record.
void DaSolarSystem::Insert(QSqlDatabase& db) const
{
	if(IsDead())
		return;

	AuAtomPos pos(Pos());
	AuPoint vLoc = pos.Translation();
	AuPoint vRot = pos.Rotation();

	AuDbStmt qa(db);
	QString sq("INSERT INTO a_SolarSystem (id, idp, locX,locY,locZ, rotX,rotY,rotZ, "
				"timeCreate, timeModified, timeTock, timeDeath, "
				"name,wormholes,exploredBy,scannedBy,lastActiveLand,lastVisit,lastOfficerVisit, "
				"genHab,genSeed,lastPirateStation,warpSignature,final) "
				"VALUES (?, ?, ?,?,?, ?,?,?, ?, ?, ?, ?, ?,?,?,?,?,?,?, ?,?,?,?,?);");
	qa.prepare(sq);
	qa.addBindValue(Id().GetID());
	qa.addBindValue(pos.ParentId().GetID());
	qa.addBindValue(FuzzyClamp(vLoc.x));
	qa.addBindValue(FuzzyClamp(vLoc.y));
	qa.addBindValue(FuzzyClamp(vLoc.z));
	qa.addBindValue(FuzzyClamp(vRot.x));
	qa.addBindValue(FuzzyClamp(vRot.y));
	qa.addBindValue(FuzzyClamp(vRot.z));
	qa.addBindValue(CreatedTime().UTC());
	qa.addBindValue(ModifyTime().UTC());
	qa.addBindValue(TockTime().UTC());
	qa.addBindValue(DeathTime().UTC());
	qa.addBindValue(m_sName);

	{
		// Wormholes
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		m_Wormholes >> out;
		qa.addBindValue(ba);
	}

	{
		// Explored-by array of empire ids
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		m_ExploredByLock.lockForRead();
		out << m_ExploredBy;
		m_ExploredByLock.unlock();
		qa.addBindValue(ba);
	}

	{
		// Scanned-by array of empire ids
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		m_ScannedByLock.lockForRead();
		out << m_ScannedBy;
		m_ScannedByLock.unlock();
		qa.addBindValue(ba);
	}

	qa.addBindValue(m_LastAvatarAccountActive.UTC());
	qa.addBindValue(m_LastPersonVisit.UTC());
	qa.addBindValue(m_LastOfficerVisit.UTC());
	qa.addBindValue(GenHabWire());
	qa.addBindValue((qint32)m_GenSeed);
	qa.addBindValue(m_LastFlagInfluence.UTC());	// Used to be m_LastPirateStation.
	qa.addBindValue((qint32)m_WarpSignature);
	qa.addBindValue(m_Final);

	if(!qa.exec())
		qWarning("DaSolarSystem::Insert %s FAILED.", (const char*)Name().toLatin1());
}

void DaSolarSystem::StoredInDb()
{
	DaAtom::StoredInDb();
	ResetWormholesFinalized();
}

// Update existing database record.
void DaSolarSystem::Update(QSqlDatabase& db) const
{
	if(IsDead())
		return;

	bool isMaster = g_Au.IsSceneMaster();
	bool isWorker = g_Au.IsSceneWorker();
	bool wormsFinalized = m_WormholesFinalized;

	AuAtomPos pos(Pos());
	AuPoint vLoc = pos.Translation();
	AuPoint vRot = pos.Rotation();

	QString sq;
	// Master server only updates the 'detectedBy' field. It sometimes updates wormholes, when they get finalized.
	// Worker server never updates the 'detectedBy' field. It often updates wormholes, when they get explored.
	AuDbStmt qa(db);
	if(isMaster && wormsFinalized)
	{
		sq = QString("UPDATE a_SolarSystem SET wormholes=?, detectedBy=? WHERE id=%1;").arg(Id().GetID());
		qa.prepare(sq);

		{
			// Wormholes
			QByteArray ba;
			QDataStream out(&ba, QIODevice::WriteOnly);
			out.setVersion(QDataStream::Qt_4_1);
			m_Wormholes >> out;
			qa.addBindValue(ba);
		}

		{
			// Detected-by
			QByteArray ba;
			QDataStream out(&ba, QIODevice::WriteOnly);
			out.setVersion(QDataStream::Qt_4_1);
			out << (quint32)m_DetectedBy.size();
			for(unordered_map<quint32, AuSysDet_>::const_iterator di = m_DetectedBy.begin(); di != m_DetectedBy.end(); di++)
			{
				out << (*di).first;
				out << (*di).second;
			}
			qa.addBindValue(ba);
		}
	}
	else if(isMaster)
	{
		sq = QString("UPDATE a_SolarSystem SET detectedBy=? WHERE id=%1;").arg(Id().GetID());
		qa.prepare(sq);

		{
			// Detected-by
			QByteArray ba;
			QDataStream out(&ba, QIODevice::WriteOnly);
			out.setVersion(QDataStream::Qt_4_1);
			out << (quint32)m_DetectedBy.size();
			for(unordered_map<quint32, AuSysDet_>::const_iterator di = m_DetectedBy.begin(); di != m_DetectedBy.end(); di++)
			{
				out << (*di).first;
				out << (*di).second;
			}
			qa.addBindValue(ba);
		}
	}
	else
	{
		// Non-master server never updates the 'detectedBy' field. They don't even gather the information.
		// Only the worker server updates the henge dest. It is the only server to collect that information.
		QString hengeDestField;
		if(isWorker)
			hengeDestField = ", hengeDest=?";

		sq = QString("UPDATE a_SolarSystem SET idp=?, locX=?, locY=?, locZ=?, rotX=?, rotY=?, "
				"rotZ=?, timeModified=?, timeTock=?, timeDeath=?, name=?, "
				"wormholes=?, exploredBy=?, scannedBy=?, lastActiveLand=?, lastVisit=?, lastOfficerVisit=?, genHab=?, genSeed=?, "
				"lastPirateStation=?, warpSignature=?, final=? %2 "
				"WHERE id=%1;").arg(Id().GetID()).arg(hengeDestField);
		qa.prepare(sq);
		qa.addBindValue(pos.ParentId().GetID());
		qa.addBindValue(FuzzyClamp(vLoc.x));
		qa.addBindValue(FuzzyClamp(vLoc.y));
		qa.addBindValue(FuzzyClamp(vLoc.z));
		qa.addBindValue(FuzzyClamp(vRot.x));
		qa.addBindValue(FuzzyClamp(vRot.y));
		qa.addBindValue(FuzzyClamp(vRot.z));
		qa.addBindValue(ModifyTime().UTC());
		qa.addBindValue(TockTime().UTC());
		qa.addBindValue(DeathTime().UTC());
		qa.addBindValue(m_sName);

		{
			// Wormholes
			QByteArray ba;
			QDataStream out(&ba, QIODevice::WriteOnly);
			out.setVersion(QDataStream::Qt_4_1);
			m_Wormholes >> out;
			qa.addBindValue(ba);
		}

		{
			// Explored-by array of empire ids
			QByteArray ba;
			QDataStream out(&ba, QIODevice::WriteOnly);
			out.setVersion(QDataStream::Qt_4_1);
			m_ExploredByLock.lockForRead();
			out << m_ExploredBy;
			m_ExploredByLock.unlock();
			qa.addBindValue(ba);
		}

		{
			// Scanned-by array of empire ids
			QByteArray ba;
			QDataStream out(&ba, QIODevice::WriteOnly);
			out.setVersion(QDataStream::Qt_4_1);
			m_ScannedByLock.lockForRead();
			out << m_ScannedBy;
			m_ScannedByLock.unlock();
			qa.addBindValue(ba);
		}

		qa.addBindValue(m_LastAvatarAccountActive.UTC());
		qa.addBindValue(m_LastPersonVisit.UTC());
		qa.addBindValue(m_LastOfficerVisit.UTC());
		qa.addBindValue(GenHabWire());
		qa.addBindValue((qint32)m_GenSeed);
		qa.addBindValue(m_LastFlagInfluence.UTC());	// Used to be m_LastPirateStation.
		qa.addBindValue((qint32)m_WarpSignature);
		qa.addBindValue(m_Final);

		if(isWorker)
		{
			// Henge destinations cache.
			QByteArray ba;
			QDataStream out(&ba, QIODevice::WriteOnly);
			out.setVersion(QDataStream::Qt_4_1);
			m_HengeDestLock.lock();
			out << m_HengeDest;
			m_HengeDestLock.unlock();
			qa.addBindValue(ba);
		}
	}

	if(!qa.exec())
	{
		// Execution of the query failed. Report the error.
		QSqlError err = qa.lastError();
		qWarning() << "error: DaSolarSystem::Update" << Id() << Name() << sq << err
			<< "genHab" << m_GenHab
			<< "genSeed" << m_GenSeed
			<< "warpSignature" << m_WarpSignature;
	}
	else if(qa.numRowsAffected() == 0)
	{
		// Execution succeeded but did not affect any records.
		// This happens when an atom is created that gets transferred to another server before the INSERT query is ever posted.
		// On arrival to the destination server, all atoms are touched with SetModified so they'll get saved.
		//qDebug("DaSolarSystem::Update %d %s affected NO records. Trying Insert instead.",
				//Id().GetID(), (const char*)Name().toAscii());
		Insert(db);
	}
}

// static
// Load all of these atoms whose parent is idParent.
// Returns 0 if 'idToLoad' == 0, which loads all atoms subordinate to 'aParent'.
// Returns address of loaded atom if 'idToLoad' != 0 and it is successfully loaded.
DaSolarSystem* DaSolarSystem::LoadSubatoms(AuEther& ether, QSqlDatabase& db, const AuId& parentId, LOADSUBATOMS loadWhat,
		const AuId& idToLoad, const QString& sectorIds)
{
	bool isMaster = g_Au.IsSceneMaster();
	bool isWorker = g_Au.IsSceneWorker();
	QString sq;
	if(isMaster)
		sq = QString("SELECT id,locX,locY,locZ,rotX,rotY,rotZ,timeCreate,"
				"timeModified,timeTock,timeDeath, name,wormholes,exploredBy,scannedBy,lastActiveLand,lastVisit,"
				"lastOfficerVisit,"
				"genHab,genSeed,lastPirateStation,warpSignature,final,detectedBy "	// Only master loads detectedBy field.
				"FROM a_SolarSystem WHERE ");
	else if(isWorker)
		sq = QString("SELECT id,locX,locY,locZ,rotX,rotY,rotZ,timeCreate,"
				"timeModified,timeTock,timeDeath, name,wormholes,exploredBy,scannedBy,lastActiveLand,lastVisit,"
				"lastOfficerVisit,"
				"genHab,genSeed,lastPirateStation,warpSignature,final,hengeDest "
				"FROM a_SolarSystem WHERE ");
	else
		sq = QString("SELECT id,locX,locY,locZ,rotX,rotY,rotZ,timeCreate,"
				"timeModified,timeTock,timeDeath, name,wormholes,exploredBy,scannedBy,lastActiveLand,lastVisit,"
				"lastOfficerVisit,"
				"genHab,genSeed,lastPirateStation,warpSignature,final "
				"FROM a_SolarSystem WHERE ");
	if(!idToLoad.IsNull())
		sq += " id=" + QVariant(idToLoad.GetID()).toString();
	else if(!sectorIds.isEmpty())
	{
		sq.replace("FROM a_SolarSystem", ",idp FROM a_SolarSystem");
		sq += " idp IN (" + sectorIds + ")";
	}
	else
		sq += " idp=" + QVariant(parentId.GetID()).toString();
	sq += ";";
	AuDbQuery qa(db);
	AuDbLoad::Exec(qa, sq, idToLoad.IsNull() && sectorIds.isEmpty() ? parentId : AuId(), "a_solarsystem");
	const int idpColumn = sectorIds.isEmpty() ? -1 : qa.columns() - 1;
	while(qa.next())
	{
		DaSolarSystem *pnu = new DaSolarSystem;
		if(pnu)
		{
			// DaAtom values.
			int qv = 0;
			quint32 id = qa.value(qv++).toUInt();
			pnu->SetId(AuId(id));
			double vx = qa.value(qv++).toDouble();
			double vy = qa.value(qv++).toDouble();
			double vz = qa.value(qv++).toDouble();
			double rx = qa.value(qv++).toDouble();
			double ry = qa.value(qv++).toDouble();
			double rz = qa.value(qv++).toDouble();
			AuAtomPos pos(idpColumn < 0 ? parentId : AuId(qa.value(idpColumn).toUInt()), vx,vy,vz, rx,ry,rz);
			pnu->SetPosAndOrient(pos);

			QDateTime tmCreated = qa.value(qv++).toDateTime();
			QDateTime tmModify = qa.value(qv++).toDateTime();
			QDateTime tmTocked = qa.value(qv++).toDateTime();
			QDateTime tmDeath = qa.value(qv++).toDateTime();
			tmCreated.setTimeSpec(Qt::UTC);
			tmModify.setTimeSpec(Qt::UTC);
			tmTocked.setTimeSpec(Qt::UTC);
			tmDeath.setTimeSpec(Qt::UTC);
			QDateTime now(QDateTime::currentDateTime());
			now.setTimeSpec(Qt::UTC);
			if(tmCreated > now)
				tmCreated = now;
			if(tmModify > now)
				tmModify = now;
			if(tmTocked > now)
				tmTocked = now;
			pnu->SetCreatedTime(tmCreated);
			pnu->SetModifyTime(tmModify);
			pnu->SetTockTime(tmTocked);
			pnu->SetDeathTime(tmDeath);

			// DaSolarSystem values.
			pnu->m_sName = qa.value(qv++).toString();

			pnu->m_isOnlyStarFieldLoaded = (loadWhat & LOAD_StarField) ? true : false;
			//if(!pnu->m_isOnlyStarFieldLoaded)
				//qDebug("DaSolarSystem::LoadSubatoms %d %s loaded, not a starfield system", pnu->Id().GetID(),
						//(const char*)pnu->Name().toAscii());

			// Load wormhole data.
			int qvi = qv++;
			if(!qa.value(qvi).isNull())
			{
				QByteArray ba = qa.value(qvi).toByteArray();
				QDataStream in(ba);
				in.setVersion(QDataStream::Qt_4_1);
				pnu->m_Wormholes << in;
			}

			// Load explored-by data.
			qvi = qv++;
			if(!qa.value(qvi).isNull())
			{
				QByteArray ba = qa.value(qvi).toByteArray();
				QDataStream in(ba);
				in.setVersion(QDataStream::Qt_4_1);
				in >> pnu->m_ExploredBy;
			}

			// Load scanned-by data.
			qvi = qv++;
			if(!qa.value(qvi).isNull())
			{
				QByteArray ba = qa.value(qvi).toByteArray();
				QDataStream in(ba);
				in.setVersion(QDataStream::Qt_4_1);
				in >> pnu->m_ScannedBy;
			}

			QDateTime lv = qa.value(qv++).toDateTime();
			lv.setTimeSpec(Qt::UTC);
			if(lv > now)
				lv = now;
			pnu->m_LastAvatarAccountActive = lv;

			lv = qa.value(qv++).toDateTime();
			lv.setTimeSpec(Qt::UTC);
			if(lv > now)
				lv = now;
			pnu->m_LastPersonVisit = lv;

			lv = qa.value(qv++).toDateTime();
			lv.setTimeSpec(Qt::UTC);
			if(lv > now)
				lv = now;
			pnu->m_LastOfficerVisit = lv;

			{
				uint genHabWire = qa.value(qv++).toUInt();
				pnu->m_GenHab = (HABITABILITY)(genHabWire & 0x07);
				pnu->m_CompanionsDescending = (genHabWire & c_GenHabDescending) != 0;
			}
			if(pnu->m_GenHab != HABITABLE_System &&
					pnu->m_GenHab != HABITABLE_HomeWorld &&
					pnu->m_GenHab != HABITABLE_EmptySystem)
				pnu->m_GenHab = HABITABLE_System;				// There's a lot more of these than HomeWorld systems.
			pnu->m_GenSeed = qa.value(qv++).toUInt();

			lv = qa.value(qv++).toDateTime();
			lv.setTimeSpec(Qt::UTC);
			if(lv > now)
				lv = now;
			pnu->m_LastFlagInfluence = lv;	// Used to be m_LastPirateStation.
			pnu->m_WarpSignature = qa.value(qv++).toUInt();
			pnu->m_Final = qa.value(qv++).toBool();

			if(isMaster)
			{
				// Load detected-by data.
				qvi = qv++;
				if(!qa.value(qvi).isNull())
				{
					QByteArray ba = qa.value(qvi).toByteArray();
					QDataStream in(ba);
					in.setVersion(QDataStream::Qt_4_1);
					quint32 c;
					in >> c;
					while(c--)
					{
						quint32 empireId;
						AuSysDet_ det;
						in >> empireId;
						in >> det;
						pnu->m_DetectedBy.insert(pair<quint32, AuSysDet_>(empireId, det));
					}
				}
			}
			else if(isWorker)
			{
				int qvi = qv++;
				if(!qa.value(qvi).isNull())
				{
					QByteArray ba = qa.value(qvi).toByteArray();
					QDataStream in(ba);
					in.setVersion(QDataStream::Qt_4_1);
					pnu->m_HengeDestLock.lock();
					in >> pnu->m_HengeDest;
					pnu->m_HengeDestLock.unlock();
				}
			}

			pnu->ConnectSignals();
			ether.AddAtom(pnu);
			pnu->SetNormal();	// New atom is ready for normal thread processing. This must be done before loading subatoms.

			if(loadWhat & LOAD_GamePieces)
			{
				DaStar::LoadSubatoms(ether, db, pnu->Id(), loadWhat);
				DaAsteroid::LoadSubatoms(ether, db, pnu->Id());
				DaSc::LoadSubatoms(ether, db, pnu->Id());
				DaVehicle::LoadSubatoms(ether, db, pnu->Id());
				DaPerson::LoadSubatoms(ether, db, pnu->Id());
				DaItem::LoadSubatoms(ether, db, pnu->Id());
				DaNpc::LoadSubatoms(ether, db, pnu->Id());

				// Update city connection information now that all of my subatoms are loaded.
				pnu->UpdateTradeConnections();
				pnu->CommoditySupplierUpdate();

				DaAtomList subs;
				pnu->ListSubatoms(subs);
				if(!subs.empty())
				{
					// Check for bad multiple star situation and delete the extra star(s).
					DaAtomList stars;
					for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
						if(dynamic_cast<DaStar*>(*it))
							stars.append(*it);
					if(stars.count() > 1)
					{
						// There are too many primary stars.
						qWarning() << "DaSolarSystem::LoadSubatoms" << pnu->Id() << pnu->Name()
							<< "Too many primary stars:" << stars.count();
						// Try removing those with no cities or people or spacecraft.
						DaAtomList::iterator si = stars.begin();
						while(si != stars.end() && stars.count() > 1)
						{
							DaStar* star = dynamic_cast<DaStar*>(*si);
							Q_ASSERT(star);
							if(star->FindPersonRecursive())
							{
								si++;
								continue;		// A person was found subordinate to the star.
							}

							DaAtomList bds;
							star->FindBdRecursive(bds);
							if(!bds.isEmpty())
							{
								si++;
								continue;		// A bd was found subordinate to the star.
							}

							DaAtomList ships;
							star->FindVesselsRecursive(ships);
							if(!ships.isEmpty())
							{
								si++;
								continue;		// A spaceship was found subordinate to the star.
							}

							// The star has nothing that prevents us from removing it.
							qWarning() << " DaSolarSystem::LoadSubatoms" << pnu->Id() << pnu->Name()
								<< "Killing primary star with no people, cities or ships." << star->Id() << star->Name();
							star->Kill();
							si = stars.erase(si);
						}
					}
				}
			}
		}
		if(!idToLoad.IsNull())
			return pnu;
	}
	return 0;
}

void DaSolarSystem::SetNameIncludePlanets(const QString& sName, bool notifyDb)
{
	m_NameLock.lockForRead();
	if(m_sName == sName)
	{
		m_NameLock.unlock();
		return;
	}
	m_NameLock.unlock();

	m_NameLock.lockForWrite();
	QString oldName = m_sName;
	m_sName = sName;
	m_NameLock.unlock();

	SetModified(notifyDb?NOTIFY_All:NOTIFY_Scene);

	DaAtomList subs;
	ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
		(*it)->SolarSystemNameChanged(oldName, sName, notifyDb);
}

unsigned int DaSolarSystem::IsTocker() const
{
	if(IsOnlyStarFieldLoaded())
		return 0;
	if(!IsNormal())
		return 0;

	unsigned int ms = d_MSecPerDay;

	if(!m_WormholesPositioned)
		ms = 3 * d_MSecPerSec;

	if(ms > d_MSecPerMin)
	{
		m_EmpiresPresentLock.lockForRead();
		bool epres = !m_EmpiresPresent.empty();
		m_EmpiresPresentLock.unlock();
		if(epres)
			ms = d_MSecPerMin;
	}

	if(ms > d_MSecPerHr)
		if(m_WarpSignature)
			ms = d_MSecPerHr;
	return ms;
}

void DaSolarSystem::Tock(const AuTime& last, const AuTime& now, const AuScripts& scripts, DtTockTransactions& tockTrans)
{
	// Skip tocking solar systems that are loaded only for the star field.
	if(IsOnlyStarFieldLoaded())
		return;

	if(!m_WormholesPositioned)
		if(PositionWormholesOnce())
		{
			tockTrans.Add(DtTockTransaction(__FILE__, __LINE__, now));
			SetModified();
		}

	// Decay highest quality non-pirate ship value once per day, so it has a way to go back down again. This is done before
	// tocking subatoms in case one of them wants to actually set the hightest Q ship value.
	if(!last.IsNull() && m_HighestQShip && last.ElapsedDayTicks(now) > 0)
		m_HighestQShip--;

	// Decay entries from the empires present list.
	m_EmpiresPresentLock.lockForWrite();
	if(!m_EmpiresPresent.empty())
	{
		unordered_map<quint32, AuElapsedTimer>::iterator epi = m_EmpiresPresent.begin();
		while(epi != m_EmpiresPresent.end())
		{
			if((*epi).second.ElapsedSecTicks() > 30)
			{
				//qDebug() << "DaSolarSystem::Tock" << *this << "empires present, empire" << (*epi).first << "no longer here";
				epi = m_EmpiresPresent.erase(epi);	// No refresh from that empire recently so forget about it.
			}
			else
				epi++;								// The empire entry is fresh enough to retain it.
		}
		tockTrans.Add(DtTockTransaction(__FILE__, __LINE__, now));
	}
	m_EmpiresPresentLock.unlock();

	DaAtom::Tock(last, now, scripts, tockTrans);
	if(!IsNormal())
		return;

	if(AuShroud::On() && last.IsNewPeriod(now, d_MSecPerMin, Id().GetID() ^ 0x5D0Du))
	{
		if(AuShroud::NoteSystemLevel(Id().GetID(), AuShroud::LevelOfSystem(this)))
			SetModified(NOTIFY_Scene);
		tockTrans.Add(DtTockTransaction(__FILE__, __LINE__, now));
	}

	// Test for conditions that permit this solar system to decay back to a pristine empty state.
	if(last.ElapsedDayTicks(now) > 0)
	{
		// The day has changed.
		if(IsReadyToDecay())
		{
			// Prevent atoms from arriving or respawning here. This must be done immediately so somebody doesn't arrive here
			// before my signal reaches the appropriate handler in the app, who then calls my DecayContents function.
			SetStarFieldFlag(true);
			TickTockRecursive();

			emit SolarSystemReadyToDecay(Id());	// This solar system is ready for decay. Let the manager server do that.
		}
		else if(IsFinal() && HasHengeDestination())
		{
			// This system has been finalized and it has henge dest info in the cache. Create those henge destinations.
			CreateHengeDestinations();
		}
		tockTrans.Add(DtTockTransaction(__FILE__, __LINE__, now));
	}

	// All solar systems must not broadcast this signal at the same time. It creates a huge lag spike.
	if(last.IsNewPeriod(now, EmissionPeriodMs(), Id().GetID()))
	{
		// It is time to emit my warp signature signal, if any.
		m_WarpSignatureLock.lock();
		quint32 w = m_WarpSignature;
		m_WarpSignature = 0;		// Reset warp signature value for fresh accumulation during the next period.
		m_WarpSignatureLock.unlock();
		if(w)
		{
			// Warp drive was engaged in this system within the last hour or two. Emit this as a signal that can be
			// detected by cities in other systems, to reveal the presence of warp drive activity here.
			if(g_Au.m_EnableSystemEmission)
			{
				const DaGalaxy* pg = FindParentGalaxy();
				if(pg)
				{
					AuPoint galaxyLoc;
					GetLocationRelativeToParent(galaxyLoc, pg);
					emit SystemWarpSignature(Id(), w, pg->Galaxy(), (float)galaxyLoc.x, (float)galaxyLoc.y, (float)galaxyLoc.z);
				}
			}
			//qDebug() << "DaSolarSystem::Tock" << Id() << Name() << "emitted" << p
				//<< "detectRange" << (p/DetectionRangeFactor()+1) << "pc" << last.UTC();
		}
		tockTrans.Add(DtTockTransaction(__FILE__, __LINE__, now));
	}
}

// Cost of one unit of the item when the transaction occurs near a station in
// this solar system that is not in orbit around a planet.
quint32 DaSolarSystem::DemandCost(const AuItem& item) const
{
	// Determine solar system wide demand for the commodity.
	quint32 stock = 0;		// Stock of equal or higher quality of idCommodity.
	quint32 people = 0;	// The call picks up solar system wide population.
	quint32 needCount = 0;	// Count needed by all running processes, both manufacturing and construction.
	quint32 produceCount = 0;	// Count produced by all running mfg processes.
	ProcessDemandTally(item, stock, people, needCount, produceCount);
	//qDebug("DaSolarSystem::DemandCost cid %d qual %d qcost %g stock %d pop %d "
			//"need %d prod %d",
			//idCommodity, quality, qualCost, stock, people, needCount, produceCount);

	// The commodity calculates the demand.
	float demand = item.Demand(people, stock, needCount, produceCount);

	// Modify quality cost by demand.
	float cost = item.UnitCost() * demand;

	// Round UP.
	cost = ceilf(cost);
	if(cost < 1)
		cost = 1;

	return (quint32)cost;
}

void DaSolarSystem::ProcessDemandTally(const AuItem& item,
			unsigned int& stock, unsigned int& population, unsigned int& needCount, unsigned int& produceCount) const
{
	DaAtomList subs;
	ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
	{
		DaStar* pAtom = dynamic_cast<DaStar*>(*it);
		if(!pAtom)
			continue;
		pAtom->ProcessDemandTally(item, stock, population, needCount, produceCount);
	}
}

void DaSolarSystem::SensorScan(AuSensorBlipList& blips, const AuPoint& scannerLoc, const AuId& scannerId, quint32 scannerEmpire,
		int scannerDomain, const AuId& scannerWorld,
		float scannerSensorRange, float scannerWeaponRange, int scanContent, const AuId& lockedBlip,
		unordered_map<quint32, POLITICAL_STANCE, AuEmpireIdHash>& stanceCache) const
{
	/*
	// Can't scan wormholes because they don't have unique atom ids.
	for(AuWormholeArray::const_iterator it = m_Wormholes.cbegin();
			it != m_Wormholes.cend(); it++)
	{
		DqSensorBlip cBlip;
		cBlip.m_Id = Id();
		cBlip.m_bySize = 1;
		cBlip.m_eType = ((*it).Polarity() == AuWormhole::Positive) ?
			DqSensorBlip::BLIP_WormholePositive :
			DqSensorBlip::BLIP_WormholeNegative;
		cBlip.SetLocation(t.Project((*it).Location(this)));
		cBlip.m_fValue1 = (*it).ToSystem().GetID();
		aBlips.append(cBlip);
	}
	*/

	// Scan subordinate atoms.
	DaAtom::SensorScan(blips, scannerLoc, scannerId, scannerEmpire, scannerDomain, scannerWorld, scannerSensorRange,
			scannerWeaponRange, scanContent, lockedBlip, stanceCache);
}

double DaSolarSystem::Gravity(double cgDistance) const
{
	const DaStar* star = FindPrimaryStar();
	if(star)
		return star->Gravity(cgDistance);
	return 0;
}

DaVehicle* DaSolarSystem::FindNewVehicle(COMMODITYID vehicleCID, unsigned int empireId)
{
	DaStar* star = FindPrimaryStar();
	if(star)
		return star->FindNewVehicle(vehicleCID, empireId);
	return 0;
}

DaVehicle* DaSolarSystem::FindNewVehicleType(VEHICLE_SPOT_TYPE spotType, unsigned int empireId, COMMODITYID onlyCid)
{
	DaStar* star = FindPrimaryStar();
	if(star)
		return star->FindNewVehicleType(spotType, empireId, onlyCid);
	return 0;
}

DaVehicle* DaSolarSystem::FindNewVehicleType(VEHICLE_SPOT_TYPE spotType, const DaBd* fetcher, COMMODITYID onlyCid)
{
	DaStar* star = FindPrimaryStar();
	if(star)
		return star->FindNewVehicleType(spotType, fetcher, onlyCid);
	return 0;
}

// Repairs all positive wormholes in this solar system.
// Preserves their names and explored status if possible.
// Does not touch wormholes in other solar systems, leaving other-ends of wormholes to be cleaned up by their
// own parent solar systems if they are left disconnected.
// 'notifyDb' is passed to SetModified calls to signal updates to the database.
// If 'notifyDb' is true, all systems in this sector and the 3x3x3 cube of neighboring sectors must be listed in 'systems'.
// 'notifyDb' is false when fixing positive wormholes in starfield-only perimeter sectors, in preparation for fixing negative
// wormholes in the sectors adjacent to those starfield-only sectors.
void DaSolarSystem::RepairPositiveWormholes(const DqAtomLocArray& systems, bool notifyDb)
{
	// posStarDistance can be 0 if this system has no stars yet.
	float posStarDistance = 0;
	DaStar* ps = FindPrimaryStarNotBlackHole();
	if(ps)
		posStarDistance = ps->Radius() * 2.f;

	// Verify that my positive wormholes connect to the closest systems.
	AuPoint myloc = Location();	// My location relative to my parent sector.
	AuIdList posDest;			// Systems with valid positive wormholes going to them, and this system.
	posDest.append(Id());		// Include myself so I'll be skipped in the closest system search.
	for(int pworms = PositiveWormholes(); pworms; pworms--)
	{
		// Locate the closest other system.
		DqAtomLocArray::const_iterator besti = systems.cend();
		double bestDist2 = -1;
		for(DqAtomLocArray::const_iterator si = systems.cbegin(); si != systems.cend(); si++)
		{
			if(posDest.contains((*si).m_pA->Id()))
				continue;		// Skip myself and the systems we've already found.

			// Wormholes have a limit to the distance they can connect. This limit is a sector-sized cube centered on the "from 
			// system", where each face is 5 sectors away from the "from system". This limit is integral to the wormhole algorithm
			// so that wormholes don't change as nu sectors are discovered.
			if(fabs((*si).m_fLocation.x - myloc.x) >= 5 || fabs((*si).m_fLocation.y - myloc.y) >= 5 ||
					fabs((*si).m_fLocation.z - myloc.z) >= 5)
				continue;		// Skip other system that is outside of the range box.

			double dist2 = (*si).m_fLocation.Distance2(myloc);	// Distance squared from the other system to my system.
			if(bestDist2 == -1 || dist2 < bestDist2)
			{
				besti = si;
				bestDist2 = dist2;
			}
		}
		if(besti == systems.cend())
			continue;	// Did not find a close other system to connect with. This can happen in void areas.
		DaSolarSystem* system = dynamic_cast<DaSolarSystem*>((*besti).m_pA);
		if(!system)
			continue;	// System is not a system? Not likely.

		// Found the next closest nearby solar system, possibly in a neighboring sector.
		posDest.append(system->Id());	// Skip the system next time through so we'll find the next closest system.

		// Check to see if we currently have a positive wormhole going to that system.
		AuPoint vToThere = (*besti).m_fLocation - myloc;
		bool foundPos = false;
		m_WormholesLock.lockForWrite();
		AuWormholeArray::iterator pwi = m_Wormholes.begin();
		while(pwi != m_Wormholes.end())
		{
			if((*pwi).Polarity() == AuWormhole::Positive && system->Is((*pwi).ToSystem()))
			{
				// Found a positive wormhole to the system. Insure the data is valid.
				if(!foundPos)
				{
					// This is the first positive wormhole to the destination system.
					foundPos = true;
					if((*pwi).Repair(vToThere, posStarDistance, Rotation()))
					{
						if(notifyDb)
							m_WormholesFinalized = true;
						SetModified(notifyDb?NOTIFY_All:NOTIFY_Scene);
						//if(notifyDb)	// Only the ones that notify the database are important.
							//qDebug() << "DaSolarSystem::RepairPositiveWormholes" << Id() << Name() << "notifyDb" << notifyDb
								//<< "repaired positive wormhole to" << system->Id() << system->Name();
					}
					pwi++;
				}
				else
				{
					// We already found a positive wormhole to the system. This must be an extra one. Remove it.
					pwi = m_Wormholes.erase(pwi);
					if(notifyDb)
						m_WormholesFinalized = true;
					SetModified(notifyDb?NOTIFY_All:NOTIFY_Scene);
					//if(notifyDb)	// Only the ones that notify the database are important.
						//qDebug() << "DaSolarSystem::RepairPositiveWormholes" << Id() << Name() << "notifyDb" << notifyDb
							//<< "removed excess positive wormhole to" << system->Id() << system->Name();
				}
			}
			else
				pwi++;
		}
		m_WormholesLock.unlock();
		if(!foundPos)
		{
			// There is no positive wormhole to the system. Create one.
			AddWormholeConnection(system->Id(), vToThere, AuWormhole::Positive);
			if(notifyDb)
				m_WormholesFinalized = true;
			SetModified(notifyDb?NOTIFY_All:NOTIFY_Scene);
			//if(notifyDb)	// Only the ones that notify the database are important.
				//qDebug() << "DaSolarSystem::RepairPositiveWormholes" << Id() << Name() << "notifyDb" << notifyDb
					//<< "added missing positive wormhole to" << system->Id() << system->Name();
		}
	}

	// Remove remaining positive wormholes that don't belong here, if any.
	m_WormholesLock.lockForWrite();
	AuWormholeArray::iterator wi = m_Wormholes.begin();
	while(wi != m_Wormholes.end())
	{
		// We only care about our positive wormholes.
		if((*wi).Polarity() != AuWormhole::Positive)
		{
			// Skip non-positive wormholes.
			wi++;
			continue;
		}

		// If the wormhole destination is already in the posDest list it's ok. We've already fixed it and insured there are no
		// duplicate positive wormholes to that system.
		if(posDest.contains((*wi).ToSystem()))
		{
			// Skip wormholes that we want to keep.
			wi++;
			continue;
		}

		// Found a positive wormhole that should not be here.
		AuId toId = (*wi).ToSystem();
		wi = m_Wormholes.erase(wi);
		if(notifyDb)
			m_WormholesFinalized = true;
		SetModified(notifyDb?NOTIFY_All:NOTIFY_Scene);
		//if(notifyDb)	// Only the ones that notify the database are important.
			//qDebug() << "DaSolarSystem::RepairPositiveWormholes" << Id() << Name() << "notifyDb" << notifyDb
				//<< "removed unwanted positive wormhole to" << toId;
	}
	m_WormholesLock.unlock();
}

// Repairs all negative wormholes in this solar system.
// Preserves their names and explored status if possible.
// Does not touch wormholes in other solar systems, leaving other-ends of wormholes to be cleaned up by their
// own parent solar systems if they are left disconnected.
// Requires that all systems in this sector and the 3x3x3 cube of neighboring sectors be listed in 'systems'.
// NOTE: RepairPositiveWormholes must be called on all 'systems' before calling RepairNegativeWormholes.
void DaSolarSystem::RepairNegativeWormholes(const DqAtomLocArray& systems, bool notifyDb)
{
	// negStarDistance can be 0 if this system has no stars yet.
	float negStarDistance = 0;
	DaStar* ps = FindPrimaryStarNotBlackHole();
	if(ps)
		negStarDistance = ps->Radius() * 2.f * 1.1f;

	// Look through all systems for positive wormholes that are connected to this solar system.
	AuPoint myloc = Location();	// My location relative to my parent sector.
	AuIdList negDest;			// Systems with valid negative wormholes going to them.
	for(DqAtomLocArray::const_iterator si = systems.cbegin(); si != systems.cend(); si++)
	{
		const DaSolarSystem* system = dynamic_cast<const DaSolarSystem*>((*si).m_pA);
		if(!system)
			continue;	// System isn't a system? Not likely.

		// Check the system's wormholes to see if any positive wormholes connect to this system.
		system->m_WormholesLock.lockForRead();
		for(AuWormholeArray::const_iterator pwi = system->m_Wormholes.cbegin(); pwi != system->m_Wormholes.cend(); pwi++)
		{
			if((*pwi).Polarity() != AuWormhole::Positive)
				continue;
			if(!Is((*pwi).ToSystem()))
				continue;

			// Found a nearby solar system with a positive wormhole to this system, possibly in a neighboring sector.
			negDest.append(system->Id());

			// Check to see if we currently have a negative wormhole going to that system.
			AuPoint vToThere = (*si).m_fLocation - myloc;
			bool foundNeg = false;
			m_WormholesLock.lockForWrite();
			AuWormholeArray::iterator nwi = m_Wormholes.begin();
			while(nwi != m_Wormholes.end())
			{
				if((*nwi).Polarity() == AuWormhole::Negative && system->Is((*nwi).ToSystem()))
				{
					// Found a negative wormhole to the system. Insure the data is valid.
					if(!foundNeg)
					{
						// This is the first negative wormhole to the destination system.
						foundNeg = true;
						if((*nwi).Repair(vToThere, negStarDistance, Rotation()))
						{
							if(notifyDb)
								m_WormholesFinalized = true;
							SetModified(notifyDb?NOTIFY_All:NOTIFY_Scene);
							//if(notifyDb)	// Only the ones that notify the database are important.
								//qDebug() << "DaSolarSystem::RepairNegativeWormholes" << Id() << Name() << "notifyDb" << notifyDb
									//<< "repaired negative wormhole to" << system->Id() << system->Name();
						}
						nwi++;
					}
					else
					{
						// We already found a negative wormhole to the system. This must be an extra one. Remove it.
						nwi = m_Wormholes.erase(nwi);
						if(notifyDb)
							m_WormholesFinalized = true;
						SetModified(notifyDb?NOTIFY_All:NOTIFY_Scene);
						//if(notifyDb)	// Only the ones that notify the database are important.
							//qDebug() << "DaSolarSystem::RepairNegativeWormholes" << Id() << Name() << "notifyDb" << notifyDb
								//<< "removed excess negative wormhole to" << system->Id() << system->Name();
					}
				}
				else
					nwi++;
			}
			m_WormholesLock.unlock();
			if(!foundNeg)
			{
				// There is no negative wormhole to the system. Create one.
				AddWormholeConnection(system->Id(), vToThere, AuWormhole::Negative);
				if(notifyDb)
					m_WormholesFinalized = true;
				SetModified(notifyDb?NOTIFY_All:NOTIFY_Scene);
				//if(notifyDb)	// Only the ones that notify the database are important.
					//qDebug() << "DaSolarSystem::RepairNegativeWormholes" << Id() << Name() << "notifyDb" << notifyDb
						//<< "added missing negative wormhole to" << system->Id() << system->Name();
			}
		}
		system->m_WormholesLock.unlock();
	}

	// Remove remaining negative wormholes that don't belong here, if any.
	m_WormholesLock.lockForWrite();
	AuWormholeArray::iterator wi = m_Wormholes.begin();
	while(wi != m_Wormholes.end())
	{
		// We only care about our negative wormholes.
		if((*wi).Polarity() != AuWormhole::Negative)
		{
			// Skip non-negative wormholes.
			wi++;
			continue;
		}

		// If the wormhole destination is in the negDest list it's ok. We've already fixed it and insured there are no
		// duplicate negative wormholes to that system.
		if(negDest.contains((*wi).ToSystem()))
		{
			// Skip wormholes that we want to keep.
			wi++;
			continue;
		}

		// Found a negative wormhole that should not be here.
		AuId toId = (*wi).ToSystem();
		wi = m_Wormholes.erase(wi);
		if(notifyDb)
			m_WormholesFinalized = true;
		SetModified(notifyDb?NOTIFY_All:NOTIFY_Scene);
		//if(notifyDb)	// Only the ones that notify the database are important.
			//qDebug() << "DaSolarSystem::RepairNegativeWormholes" << Id() << Name() << "notifyDb" << notifyDb
				//<< "removed unwanted negative wormhole to" << toId;
	}
	m_WormholesLock.unlock();
}

// ::Agent Teleport ArenaGoTo InviteTeleport AcceptTeleport
void DaSolarSystem::AdminGoTo(DaAtom* moveAtom, DaAtom* destAtom)
{
	Q_ASSERT(moveAtom);
	Q_ASSERT(destAtom);

	// This has been repurposed to move people who accept invitations to teleport from other avatars.
	// This has been repurposed to move people into arenas.
	DaPerson* movePerson = dynamic_cast<DaPerson*>(moveAtom);
	DaArena* destArena = dynamic_cast<DaArena*>(destAtom);
	if(movePerson && destArena)
	{
		// Put the moving person at the perimeter of the field.
		AuMatrix4x4 t;
		if(movePerson->ArenaTeam() == DgEmpire::ArenaTeam1Id())
			t.Translate((c_ArenaRingRadius+c_ArenaBoundsRadius)/2, 0, 0);
		else if(movePerson->ArenaTeam() == DgEmpire::ArenaTeam2Id())
			t.Translate(-(c_ArenaRingRadius+c_ArenaBoundsRadius)/2, 0, 0);
		else
			t.Translate(0, 0, (c_ArenaRingRadius+c_ArenaBoundsRadius)/2);
		movePerson->ForcePosStop(AuAtomPos(destArena->Id(), t));
		movePerson->SetModified();
		return;
	}

	DaCreature* moveCreature = dynamic_cast<DaCreature*>(moveAtom);
	DaVessel* moveShip = dynamic_cast<DaVessel*>(moveAtom);
	DaVehicle* moveVehicle = dynamic_cast<DaVehicle*>(moveAtom);
	if(moveCreature || moveShip || moveVehicle)
	{
		DaCreature* destCreature = dynamic_cast<DaCreature*>(destAtom);
		DaCapsule* destCapsule = dynamic_cast<DaCapsule*>(destAtom);
		DaVehicle* destVehicle = dynamic_cast<DaVehicle*>(destAtom);
		DaStar* destStar = dynamic_cast<DaStar*>(destAtom);
		if(destAtom == this)
			destStar = FindPrimaryStarNotBlackHole();	// Destination is the primary star instead of this solar system itself.

		// Check for destination creature that is in a vehicle. Change destination to vehicle in that case.
		if(destCreature)
		{
			DaVehicle* vehicle = dynamic_cast<DaVehicle*>(destCreature->Parent());
			if(vehicle)
			{
				// Destination creature is aboard a vehicle.
					// The dest vehicle must have an empty seat or MountVehicle will fail, leaving the agent in limbo.
				destVehicle = vehicle;
				AuPoint seatLoc;
				AuPose seatPose;
				if(destVehicle->FindEmptySeat(seatLoc, seatPose) >= 0)
					destCreature = 0;	// Use destVehicle logic vs destCreature logic.
			}
		}

		//qDebug() << "DaSolarSystem::AdminGoTo" << Id() << Name() << "moveAtom" << moveAtom->Id() << moveAtom->Name()
			//<< "destAtom" << destAtom->Id() << destAtom->Name();

		// Insure atom is not the parent of the destination atom. This happens when teleporting a person with their parent
		// ship/vehicle/animal to a person who is aboard that same ship/vehicle/animal. It might also happen if a person tried
		// to teleport to someone they were carrying piggyback.
		if(moveAtom->FindIdRecursive(destAtom->Id()))
			return;

		// Insure this solar system is not dormant.
		SetLastPersonVisited();

		// Destination atom is a creature or city.

		// The kind of atom that is moving and the kind of destination atom determine how the move works.
		DaWorld* destPlanet = destAtom->FindParentPlanetInEnv();
		if(moveCreature)
		{
			// A creature is moving, probably a person or their mount.
			moveCreature->ExitConsole();						// In case they were in a table game.
			moveCreature->SetVehicleSeatIndex(0);				// Clear this for creature that moved from vehicle.
			if(destCreature)
			{
				// Find top-most destination creature.
				while(dynamic_cast<DaCreature*>(destCreature->Parent()))
					destCreature = dynamic_cast<DaCreature*>(destCreature->Parent());
				if(destCreature->InDesignEnvironment())
				{
					// Destination creature thinks it is in a design environment.
					DaPerson* movePerson = dynamic_cast<DaPerson*>(moveCreature);
					if(movePerson)
					{
						DaDesignBase* pde = destCreature->FindParentDesignBaseInEnv();
						if(pde)
						{
							// The destination creature really is in a design environment instance.
							// Put the moving person at the same location as the top-most destination creature in the design
							// environment. The destination creature should be a person since we don't let animals in here.
							moveCreature->ForcePosStop(AuAtomPos(destCreature->ParentId(), destCreature->Transform()));

							// Insure there is a design plane present for the admin who just moved into the design studio.
							pde->InitDesignPlane(movePerson->Id());
						}
						else
						{
							// Put the moving creature at the same location as the top-most destination creature.
							moveCreature->ForcePosStop(AuAtomPos(destCreature->ParentId(), destCreature->Transform()));
						}
					}
					else
					{
						// Animals aren't allowed in the design environment.
						// Place the creature subordinate to the terrain instead of in the design environment.
						DaWorld* ter = destCreature->FindParentPlanetInEnv();
						AuMatrix4x4 t;
						destCreature->GetTransformRelativeToParent(t, ter);
						moveCreature->ForcePosStop(AuAtomPos(ter->Id(), t));
					}
				}
				else
				{
					// Put the moving creature at the same location as the top-most destination creature.
					moveCreature->ForcePosStop(AuAtomPos(destCreature->ParentId(), destCreature->Transform()));

					// Mount the destination creature. This is very helpful when the creature is moving, especially when flying.
					DaPerson* movePerson = dynamic_cast<DaPerson*>(moveCreature);
					if(movePerson && movePerson->IsOnLineAsAgent())
						movePerson->ForceMountCreature(destCreature);
				}
			}
			else if(destCapsule)
			{
				// Destination is a ship and a creature is moving. Find a place to beam aboard.
				// If no void loc is found, the origin of the ship will suffice. The moving atom will figure it out from there.
				AuPoint voidLoc;
				destCapsule->TransporterVoidLocation(voidLoc);
				AuMatrix4x4 t;
				t.Translate(voidLoc);
				moveCreature->ForcePosStop(AuAtomPos(destCapsule->Id(), t));
			}
			else if(destVehicle)
			{
				// Destination is a vehicle and a creature is moving. Find an empty seat if possible.
				moveCreature->ForceMountVehicle(destVehicle);
			}
			else if(destStar)
			{
				// Put the moving creature above the star, just outside its radius.
				// We also end up here if the destination is this solar system.
				AuMatrix4x4 t;
				t.Translate(0, 0, destStar->AtmosphereRadius() + ParkAltAboveSun());
				moveCreature->ForcePosStop(AuAtomPos(destStar->Id(), t));
			}
			else if(destPlanet)
			{
				// Put the moving creature on the surface.
				AuPoint loc = destPlanet->RandomAvatarLocation();
				double cg = destPlanet->CGAltitude(loc);
				destPlanet->ElevateLoc(loc, cg + moveCreature->GroundHeightAboveCG());
				AuMatrix4x4 t;
				t.Translate(loc);
				moveCreature->ForcePosStop(AuAtomPos(destPlanet->Id(), t));
			}
			else if(destAtom == this)
			{
				// Destination is this system and no star was found.
				AuMatrix4x4 t;
				moveCreature->ForcePosStop(AuAtomPos(destAtom->Id(), t));
			}
			else
			{
				// Put the moving creature at the destination atom's location.
				moveCreature->ForcePosStop(AuAtomPos(destAtom->ParentId(), destAtom->Transform()));
			}

			// Agent always arrives invisible and invincible.
			DaPerson* movePerson = dynamic_cast<DaPerson*>(moveCreature);
			if(movePerson && movePerson->IsOnLineAsAgent())
				movePerson->m_AgentBits |= (AGENT_Invisible|AGENT_Invincible);

			if(destVehicle || (destCreature && moveCreature->Parent() == destCreature))
				moveCreature->SetAtRest();
			else
			{
				moveCreature->ForceVector(AuPoint(0,0));
				moveCreature->Stand();
			}
			moveCreature->SetModified();

			// Mark this system as explored by the empire who owns the creature.
			ExploredBy(moveCreature->EmpireId());
		}
		else if(moveShip)
		{
			// A spacecraft is moving.
			if(destPlanet)
			{
				// Destination atom is at a planet. Put the ship in orbit over the destination atom.
				AuPoint spawnAt;
				if(destPlanet != destAtom)
					destAtom->GetLocationRelativeToParent(spawnAt, destPlanet);	// Destination atom is at the destination planet.
				else
					spawnAt = AuPoint(1,0);										// Destination atom IS the destination planet.

				const double orbitAlt = destPlanet->AtmosphereRadius() + ParkAltAboveAtm();
				spawnAt = destPlanet->FindOrbitSpawnLoc(spawnAt, moveShip->Id(), moveShip->RoughRadius(), orbitAlt, true);
				AuPoint downVec(destPlanet->GravityDir(spawnAt));

				// Position the spacecraft in orbit.
				AuMatrix4x4 t;
				t.Translate(spawnAt);

				// Align with up, according to ship orbit policies.
				switch(moveShip->PilotUpPolicy())
				{
				case UpAwayFromGravity:
					t *= AuPoint(0,0,1).GetAlignmentTransform(-downVec);
					break;
				case UpTowardGravity:
					t *= AuPoint(0,0,1).GetAlignmentTransform(downVec);
					break;
				case PortTowardGravity:
					t *= AuPoint(0,0,1).GetAlignmentTransform(-downVec);	// Orient so down is toward the planet.
					t.RotateY(-PI/2);										// Roll port side down.
					break;
				case StarboardTowardGravity:
					t *= AuPoint(0,0,1).GetAlignmentTransform(-downVec);	// Orient so down is toward the planet.
					t.RotateY(PI/2);										// Roll starboard side down.
					break;
				case PILOT_UP_POLICY_Count:
					break;
				}
				moveShip->ForcePosStop(AuAtomPos(destPlanet->Id(), t));
			}
			else if(destStar)
			{
				// Put the moving ship above the star, just outside its radius.
				// We also end up here if the destination IS this solar system.
				AuMatrix4x4 t;
				if(destAtom == this)
				{
					// The system is the destination. Let's act like we just arrived from deep space.
					if(IsCoreBlackHole())
						t.Translate(0, 0, FeetPerSolarSystem());	// Enter core black hole system from the farthest outskirts.
					else
						t.Translate(0, 0, ActualRadius());			// Enter regular systems from the actual outskirts.
				}
				else
					t.Translate(0, 0, destStar->AtmosphereRadius() + ParkAltAboveSun());	// Sun is the destination.
				moveShip->ForcePosStop(AuAtomPos(destStar->Id(), t));
			}
			else if(destAtom == this)
			{
				// Destination is this system and no star was found.
				AuMatrix4x4 t;
				moveShip->ForcePosStop(AuAtomPos(destAtom->Id(), t));
			}
			else
			{
				// Destination atom is not at a planet and is not a planet, star or this solar system; it must be in this solar
				// system somewhere.
				double dist = moveShip->RoughRadius();
				if(destCapsule)
					dist += destCapsule->RoughRadius();
				dist += 100*FeetPerMeter();
				DaSolarSystem* destSystem = destAtom->FindParentSolarSystem();
				Q_ASSERT(destSystem);
				AuMatrix4x4 t = destAtom->EnvTransform();
				t.Translate(0,-dist,0);											// Directly behind the target.
				moveShip->ForcePosMove(AuAtomPos(destSystem->Id(), t), destAtom->Vector());	// Match movement vector of other atom.
			}
			moveShip->MissionSetActive(false);					// Deactivate the mission on arrival.
			moveShip->SetInMotion();
			moveShip->SetModified();
			moveShip->TickTockRecursive();

			// Mark this system as explored by the empire who owns the spacecraft.
			ExploredBy(moveShip->EmpireId());
		}
		else //if(moveVehicle)
		{
			// A vehicle is moving.
			if(destCreature)
			{
				// Destination is a creature.
				if(destCreature->InDesignEnvironment())
				{
					// Place the vehicle subordinate to the terrain.
					DaWorld* ter = destCreature->FindParentPlanetInEnv();
					AuMatrix4x4 t;
					destCreature->GetTransformRelativeToParent(t, ter);
					moveVehicle->ForcePosStop(AuAtomPos(ter->Id(), t));
				}
				else if(destCreature->IsInSpacecraft())
				{
					// Place the vehicle at a safe distance from the top-most spacecraft in the tree.
					DaVessel* ship = destCreature->FindParentVesselInEnv();
					while(ship->IsInSpacecraft())
						ship = ship->FindParentVesselInEnv();
					AuMatrix4x4 t = ship->Transform();
					t.Translate(0, -(ship->Length()/2 + 100), 0);	// Directly behind the target.
					moveVehicle->ForcePosMove(AuAtomPos(ship->ParentId(), t), ship->Vector());	// Match vector of other spacecraft.
				}
				else if(destCreature->IsInVehicle())
				{
					// Place the vehicle at a safe distance from the destination creature's vehicle.
					DaVehicle* vehicle = dynamic_cast<DaVehicle*>(destCreature->Parent());
					AuMatrix4x4 t = vehicle->Transform();
					t.Translate(0, -200, 0);	// Directly behind the target.
					moveVehicle->ForcePosMove(AuAtomPos(vehicle->ParentId(), t), vehicle->Vector());	// Match vector of vehicle.
				}
				else
				{
					// Place the vehicle at a safe distance from the top-most creature in the tree; the destination atom could
					// be riding another creature.
					while(dynamic_cast<DaCreature*>(destCreature->Parent()))
						destCreature = dynamic_cast<DaCreature*>(destCreature->Parent());
					AuMatrix4x4 t = destCreature->Transform();
					t.Translate(0, -100, 0);	// Directly behind the target.
					moveVehicle->ForcePosStop(AuAtomPos(destCreature->ParentId(), t));
				}
			}
			else if(destStar)
			{
				// Put the moving vehicle above the star, just outside its radius.
				// We also end up here if the destination at is this solar system.
				AuMatrix4x4 t;
				t.Translate(0, 0, destStar->AtmosphereRadius() + ParkAltAboveSun());
				moveVehicle->ForcePosStop(AuAtomPos(destStar->Id(), t));
			}
			else if(destAtom == this)
			{
				// Destination is this system and no star was found.
				AuMatrix4x4 t;
				moveVehicle->ForcePosStop(AuAtomPos(destAtom->Id(), t));
			}
			else
			{
				// Put the moving vehicle near the destination atom.
				AuMatrix4x4 t = destAtom->Transform();
				t.Translate(0, -100, 0);	// Directly behind the target.
				moveVehicle->ForcePosStop(AuAtomPos(destAtom->ParentId(), t));
			}
			moveVehicle->SetModified();

			// Mark this system as explored by the empire who owns the vehicle.
			ExploredBy(moveVehicle->EmpireId());
		}
	}
	else
	{
		qWarning("DaSolarSystem::AdminGoTo moveAtom %d %s is not a creature, ship, or vehicle!",
				moveAtom->Id().GetID(), (const char*)moveAtom->Name().toLatin1());
	}
}

bool DaSolarSystem::HasRingworld() const
{
	const DaStar* primaryStar = FindPrimaryStar();
	if(!primaryStar)
		return false;

	if(primaryStar->IsRingworldStar())
		return true;

	DaAtomList subs;
	primaryStar->ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
	{
		const DaStar* companionStar = dynamic_cast<const DaStar*>(*it);
		if(!companionStar)
			continue;
		if(companionStar->IsRingworldStar())
			return true;
	}
	return false;
}

// A solar system with no cities or players is ready for decay one week after it was last visited by a human player or AI officer.
bool DaSolarSystem::IsReadyToDecay() const
{
	// Ringworld solar systems do not decay, for henge gates.
	if(HasRingworld())
	{
		//qDebug() << "DaSolarSystem::IsReadyToDecay" << *this << "no because ringworld present.";
		return false;
	}

	// Land solar systems do not decay.
	// Active time is reset once per day by avatars who have designated this system as their land and whose account is active.
	m_LastAvatarAccountActiveLock.lock();
	bool v = !m_LastAvatarAccountActive.IsNull() && m_LastAvatarAccountActive.ElapsedDay() < 3;	// true = protected
	m_LastAvatarAccountActiveLock.unlock();
	if(v)
	{
		//qDebug() << "DaSolarSystem::IsReadyToDecay" << *this << "no because avatar account active in past 3 days.";
		return false;
	}

	// Last visited time is set as soon as a person or spacecraft enters this system.
	// Officers update it once per minute.
	// People update it during their scene sync.
	m_LastOfficerVisitLock.lockForRead();
	v = m_LastOfficerVisit.IsNull() || m_LastOfficerVisit.ElapsedDay() >= 7;
	m_LastOfficerVisitLock.unlock();
	if(v)
	{
		// No officer has visited in the past week.
		AuTime t = LastPersonVisited();
		if((t.IsNull() || t.ElapsedDay() >= 7) && !FindPersonRecursive())
		{
			// One week has passed since this system was last visited.
			// If there are no buildings or cities, this system can decay completely.
			DaAtomList bdsOrCities;
			FindBdRecursive(bdsOrCities);
			if(bdsOrCities.isEmpty())
			{
				//qDebug() << "DaSolarSystem::IsReadyToDecay" << *this << "yes.";
				return true;		// This solar system is ready for decay. Let the manager server do that.
			}
			//else
				//qDebug() << "DaSolarSystem::IsReadyToDecay" << *this << "no because buildings are here.";
		}
		//else
			//qDebug() << "DaSolarSystem::IsReadyToDecay" << *this << "no because person present or visited online in past week.";
	}
	//else
		//qDebug() << "DaSolarSystem::IsReadyToDecay" << *this << "no because officer visited in past week.";
	return false;
}

void DaSolarSystem::DecayContents()
{
	//Q_ASSERT(g_Au.IsSceneWorker());	// This is only called on the worker server.
	SetStarFieldFlag(true);				// Prevent atoms from arriving or respawning here.
	TickTockRecursive();

	// Clear the remaining system contents.
	if(HasSubatoms())
	{
		// Take all player characters out of this solar system.
		// Move them to be subordinate to the galaxy so they can respawn somewhere in that galaxy.
		// NOTE: Write access to parent atoms of this solar system is thread safe because this function is only called when the
		//       root atom is locked for write. See AuSceneServerApp::SolarSystemReadyToDecay.
		DaGalaxy* galaxy = FindParentGalaxy();
		if(galaxy)
		{
			DaAtomList people;
			FindLivePeopleRecursive(people);
			while(!people.isEmpty())
			{
				DaPerson* person = dynamic_cast<DaPerson*>(people.takeFirst());
				if(person)
				{
					person->ForcePosStop(AuAtomPos(galaxy->Id(), AuMatrix4x4()));
					person->Respawn(false);
				}
			}
		}

		// Kill off the remaining subatoms of this solar system. This signals the database to delete their records.
		KillSubatoms();

		// Delete the actual atoms; this system's contents will not be Ticked or Tocked again as it is now starfield only.
		TrashSubatoms();
	}
}

// Returns true if any units are present that 'empireId' considers to be an enemy.
bool DaSolarSystem::IsEnemyEmpirePresent(quint32 empireId) const
{
	list<quint32> empires;
	m_EmpiresPresentLock.lockForRead();
	for(unordered_map<quint32, AuElapsedTimer>::const_iterator epi = m_EmpiresPresent.begin(); epi != m_EmpiresPresent.end(); epi++)
		empires.insert(empires.end(), (*epi).first);
	m_EmpiresPresentLock.unlock();

	for(list<quint32>::const_iterator ei = empires.begin(); ei != empires.end(); ei++)
		if(PoliticalStance(empireId, *ei) == POL_Enemy)
			return true;		// A unit or city of an enemy empire is present.
	return false;				// No units from enemy empires present.
}

// Returns true if any units are present that 'empireId' considers to be an enemy.
bool DaSolarSystem::IsNeutralEmpirePresent(quint32 empireId) const
{
	list<quint32> empires;
	m_EmpiresPresentLock.lockForRead();
	for(unordered_map<quint32, AuElapsedTimer>::const_iterator epi = m_EmpiresPresent.begin(); epi != m_EmpiresPresent.end(); epi++)
		empires.insert(empires.end(), (*epi).first);
	m_EmpiresPresentLock.unlock();

	for(list<quint32>::const_iterator ei = empires.begin(); ei != empires.end(); ei++)
		if(PoliticalStance(empireId, *ei) == POL_Neutral)
			return true;		// A unit or city of a neutral empire is present.
	return false;				// No units from enemy empires present.
}

// 'victim' is the ship that triggered this encounter.
int DaSolarSystem::PirateEncounter(DaVessel* victim, bool agentTriggered)
{
	// Probability of an encounter is directly affected by the ubiquity of pirate empires in this galaxy.
	// When all pirate empires are ready, ubiquity in all galaxies ranges from 28 to 57.
	const DgData& gd = g_Au.LockDataForRead();
	float pirateUbiquity = gd.PirateUbiquity(victim->Galaxy());
	g_Au.UnlockData();
	if(!pirateUbiquity)
	{
		if(agentTriggered)
			qDebug() << "DaSolarSystem::PirateEncounter" << *this << "victim" << *victim << "in" << GalaxyName(victim->Galaxy())
				<< "no pirate empires ready";
		return -1;				// No pirates in this galaxy that are ready for encounters.
	}
	pirateUbiquity /= 10.f;	// 2.8 to 5.7 when all pirate empires are ready.

	// Pirates appear more frequently in areas explored by a lot of people.
	m_ExploredByLock.lockForRead();
	float exploredByFactor = 1.f + (float)m_ExploredBy.size()/10.f;
	m_ExploredByLock.unlock();
	float probEncounter = ceilf(exploredByFactor * pirateUbiquity);	// 0 to 100 % probability of a pirate encounter this time.

	// Probability of a pirate encounter increases a lot when a pirate base is in this system.
	quint32 empireId;
	if(HasPirateBase(empireId))
		probEncounter += 50;

	// Probability of a pirate encounter increases with time.
	m_LastPirateLock.lockForRead();
	bool v = m_LastPirateShip.isValid();
	int lastPirateMins = m_LastPirateShip.ElapsedMin();			// Minutes since the last pirate ship was in this system.
	m_LastPirateLock.unlock();
	if(v)
	{
		// System had pirates since the system was loaded on this particular server. Last pirate time is not stored in db.
		probEncounter += (float)lastPirateMins / 60.f;			// Increase probability by 1% per hour.
		if(agentTriggered)
			qDebug() << "DaSolarSystem::PirateEncounter" << *this << "victim" << *victim << "in" << GalaxyName(victim->Galaxy())
				<< "ubiq" << pirateUbiquity << "explo" << exploredByFactor << "hasBase" << (empireId?true:false)
				<< "lastMins" << lastPirateMins << "prob" << probEncounter;
	}
	else
	{
		if(agentTriggered)
			qDebug() << "DaSolarSystem::PirateEncounter" << *this << "victim" << *victim << "in" << GalaxyName(victim->Galaxy())
				<< "ubiq" << pirateUbiquity << "explo" << exploredByFactor << "hasBase" << (empireId?true:false)
				<< "prob" << probEncounter;
	}

	if(!agentTriggered)
	{
		// Encounter was not triggered by an agent so roll dice to see if it happens.
		if(probEncounter <= 0)
			return -2;											// No possibility of a pirate encounter this time.
		if(probEncounter < 100 && g_Au.Dice().Roll(1,100) > (int)probEncounter)
			return 1000+probEncounter;							// No pirate encounter this time.
	}

	// This call can trigger the manager server to spawn a pirate base in this sector.
	return PirateEncounterBase(victim, agentTriggered);
}

double DaSolarSystem::VekTarRadiusFraction(const AuPoint& sectorLoc)
{
	quint32 h = (quint32)(qint32)sectorLoc.x * 73856093u ^ (quint32)(qint32)sectorLoc.y * 19349663u ^
			(quint32)(qint32)sectorLoc.z * 83492791u;
	h = (h ^ (h >> 13)) * 1274126177u;
	h ^= h >> 16;
	double jitter = ((double)(h % 2001) / 1000.0 - 1.0) * .03;
	return sectorLoc.Length() / DaGalaxy::Radius(ShoresOfHazeron) + jitter;
}

const int* DaSolarSystem::VekTarBreakpoints()
{
	static int s_Breaks[VEKTAR_TierCount - 1] = { 12, 25, 45, 75 };
	static const bool s_Custom = VekTarRoster::ParseBreakpoints(qgetenv("AU_VEKTAR_BREAKPOINTS").constData(), s_Breaks);
	Q_UNUSED(s_Custom);
	return s_Breaks;
}

int DaSolarSystem::VekTarTier(const AuPoint& sectorLoc)
{
	return VekTarRoster::Tier(VekTarRadiusFraction(sectorLoc), VekTarBreakpoints());
}

DaSolarSystem::VEKTAR_ZONE DaSolarSystem::VekTarZoneOfTier(int tier)
{
	if(tier <= VEKTAR_TierInnerCore)
		return VEKTAR_ZoneCore;
	return (VEKTAR_ZONE)(tier - 1);
}

DaSolarSystem::VEKTAR_ZONE DaSolarSystem::VekTarZone(const AuPoint& sectorLoc)
{
	return VekTarZoneOfTier(VekTarTier(sectorLoc));
}

float DaSolarSystem::VekTarEncounterChance(VEKTAR_ZONE zone)
{
	switch(zone)
	{
	case VEKTAR_ZoneCore:
		return 45.f;
	case VEKTAR_ZoneBand:
		return 3.f;
	case VEKTAR_ZoneOuter:
		return 1.5f;
	case VEKTAR_ZoneRim:
	default:
		return .5f;
	}
}

QString DaSolarSystem::VekTarDesignation()
{
	static const char* syllables[] = { "Kzir", "Vrash", "Tzek", "Ghol", "Xith", "Skarr", "Ilk", "Zhaal", "Krix", "Mor", "Vex",
			"Thraak" };
	int count = sizeof(syllables) / sizeof(syllables[0]);
	return QString("%1-%2").arg(syllables[g_Au.Dice().Roll(1, count, -1)]).arg(g_Au.Dice().Roll(1, 999));
}

QString DaSolarSystem::VekTarShipTitle(int type)
{
	switch(type)
	{
	case VEKTAR_Raider:
		return tr("Buzzer");
	case VEKTAR_Mote:
		return tr("Mote");
	case VEKTAR_Lancer:
		return tr("Lancer");
	case VEKTAR_Gunship:
		return tr("Gunship");
	case VEKTAR_Carrier:
		return tr("Carrier");
	case VEKTAR_Battleship:
		return tr("Battleship");
	case VEKTAR_Dreadnought:
		return tr("Dreadnought");
	default:
		return tr("Unknown Ship");
	}
}

void DaSolarSystem::VekTarRosterIds(quint32* ids, QString* empire)
{
	AuScPref prefs[AuScPrefs::SCROLE_Count];
	const DgData& gd = g_Au.LockDataForRead();
	for(int r=0; r<AuScPrefs::SCROLE_Count; r++)
		prefs[r] = gd.EmpirePreferredBlueprints(VEKTAR_Empire, (AuScPrefs::SCROLE)r);
	if(empire)
		gd.EmpireName(VEKTAR_Empire, *empire);
	g_Au.UnlockData();
	for(int t=0; t<VEKTAR_ShipCount; t++)
	{
		const QList<quint32>& list = prefs[VekTarRoster::Role(t)].Blueprints();
		int slot = VekTarRoster::Slot(t);
		ids[t] = slot < list.size() ? list.at(slot) : 0;
	}
}

int DaSolarSystem::VekTarShipTypeOfDesign(quint32 designId)
{
	if(!designId)
		return -1;
	quint32 ids[VEKTAR_ShipCount];
	VekTarRosterIds(ids, 0);
	for(int t=0; t<VEKTAR_ShipCount; t++)
		if(ids[t] == designId)
			return t;
	return -1;
}

quint8 DaSolarSystem::VekTarQuality(VEKTAR_ZONE zone) const
{
	static const quint8 zoneQ[] = { 200, 160, 128, 96 };
	quint8 quality = zoneQ[zone];
	if(HighestQNonPirateShip() > quality)
		quality = HighestQNonPirateShip();
	return quality;
}

int DaSolarSystem::VekTarEncounter(DaVessel* victim, bool agentTriggered, int forceKind, int choice)
{
	if(Galaxy() != ShoresOfHazeron)
		return -1;
	if(!agentTriggered && !g_Au.m_EnableVekTar)
		return -2;
	const DaSector* sector = FindParentSector();
	if(!sector)
		return -3;
	int tier = VekTarTier(sector->Location());
	int kind = forceKind;
	int forcedType = -1;
	auto roll = [](int n) { return g_Au.Dice().Roll(1, n); };
	if(!kind)
	{
		VEKTAR_ZONE zone = VekTarZoneOfTier(tier);
		if(zone != VEKTAR_ZoneCore && victim->IsCoveredByATC())
			return -4;
		float chance = VekTarEncounterChance(zone);
		int shroud = AuShroud::LevelOfSector(sector->Location());
		if(shroud > 0)
			chance = ShroudLogic::EncounterChance(shroud);
		if(g_Au.Dice().Roll(1,1000) > (int)(chance*10))
			return 1000 + (int)chance;
		kind = VekTarRoster::KindOfTier(tier, roll);
	}
	else if(kind == VEKTAR_KindSwarm && choice > 0 && choice <= VEKTAR_ShipCount)
	{
		forcedType = choice - 1;
		if(forcedType == VEKTAR_Raider)
			kind = VEKTAR_KindRaid;
	}
	else if(kind == VEKTAR_KindSwarm && choice > VEKTAR_ShipCount && choice <= VEKTAR_ShipCount + 1 + VEKTAR_TierCount)
	{
		if(choice > VEKTAR_ShipCount + 1)
			tier = choice - VEKTAR_ShipCount - 2;
		kind = VekTarRoster::KindOfTier(tier, roll);
	}
	else if(kind == VEKTAR_KindSwarm && tier > VEKTAR_TierBand)
		tier = VEKTAR_TierBand;
	else if(kind == VEKTAR_KindProbe && tier == VEKTAR_TierRim)
		tier = VEKTAR_TierOuter;
	return VekTarEncounterSpawn(victim, tier, kind, forcedType, agentTriggered);
}

int DaSolarSystem::VekTarEncounterSpawn(DaVessel* victim, int tier, int kind, int forcedType, bool agentTriggered)
{
	AuEther* ether = Ether();
	if(!ether)
		return -13;
	double range = victim->SensorRange() * 0.8;
	if(range < FeetPerMeter() * 3000)
		range = FeetPerMeter() * 3000;
	else if(range > FeetPerSolarSystem())
		range = FeetPerSolarSystem();
	AuPoint encLoc;
	bool inSystem = false;
	for(int attempt = 0; attempt < 8 && !inSystem; attempt++)
	{
		encLoc = victim->EnvLocation() + AuParticleSystem::GetRandomVector() * range;
		inSystem = IsInSystem(encLoc);
	}
	if(!inSystem)
		return -13;

	quint32 ids[VEKTAR_ShipCount];
	QString empire;
	VekTarRosterIds(ids, &empire);
	AuScReport designs[VEKTAR_ShipCount];
	unsigned set = 0;
	unsigned loaded = 0;
	const DgData& sdd = g_Au.LockScDesignsForRead();
	for(int t=0; t<VEKTAR_ShipCount; t++)
	{
		if(!ids[t])
			continue;
		set |= 1u << t;
		if(sdd.ScDesignReport(ids[t], designs[t]))
			loaded |= 1u << t;
	}
	g_Au.UnlockScDesigns();
	if(!set)
		return -14;

	double victimMass = victim->Mass();
	int raidersMax = 1;
	if(loaded & (1u << VEKTAR_Raider))
		raidersMax = VekTarRoster::MassMatch(victimMass, designs[VEKTAR_Raider].MassLbs());
	double lightest = 0;
	for(int t=VEKTAR_Lancer; t<=VEKTAR_Gunship; t++)
		if((loaded & (1u << t)) && designs[t].MassLbs() > 0 && (lightest <= 0 || designs[t].MassLbs() < lightest))
			lightest = designs[t].MassLbs();
	int warshipsMax = VekTarRoster::MassMatch(victimMass, lightest);

	auto roll = [](int n) { return g_Au.Dice().Roll(1, n); };
	VekTarFleet fleet = VekTarRoster::Plan(tier, kind, forcedType, loaded, raidersMax, warshipsMax, roll);
	if(!fleet.Total())
		return (set & ~loaded) ? -15 : -14;

	bool revealed = empire != QLatin1String("Unknown");
	quint8 quality = VekTarQuality(VekTarZoneOfTier(tier));
	const DaSector* sector = FindParentSector();
	QString whereMade;
	if(sector)
		whereMade = tr("%1 encounter with %2 in %3, %4.")
			.arg(empire).arg(victim->NameWithEmpire()).arg(Name()).arg(sector->Name());
	else
		whereMade = tr("%1 encounter with %2 in %3.").arg(empire).arg(victim->NameWithEmpire()).arg(Name());

	QStringList counts;
	for(int t=VEKTAR_Dreadnought; t>=VEKTAR_Raider; t--)
	{
		for(int i=0; i<fleet.m_Count[t]; i++)
			VekTarSpawnShip(designs[t], t, fleet.m_Kind, victim, encLoc, quality, revealed, whereMade);
		if(fleet.m_Count[t])
			counts << QString("%1:%2").arg(VekTarRoster::LogName(t)).arg(fleet.m_Count[t]);
	}
	QString summary = QString("tier=%1 kind=%2 ships=%3 fleet=%4 agent=%5").arg(VekTarRoster::TierLogName(tier))
		.arg(VekTarRoster::KindLogName(fleet.m_Kind)).arg(fleet.Total()).arg(counts.join(",")).arg(agentTriggered ? 1 : 0);
	qDebug().noquote() << "DaSolarSystem::VekTarEncounterSpawn" << summary << "system" << *this
		<< "sector" << (sector ? sector->Name() : QString()) << "victim" << *victim;
	return fleet.m_Kind;
}

DaVessel* DaSolarSystem::VekTarSpawnShip(const AuScReport& design, int type, int kind, const DaVessel* target, AuPoint& loc,
		quint8 quality, bool revealed, const QString& whereMade)
{
	AuEther* ether = Ether();
	if(!ether)
		return 0;
	AuMatrix4x4 t;
	t.Translate(loc);
	DaSc* ship = new DaSc();
	ship->ConnectSignals();
	ship->Create();
	ship->SetPosAndOrient(AuAtomPos(Id(), t));
	ether->AddAtom(ship);

	ship->SetDesign(design);
	if(revealed)
		ship->SetName(QString("%1 %2").arg(VekTarShipTitle(type)).arg(VekTarDesignation()));
	else
		ship->SetName(tr("Unknown Ship"));
	ship->SetupPirate(VEKTAR_Empire, quality);
	DaAtomList aboard;
	ship->ListSubatoms(aboard);
	for(DaAtomList::const_iterator ai = aboard.cbegin(); ai != aboard.cend(); ai++)
	{
		DaNpc* npc = dynamic_cast<DaNpc*>(*ai);
		if(npc)
			npc->SetName(revealed ? VekTarDesignation() : tr("Unknown Lifeform"));
	}
	ship->SetWhereMade(whereMade);

	g_Au.AtomAdded(ship->Id());
	ship->SetNormal();

	if(kind == VEKTAR_KindSwarm && type == VEKTAR_Battleship)
	{
		const DaVessel* heaviest = VekTarHeaviestEnemy(ship, POSTURE_Berserk);
		if(heaviest)
			target = heaviest;
	}

	if(kind == VEKTAR_KindRaid && target)
		ship->MissionInsertOrder(0, AuMissionOrderPlunder(target->Id(), target->Name()));
	else if(kind == VEKTAR_KindSwarm)
	{
		ship->SetCrewPosture(POSTURE_Berserk);
		if(target)
			ship->MissionInsertOrder(0, AuMissionOrderAttack(target->Id(), target->Name()));
		else
			ship->MissionInsertOrder(0, AuMissionOrderStay(2));
	}
	else
	{
		ship->SetCrewPosture(POSTURE_DefendSelf);
		ship->MissionInsertOrder(0, AuMissionOrderStay(1));
	}
	ship->MissionSetType(AuMission::Single);
	ship->MissionSetActive(true);

	loc.x += ship->PilotAvoidRadius() * 3;
	ship->TickTockRecursive();
	return ship;
}

int DaSolarSystem::VekTarCarrierLaunch(DaVessel* carrier)
{
	if(carrier->CreatedTime().ElapsedMin() >= VEKTAR_CARRIER_LAUNCH_MIN)
		return 0;
	quint32 ids[VEKTAR_ShipCount];
	QString empire;
	VekTarRosterIds(ids, &empire);
	if(!ids[VEKTAR_Carrier] || ids[VEKTAR_Carrier] != carrier->DesignId() || !ids[VEKTAR_Mote])
		return 0;

	DaAtomList atoms;
	ListSubatoms(atoms);
	int motes = 0;
	for(DaAtomList::const_iterator ai = atoms.cbegin(); ai != atoms.cend(); ai++)
	{
		const DaVessel* vessel = dynamic_cast<const DaVessel*>(*ai);
		if(vessel && vessel->IsVekTar() && vessel->DesignId() == ids[VEKTAR_Mote])
			motes++;
	}
	if(motes >= VEKTAR_CARRIER_MOTES_MAX)
		return 0;

	AuScReport moteDesign;
	const DgData& sdd = g_Au.LockScDesignsForRead();
	bool loaded = sdd.ScDesignReport(ids[VEKTAR_Mote], moteDesign);
	g_Au.UnlockScDesigns();
	if(!loaded)
		return 0;

	const DaVessel* target = 0;
	if(!carrier->LockedBlip().IsNull())
	{
		target = dynamic_cast<const DaVessel*>(FindIdRecursive(carrier->LockedBlip()));
		if(target && (target->EmpireId() == carrier->EmpireId() || target->IsInAtmosphere()))
			target = 0;
	}

	const DaSector* sector = FindParentSector();
	int tier = sector ? VekTarTier(sector->Location()) : VEKTAR_TierInnerCore;
	AuPoint loc = carrier->EnvLocation();
	loc.x += carrier->PilotAvoidRadius() * 2;
	VekTarSpawnShip(moteDesign, VEKTAR_Mote, VEKTAR_KindSwarm, target, loc, VekTarQuality(VekTarZoneOfTier(tier)),
			empire != QLatin1String("Unknown"), carrier->WhereMade());
	qDebug() << "DaSolarSystem::VekTarCarrierLaunch" << *this << "carrier" << *carrier << "motes" << motes + 1
		<< "target" << (target ? target->Name() : QString());
	return 1;
}

class VekTarCommandScan
{
public:
	qint64 m_ScannedMs;
	QList<AuId> m_Dreadnoughts;

	VekTarCommandScan() : m_ScannedMs(0)
	{
	}
};

static QMutex s_VekTarCommandLock;
static QHash<quint32, VekTarCommandScan> s_VekTarCommand;

static void VekTarListVessels(const DaAtom* atom, QList<DaVessel*>& vessels)
{
	DaAtomList subs;
	atom->ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator ai = subs.cbegin(); ai != subs.cend(); ai++)
	{
		DaVessel* vessel = dynamic_cast<DaVessel*>(*ai);
		if(vessel)
			vessels.append(vessel);
		else if(dynamic_cast<const DaStar*>(*ai) || dynamic_cast<const DaWorld*>(*ai))
			VekTarListVessels(*ai, vessels);
	}
}

bool DaSolarSystem::VekTarCommanded(const DaVessel* ship)
{
	qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
	QList<AuId> dreadnoughts;
	s_VekTarCommandLock.lock();
	VekTarCommandScan& scan = s_VekTarCommand[Id().GetID()];
	bool rescan = VekTarRoster::CommandRescanDue(scan.m_ScannedMs, nowMs);
	if(rescan)
		scan.m_ScannedMs = nowMs;
	else
		dreadnoughts = scan.m_Dreadnoughts;
	s_VekTarCommandLock.unlock();

	if(rescan)
	{
		quint32 ids[VEKTAR_ShipCount];
		VekTarRosterIds(ids, 0);
		QList<DaVessel*> vessels;
		if(ids[VEKTAR_Dreadnought])
			VekTarListVessels(this, vessels);
		for(QList<DaVessel*>::const_iterator vi = vessels.cbegin(); vi != vessels.cend(); vi++)
			if((*vi)->DesignId() == ids[VEKTAR_Dreadnought] && (*vi)->IsVekTar() && (*vi)->IsPirateWithFreeWill())
				dreadnoughts.append((*vi)->Id());

		s_VekTarCommandLock.lock();
		s_VekTarCommand[Id().GetID()].m_Dreadnoughts = dreadnoughts;
		if(s_VekTarCommand.size() > VEKTAR_COMMAND_SYSTEMS_MAX)
		{
			QHash<quint32, VekTarCommandScan>::iterator si = s_VekTarCommand.begin();
			while(si != s_VekTarCommand.end())
			{
				if(VekTarRoster::CommandScanForgotten(si.value().m_ScannedMs, nowMs))
					si = s_VekTarCommand.erase(si);
				else
					si++;
			}
		}
		s_VekTarCommandLock.unlock();
	}

	AuPoint shipLoc = ship->EnvLocation();
	for(QList<AuId>::const_iterator di = dreadnoughts.cbegin(); di != dreadnoughts.cend(); di++)
	{
		if(ship->Is(*di))
			continue;
		const DaVessel* dreadnought = dynamic_cast<const DaVessel*>(FindIdRecursive(*di));
		if(!dreadnought || !dreadnought->IsPirateWithFreeWill())
			continue;
		double range = dreadnought->SensorRange();
		if(dreadnought->EnvLocation().Distance2(shipLoc) <= range*range)
			return true;
	}
	return false;
}

int DaSolarSystem::VekTarDreadnoughtLost(DaVessel* dreadnought)
{
	QList<DaVessel*> vessels;
	VekTarListVessels(this, vessels);
	int stunned = 0;
	for(QList<DaVessel*>::const_iterator vi = vessels.cbegin(); vi != vessels.cend(); vi++)
	{
		DaVessel* vessel = *vi;
		if(vessel == dreadnought || !vessel->IsVekTar() || !vessel->IsPirateWithFreeWill())
			continue;
		vessel->StunAtLeast(VEKTAR_COMMAND_STUN_SEC);
		vessel->SetModified();
		stunned++;
	}
	qDebug() << "DaSolarSystem::VekTarDreadnoughtLost" << *this << "ships stunned" << stunned;
	return stunned;
}

const DaVessel* DaSolarSystem::VekTarHeaviestEnemy(const DaVessel* ship, CITIZEN_POSTURE posture) const
{
	QList<DaVessel*> vessels;
	VekTarListVessels(this, vessels);
	AuId gunnerWorldId;
	int gunnerDomain = ship->GunnerDomain(gunnerWorldId);
	AuPoint shipLoc = ship->EnvLocation();
	float range = ship->SensorRange();
	const DaVessel* heaviest = 0;
	float heaviestMass = 0;
	bool quietScan = g_CloakQuietWeaponScan;
	g_CloakQuietWeaponScan = true;
	for(QList<DaVessel*>::const_iterator vi = vessels.cbegin(); vi != vessels.cend(); vi++)
	{
		const DaVessel* vessel = *vi;
		if(vessel->EmpireId() == ship->EmpireId() || vessel->IsSpaceStation())
			continue;
		float mass = vessel->Mass();
		if(heaviest && mass <= heaviestMass)
			continue;
		AuPoint targetSysLoc;
		if(vessel->IsInAtmosphere() || vessel->CloakHidesFromShip(ship->Id(), shipLoc) ||
				!vessel->IsShipWeaponTarget(ship->Id(), gunnerDomain, gunnerWorldId, ship->EmpireId(), posture, shipLoc, range,
					targetSysLoc))
			continue;
		heaviest = vessel;
		heaviestMass = mass;
	}
	g_CloakQuietWeaponScan = quietScan;
	return heaviest;
}

int DaSolarSystem::VekTarBattleshipRetarget(DaVessel* battleship)
{
	if(VekTarShipTypeOfDesign(battleship->DesignId()) != VEKTAR_Battleship)
		return 0;
	DaSentient* officer = battleship->FindCommandingOfficer();
	if(!officer)
		return 0;
	const DaVessel* current = dynamic_cast<const DaVessel*>(FindIdRecursive(battleship->MissionOrderTarget()));
	const DaVessel* heaviest = VekTarHeaviestEnemy(battleship, officer->Posture());
	if(!heaviest || heaviest == current || (current && !VekTarRoster::Outweighs(heaviest->Mass(), current->Mass())))
		return 0;

	const AuMission& mission = battleship->LockMission();
	quint8 oldOrder = mission.CurrentOrderId();
	battleship->UnlockMission();
	battleship->MissionInsertOrder(0, AuMissionOrderAttack(heaviest->Id(), heaviest->Name()));
	if(oldOrder)
		battleship->MissionDeleteOrder(oldOrder);
	qDebug() << "DaSolarSystem::VekTarBattleshipRetarget" << *this << "battleship" << *battleship
		<< "target" << heaviest->Name() << "mass" << heaviest->Mass() << "was" << (current ? current->Name() : QString());
	return 1;
}

int DaSolarSystem::PirateEncounterBase(DaVessel* victim, bool agentTriggered)
{
	AuEther* ether = Ether();
	if(!ether)
		return -13;
	// Determine range at which the encounter occurs, at maximum sensor range so the enemy doesn't just appear on their scope.
	double pirateRange = victim->SensorRange();
	if(pirateRange < FeetPerMoonOrbit())
		pirateRange = FeetPerMoonOrbit();
	else if(pirateRange > FeetPerSolarSystem())
		pirateRange = FeetPerSolarSystem();

	quint32 empireId;
	int ret;
	AuPoint encLoc;
	if(HasPirateBase(empireId))
	{
		// This system contains a pirate base.
		// Calculate encounter location in a random direction, as if the pirates are coming to help.
		if(agentTriggered)
			qDebug() << "DaSolarSystem::PirateEncounterBase" << *this << "victim" << *victim
				<< "pirate base already in this system";
		AuPoint randomVec = AuParticleSystem::GetRandomVector() * pirateRange;
		encLoc = victim->EnvLocation() + randomVec;
		ret = 0;
	}
	else
	{
		// Check to see if my sector contains a pirate base.
		// 'empireId' is an output parameter of EncounterPirateBase, if a base is found.
		DaSector* sector = FindParentSector();
		const DaSolarSystem* baseSystem = sector->EncounterPirateBase(Id(), empireId);
		if(!baseSystem)
			return -11;	// No pirate base in sector. The call could have triggered creation of one. We must wait until it arrives.
		if(baseSystem->Is(Id()))
			return -12;	// wut?
		// Calculate encounter location in the direction of the base, as if the pirates are coming from the base.
		if(agentTriggered)
			qDebug() << "DaSolarSystem::PirateEncounterBase" << *this << "victim" << *victim
				<< "pirate base in system" << *baseSystem;
		AuPoint baseSectorLoc = baseSystem->Location();				// Location of base's system relative to our parent sector.
		AuPoint vecToBase = Transform().UnProject(baseSectorLoc);	// Location of base's system relative to this system.
		vecToBase.Unit(pirateRange);
		encLoc = victim->EnvLocation() + vecToBase;
		AuPoint randomVec = AuParticleSystem::GetRandomVector() * 1000*FeetPerMeter();
		encLoc += randomVec;	// So two encounters in a row don't land on top of each other.
		ret = 1;
	}

	if(!IsInSystem(encLoc))
	{
		if(agentTriggered)
			qDebug() << "DaSolarSystem::PirateEncounterBase" << *this << "encounter location falls outside system, "
				"sensorRange" << victim->SensorRange() << "pirateRange" << pirateRange;
		return -13;		// The encounter location is not in this solar system.
	}

	// Pirate encounter location is in the system.
	if(agentTriggered)
		qDebug() << "DaSolarSystem::PirateEncounterBase" << *this << "victim" << *victim << "encountered a pirate in this system at"
			<< encLoc << "pirate empire" << empireId;
	// Select a blueprint for a spacecraft.
	AuScPrefs::SCROLE scrole;
	const DgData& gd = g_Au.LockDataForRead();
	quint32 designId = gd.PirateEncounterSpacecraft(empireId, Galaxy(), scrole);
	int rank = gd.PirateEmpireRank(empireId);
	g_Au.UnlockData();
	if(!designId)
		return -14;	// This should not happen. The encounter empire was checked to be sure it was ready for encounters.
	quint8 quality = rank * 16;

	AuScReport shipDesign;
	const DgData& sdd = g_Au.LockScDesignsForRead();
	bool loaded = sdd.ScDesignReport(designId, shipDesign);	// Signals load if needed but all pirate designs are already loaded.
	g_Au.UnlockScDesigns();
	if(!loaded)
		return -15;	// This should not happen. We are supposed to insure all pirate designs are loaded at all times.

	// Prepare to make spaceships.
	const DaSector* sector = FindParentSector();
	QString empire;
	const DgData& gd1 = g_Au.LockDataForRead();
	gd1.EmpireName(empireId, empire);
	g_Au.UnlockData();

	// Create one or more spaceship(s).
	int piratesMax = (int)ceilf(victim->Mass() / shipDesign.MassLbs());	// Pirates needed for a match of equal mass.
	int pirateShips;
	if(piratesMax == 1)
		pirateShips = 1;
	else
		pirateShips = g_Au.Dice().Roll(1, piratesMax);			// Randomly determine number of pirate ships in this encounter.
	if(pirateShips > 3)
		pirateShips = 3;										// Limit encounters to 3 ships max.
	for(int ps=0; ps<pirateShips; ps++)
	{
		// Place ship at initial spawn location.
		AuMatrix4x4 t;
		t.Translate(encLoc);

		// Create the spaceship at the encounter location.
		DaSc* ship = new DaSc();
		ship->ConnectSignals();
		ship->Create();
		ship->SetPosAndOrient(AuAtomPos(Id(), t));
		ether->AddAtom(ship);

		ship->SetDesign(shipDesign);
		ship->SetupPirate(empireId, quality);

		// Develop a description of where this ship was made.
		QString whereMade;
		if(sector)
			whereMade = tr("%1 encounter with %2 in %3, %4.")
				.arg(empire).arg(victim->NameWithEmpire()).arg(Name()).arg(sector->Name());
		else
			whereMade = tr("%1 encounter with %2 in %3.")
				.arg(empire).arg(victim->NameWithEmpire()).arg(Name());
		ship->SetWhereMade(whereMade);

		g_Au.AtomAdded(ship->Id());
		ship->SetNormal();	// New atom is ready for normal thread processing.

		// Give the pirate a mission.
		if(ret == 0)
		{
			// Defend the base. Give the ship a mission order to destroy the victim.
			ship->MissionInsertOrder(0, AuMissionOrderAttack(victim->Id(), victim->Name()));
			qDebug() << "DaSolarSystem::PirateEncounterBase" << *this << *ship << "attacking" << *victim;
		}
		else
		{
			// Loot the target. Give the ship a mission order to plunder the victim.
			ship->MissionInsertOrder(0, AuMissionOrderPlunder(victim->Id(), victim->Name()));
			qDebug() << "DaSolarSystem::PirateEncounterBase" << *this << *ship << "plundering" << *victim;
		}
		ship->MissionSetType(AuMission::Single);
		ship->MissionSetActive(true);						// Activate my mission.

		// Spread out multiple ships.
		encLoc.x += ship->PilotAvoidRadius() * 3;
		ship->TickTockRecursive();
	}

	// Note the presence of pirates.
	SetLastPirateShip();
	ExploredBy(empireId);
	return ret;
}

// Returns true if all the planets in this system that have cities returns true to OkToRename.
// At least one planet in the system must have a city controlled by 'empireId'.
// A system with no planets is always ok to rename.
bool DaSolarSystem::OkToRename(quint32 empireId) const
{
	DaAtomList planets;
	FindPlanetsRecursive(planets);
	if(planets.isEmpty())
		return true;

	// Check all planets. All flags of all cities must belong to 'empireId' and no city may be occupied.
	bool anyCityOfEmpire = false;
	for(DaAtomList::const_iterator pi = planets.begin(); pi != planets.end(); pi++)
	{
		const DaWorld* planet = dynamic_cast<const DaWorld*>(*pi);
		if(!planet)
			continue;

		int okToRename = planet->OkToRename(empireId);
		if(okToRename == 0)
			anyCityOfEmpire = true;								// Planet with empire city is ok to rename.
		else if(okToRename == 1)
			continue;											// Planet has no cities at all.
		else
			return false;										// Occupied city or flag of a different empire found.
	}

	// If we get here, we need to have found a city of the empire to enable rename.
	return anyCityOfEmpire;
}

// Returns the transformation matrix relative to this atom's parent solar system.
AuMatrix4x4 DaSolarSystem::EnvTransform() const
{
	return AuMatrix4x4();
	/*
	// Try for precalculated env transform.
	m_EnvTransformLock.lockForRead();
	if(IsEnvTransformValid())
	{
		AuMatrix4x4 et(m_EnvTransform);
		m_EnvTransformLock.unlock();
		return et;
	}
	m_EnvTransformLock.unlock();

	// Must calculate env transform.
	m_EnvTransformLock.lockForWrite();
	if(!IsEnvTransformValid())
	{
		// This IS the parent solar system. Solar systems are not subordinate to other solar systems.
		m_EnvTransform.LoadIdentity();

		// The transform is valid until somebody says otherwise.
		m_EnvTransformValid = true;
	}
	AuMatrix4x4 et(m_EnvTransform);
	m_EnvTransformLock.unlock();

	// Return this atom's transform relative to its parent environment atom.
	return et;
	*/
}

// Adjusts systemLoc so it is not inside the atmosphere/photosphere of any planets/stars.
// Will be a close orbit radius outside of those.
// 'shipLoc' is the reference loc for deciding where to move systemLoc. It is probably the location of a navigator's ship.
void DaSolarSystem::AdjustNavLocation(const AuPoint& shipLoc, AuPoint& systemLoc) const
{
	DaStar* primary = FindPrimaryStar();
	if(primary)
		primary->AdjustNavLocation(shipLoc, systemLoc);
}

int DaSolarSystem::PositiveWormholes() const
{
	if(IsEmptySystem())
		return 0;

	// 1-4 wormholes originate from each solar system.
	// Use noise to determine the count. Id() and GenSeed() cannot be used.
	AuPoint galaxyLoc = GalaxyLoc();
	double nx = AuNoise::IntegerNoise(0, (int)galaxyLoc.x);
	double ny = AuNoise::IntegerNoise(1, (int)galaxyLoc.y);
	double nz = AuNoise::IntegerNoise(2, (int)galaxyLoc.z);

	int worms = 1;
	if(nx > .15)
		worms++;
	if(ny > .15)
		worms++;
	if(nz > .15)
		worms++;

	// Do not exceed three positive wormholes in a system.
	if(worms > 3)
		worms = 3;
	return worms;
}

// Returns the radius of this solar system based on the farthest orbiting body from the sun at this moment.
// Radius returned is from center of primary star to center of farthest orbiting body.
double DaSolarSystem::ActualRadius() const
{
	DaStar* star = FindStar();
	if(!star)
		return FeetPerSolarSystem()/2;

	// Create a list of all the stars and planets in the solar system.
	DaAtomList starsAndPlanets;

	// Append the primary star to the list.
	//why? starsAndPlanets.append(star);

	// Append companion stars to the list. They are always subordinate to the primary.
	star->ListStars(starsAndPlanets);

	// Append all planets and moons to the list.
	star->FindPlanetsRecursive(starsAndPlanets);

	// Determine which star or planet is farthest from the primary star at this time.
	double wormholeRadius = star->Radius() * 2.2;				// Start at farthest wormhole radius, possibly farther than planets.
	double farthestDist2 = wormholeRadius * wormholeRadius;		// Distance squared to the farthest star or planet.
	for(DaAtomList::const_iterator spi = starsAndPlanets.begin(); spi != starsAndPlanets.end(); spi++)
	{
		AuPoint sysLoc = (*spi)->EnvLocation();
		double dist2 = sysLoc.Length2();
		if(dist2 > farthestDist2)
			farthestDist2 = dist2;
	}

	// Return the actual radius, not the squared value.
	return sqrt(farthestDist2);
}

int DaSolarSystem::StrongGravity() const
{
	if(m_StrongGravity == 0)
	{
		// The core black hole solar system is at 0,0,0 in the core sector.
		if(Location() != AuPoint(0,0,0))
			m_StrongGravity = 1;
		else
		{
			// Parent sector must say if we are really at the core.
			const DaSector* sector = FindParentSector();
			if(!sector)
				m_StrongGravity = 1;
			else
				m_StrongGravity = sector->IsCore() ? 2 : 1;
		}

		if(m_StrongGravity == 1)
		{
			// Supermassive black hole not found. Check primary star for stellar black hole.
			const DaStar* star = FindPrimaryStar();
			if(star)
			{
				if(star->IsStellarBlackHole())
					m_StrongGravity = 3;
				else if(star->IsNeutronStar())
					m_StrongGravity = 4;
				else
				{
					// Check companions for neutron stars.
					DaAtomList stars;
					star->ListStars(stars);
					for(DaAtomList::const_iterator si = stars.begin(); si != stars.end(); si++)
					{
						star = (const DaStar*)(*si);
						if(star->IsNeutronStar())
							m_StrongGravity = 4;
					}
				}
			}
		}
	}
	return m_StrongGravity - 1;
}

bool DaSolarSystem::HasBlackHole() const
{
	int grav = StrongGravity();
	return grav == 1 || grav == 2;
}

bool DaSolarSystem::IsCoreBlackHole() const
{
	return StrongGravity() == 1;
}

QString DaSolarSystem::SystemScanReport(int scanEx) const
{
	Q_UNUSED(scanEx);
	QString rpt = QString("<html><b>%1</b><p>").arg(Name());

	rpt += tr("Catalog Name %1").arg(CatalogName());

	AuPoint fLoc = Location();
	rpt += tr("<br>(%1, %2, %3)pc Relative to Sector Center").arg(fLoc.x, 0,'f',1).arg(fLoc.y, 0,'f',1).arg(fLoc.z, 0,'f',1);

	/* We don't have enough information to do this.
	AuPoint fRot = Rotation() * RAD2DEG;
	fRot.Round(.1);
	rpt += tr("<br>(%1, %2, %3)%4 Rotation Relative to Sector").arg(fRot.x).arg(fRot.y).arg(fRot.z).arg(AuGlobal::DegreeSymbol());

	m_StarLightLock.lockForRead();
	if(m_StarLight >= 0.f)
		rpt += tr("<br>Ambient Star Light %1").arg(m_StarLight);
	m_StarLightLock.unlock();
	*/

	bool checkNeutronStars = false;
	switch(StrongGravity())
	{
	default:
		break;
	case 1:
		rpt += tr("<br>Galaxy Core Black Hole Present"); 
		checkNeutronStars = true;
		break;
	case 2:
		rpt += tr("<br>Stellar Black Hole Present"); 
		checkNeutronStars = true;
		break;
	case 3:
		rpt += tr("<br>Neutron Star Present"); 
		break;
	}
	if(checkNeutronStars)
	{
		// Black holes can be orbited by neutron star companions. If we're going to mention them, we must mention all of them.
		const DaStar* star = FindPrimaryStar();
		if(star)
		{
			if(star->IsNeutronStar())
				rpt += tr("<br>Neutron Star Present"); 
			else
			{
				// Check companions for neutron stars.
				DaAtomList stars;
				star->ListStars(stars);
				for(DaAtomList::const_iterator si = stars.begin(); si != stars.end(); si++)
				{
					star = (const DaStar*)(*si);
					if(star->IsNeutronStar())
					{
						rpt += tr("<br>Neutron Star Present"); 
						break;
					}
				}
			}
		}
	}

	rpt += "</html>";
	return rpt;
}

bool DaSolarSystem::DepartedOnDeadHeading(DaAtom* departAtom, const AuPoint& departLoc)
{
	// Scene client notifies server to do the transition, who then calls this function on the server side.
	if(g_Au.IsSceneClient())
	{
		// Scene client notifies server to do the transition.
		departAtom->SetTraveling();
		emit DeadheadedOnClient(Id(), departAtom->Id(), departLoc);
		return true;
	}

	if(departAtom->IsTraveling())
	{
		if(g_Au.m_LogMessages & LOG_Travel)
			qDebug("DaSolarSystem::DepartedOnDeadHeading %d %s already traveling",
					departAtom->Id().GetID(), (const char*)departAtom->Name().toLatin1());
		return true;
	}

	// Some atoms are destroyed rather than depart the solar system.
	if(!departAtom->DepartingSolarSystem())
		return false;

	const DaSector* ps = (const DaSector*)Parent();
	if(!ps)
		return false;

	const DaGalaxy* galaxy = ps->FindParentGalaxy();
	if(!galaxy)
		return false;

	// Convert departLoc to pc relative to the galaxy.
	AuMatrix4x4 sysRot;
	sysRot.Rotate(Rotation());
	AuPoint galaxyLoc = Location() + sysRot.Project(departLoc) / FeetPerParsec();	// sector location
	galaxyLoc += ps->Location();			// Convert from relative to my sector to relative to the galaxy.

	// Locate the closest solar system to the destination location if there is one. This test prevents us from moving into
	// the perimeter sectors that contain no solar systems; the test finds the sector that contains the loc and then returns its
	// closest solar system to that location.
	const DaSolarSystem* pcss = galaxy->FindClosestSolarSystemInSector(galaxyLoc);
	if(!pcss)
		return false;						// Prohibit movement into sectors with no solar systems.
	if(pcss == this)
		return false;

	// Spacecraft can tow atoms with tractor beams.
	AuIdList towed;
	DaVessel* departShip = dynamic_cast<DaVessel*>(departAtom);
	if(departShip)
		departShip->ListTractorBeamTowed(towed);

	if(!DepartedOnDeadHeading(departAtom, galaxy, ps, pcss))
		return false;

	// Primary ship made it. Take any towed vessels along too.
	for(AuIdList::const_iterator ti = towed.cbegin(); ti != towed.cend(); ti++)
	{
		DaAtom* towedAtom = FindIdRecursive(*ti);
		if(!towedAtom || !towedAtom->IsNormal())
			continue;
		DepartedOnDeadHeading(towedAtom, galaxy, ps, pcss);
	}

	return true;
}

bool DaSolarSystem::DepartedOnDeadHeading(DaAtom* departAtom, const DaGalaxy* galaxy, const DaSector* ps, const DaSolarSystem* pcss)
{
	departAtom->SetTraveling();			// Mark the atom as traveling elsewhere, so it will be ignored.

	// Change the world transformation to be subordinate to the nu parent. This can happen across sector boundaries.
	const DaSector* phs = (const DaSector*)pcss->Parent();
	AuMatrix4x4 ts, tm;
	bool walked;
	if(phs == ps)
	{
		// Hand it off directly to the closest solar system.
		//qDebug("DaSolarSystem::DepartedOnDeadHeading - Handoff to nu solar system");
		walked = pcss->GetTransformRelativeToParent(ts, ps) && departAtom->GetTransformRelativeToParent(tm, ps);
	}
	else
	{
		// The atom is changing sectors.
		//qDebug("DaSolarSystem::DepartedOnDeadHeading - Handoff to nu sector");
		walked = pcss->GetTransformRelativeToParent(ts, galaxy) && departAtom->GetTransformRelativeToParent(tm, galaxy);
	}
	if(!walked)
	{
		qWarning("DEADHEAD REFUSED: atom %u %s system %u no transform",
				departAtom->Id().GetID(), (const char*)departAtom->Name().toLatin1(), pcss->Id().GetID());
		departAtom->SetNormal();
		return false;
	}

	// Player Statistics
	DaPerson* person = dynamic_cast<DaPerson*>(departAtom);
	if(person)
	{
		person->Stats().EVADeadHead();
		if(phs != ps)
			person->Stats().EVASectorChange();
		person->IncreaseSkill(AuSkill::SpaceExploration, 1);
	}
	DaAtomList people;
	departAtom->FindPeopleAwakeRecursive(people);
	for(DaAtomList::const_iterator pi = people.begin(); pi != people.end(); pi++)
	{
		DaPerson* per = (DaPerson*)*pi;
		per->Stats().DeadHeaded(departAtom);
		if(phs != ps)
			per->Stats().SectorChange(departAtom);
		per->IncreaseSkill(AuSkill::SpaceExploration, 1);
	}

	AuMatrix4x4 t = ts.Inverse() * tm;
	departAtom->SetTravelPos(AuAtomPos(pcss->Id(), t));
	departAtom->SetModified();

	if(g_Au.m_LogMessages & LOG_Travel)
	{
		QString logmsg = QString("Atom %1 %2 dead-headed from system %3 %4 to system %5 %6.")
			.arg(departAtom->Id().GetID()).arg(departAtom->Name())
			.arg(Id().GetID()).arg(Name())
			.arg(pcss->Id().GetID()).arg(pcss->Name());
		g_Au.Log(logmsg);
	}

	// Cannot handoff the atom to the destination system directly due to mutex locking.
	// We will post the departing atom data as a signal so the app can do the transfer.
	emit Travel(departAtom->Id(), Id(), pcss->Id(), phs->Id());
	//qDebug("DaSolarSystem::DepartOnDeadHeading - Handoff complete");

	return true;
}

// Returns the star with a stargate that is either an origin or destination, depending on 'origin'.
// Returns 0 if none found.
DaStar* DaSolarSystem::FindStargateStar(bool origin) const
{
	DaStar* primary = FindPrimaryStar();
	if(!primary)
		return 0;

	if(primary->HasStargate(origin))
		return primary;

	DaAtomList stars;
	primary->ListStars(stars);
	for(DaAtomList::const_iterator si = stars.begin(); si != stars.end(); si++)
	{
		DaStar* companion = (DaStar*)(*si);
		if(companion->HasStargate(origin))
			return companion;
	}
	return 0;
}

// Returns the expiration of any positive stargate that is active.
AuTime DaSolarSystem::PositiveStargateExpiry() const
{
	DaStar* primary = FindPrimaryStar();
	if(!primary)
		return AuTime();

	AuTime expiry = primary->PositiveStargateExpiry();
	if(!expiry.IsNull())
		return expiry;

	DaAtomList stars;
	primary->ListStars(stars);
	for(DaAtomList::const_iterator si = stars.begin(); si != stars.end(); si++)
	{
		DaStar* companion = (DaStar*)(*si);
		expiry = companion->PositiveStargateExpiry();
		if(!expiry.IsNull())
			return expiry;
	}

	return AuTime();
}

void DaSolarSystem::SetLastOfficerVisited()
{
	bool callSetModified = false;
	m_LastOfficerVisitLock.lockForWrite();
	bool wasTicking = !m_LastOfficerVisit.IsNull() && m_LastOfficerVisit.ElapsedSec() <= 60*3;
	m_LastOfficerVisit.Set();
	if(!m_LastOfficerMod.isValid() || m_LastOfficerMod.ElapsedMin() > 10)
	{
		m_LastOfficerMod.restart();
		callSetModified = true;
	}
	m_LastOfficerVisitLock.unlock();
	if(callSetModified)
		SetModified(NOTIFY_Database);
	if(!wasTicking)
		TickTockRecursive();
}

void DaSolarSystem::SetLastPersonScene()
{
	m_LastPersonVisitLock.lockForWrite();
	bool wasTicking = m_LastPersonScene.isValid() && m_LastPersonScene.ElapsedSec() <= 60*3;
	m_LastPersonScene.restart();
	m_LastPersonVisitLock.unlock();
	SetLastPersonVisited();
	if(!wasTicking)
		TickTockRecursive();
}

void DaSolarSystem::SetLastPersonVisited()
{
	// This gets called in every sync frame. Let's not call SetModified in every frame or the client will get an updated copy of
	// this solar system in every frame.
	bool callSetModified = false;
	m_LastPersonVisitLock.lockForWrite();
	m_LastPersonVisit.Set();
	if(!m_LastPersonMod.isValid() || m_LastPersonMod.ElapsedMin() > 10)
	{
		m_LastPersonMod.restart();
		callSetModified = true;
	}
	m_LastPersonVisitLock.unlock();
	if(callSetModified)
		SetModified(NOTIFY_Database);
}

DaStar* DaSolarSystem::HengeSun(quint8 sun)
{
	if(!IsFinal())
		return 0;

	// The primary is easy to find.
	if(sun == 0)
		return FindPrimaryStarNotBlackHole();

	DaStar* primary = FindStar();	// Could be a black hole.
	if(!primary)
		return 0;

	// Locate the companion star.
	DaAtomList subs;
	primary->ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
	{
		DaStar* companion = dynamic_cast<DaStar*>(*it);
		if(!companion)
			continue;
		if(companion->StarNumber() == sun)
			return companion;	// Found the desired companion star.
	}
	return 0;
}

bool DaSolarSystem::HengeActivated(const AuId& fromSysId, quint8 fromSun, quint8 fromShadowPanels, quint8 fromArcSegment,
		quint8 toSun, quint8 toArcSegment)
{
	if(!IsFinal())
		return false;

	DaStar* star = HengeSun(toSun);
	if(!star)
		return false;

	return star->HengeActivated(fromSysId, fromSun, fromShadowPanels, fromArcSegment, toArcSegment);
}

void DaSolarSystem::HengeCreated(const AuId& fromSysId, quint8 fromSun, quint8 fromShadowPanels, quint8 fromArcSegment,
		quint8 toSun, quint8 toArcSegment)
{
	const DaSector* sector = FindParentSector();
	if(!sector)
		return;

	if(!IsFinal())
	{
		// My contents are not final. Create a facsimile so we can proceed. The henge destination must be determined.
		// Check my memory to save a lot of time reloading saved solo universe games.
		bool foundIt = false;
		AuId sectorId(sector->Id());
		m_HengeDestLock.lock();
		for(QList<AuHengeDest_>::const_iterator hi = m_HengeDest.cbegin(); hi != m_HengeDest.cend(); hi++)
		{
			if((*hi).IsHenge(sectorId, fromSysId, fromSun, fromShadowPanels, fromArcSegment, toSun, toArcSegment))
			{
				emit HengeDestinationSignal(sectorId, Id(), Name(), (*hi).m_FromSun, (*hi).m_WorldCatName, (*hi).m_WorldName,
						(*hi).m_WorldAtomType, (*hi).m_HengeLL, (*hi).m_HasBreathableAtm, (*hi).m_OrbitZone, (*hi).m_OutsideCity);
				foundIt = true;
				break;
			}
		}
		m_HengeDestLock.unlock();

		if(!foundIt)
		{
			AuEther tempEther("DaSolarSystem::HengeCreated");
			DaSolarSystem* tempSys = new DaSolarSystem;
			tempSys->SetId(Id());
			tempEther.AddAtom(tempSys);
			tempSys->PrepareForResourceScan(CatalogName(), Name(), Galaxy(), (HABITABILITY)GenHabWire(), GenSeed(), IsCoreBlackHole(), Transform(),
					-1);
			DaStar* star = tempSys->HengeSun(toSun);
			if(star)
				star->HengeCreated(this, sectorId, fromSysId, fromSun, fromShadowPanels, fromArcSegment, toSun, toArcSegment);
		}
	}
	else
	{
		DaStar* star = HengeSun(toSun);
		if(star)
			star->HengeCreated(this, sector->Id(), fromSysId, fromSun, fromShadowPanels, fromArcSegment, toSun, toArcSegment);
	}
}

void DaSolarSystem::HengeDeactivated(const AuId& fromSysId, quint8 fromSun, quint8 fromShadowPanels, quint8 fromArcSegment,
		quint8 toSun, quint8 toArcSegment)
{
	if(!IsFinal())
		return;

	DaStar* star = HengeSun(toSun);
	if(!star)
		return;

	star->HengeDeactivated(fromSysId, fromSun, fromShadowPanels, fromArcSegment, toArcSegment);
}

void DaSolarSystem::HengeTeleportArrived(DaAtom* arrived, quint8 destSun, quint8 destArc, const AuId& fromSysId, quint8 fromSun,
		quint8 fromArc)
{
	DaStar* star = HengeSun(destSun);
	if(!star)
		return;

	star->HengeTeleportArrived(arrived, destArc, fromSysId, fromSun, fromArc);
}

const DaAtom* DaSolarSystem::LocationBlocked(const AuPoint& systemLoc, double pilotAvoidRadius) const
{
	DaAtomList atoms;
	ListNormalSubatomsRecursive(atoms);
	if(atoms.empty())
		return 0;
	for(DaAtomList::const_iterator ai = atoms.cbegin(); ai != atoms.cend(); ai++)
	{
		const DaAtom* atom = *ai;
		if(atom->FindParentSolarSystemInEnv() != this)
			continue;	// In a designer or arena?
		double distApart = atom->EnvLocation().Distance(systemLoc);
		if(distApart > atom->PilotAvoidRadius() + pilotAvoidRadius + 100)
			continue;	// Too far apart to matter.
		// Found an atom within the rough radii of 'systemLoc'.
		return atom;
	}
	return 0;	// No blocking atom was found.
}

const DaAtom* DaSolarSystem::WormholeBlocked(const AuPoint& loc) const
{
	// The primary star cannot block its own wormholes.
	DaStar* primary = FindPrimaryStar();
	if(!primary)
		return 0;	// No primary? Not likely.

	// Check companion stars, if any.
	DaAtomList companions;
	primary->ListStars(companions);
	for(DaAtomList::const_iterator ci = companions.cbegin(); ci != companions.cend(); ci++)
	{
		DaStar* companion = (DaStar*)*ci;
		if(companion->EnvLocation().Distance(loc) <= companion->PilotAvoidRadius())
			return companion;	// Blocked by companion star.
	}

	// Check gas giants and globes. We ignore ringworlds and rings because they never block wormholes.
	DaAtomList worlds;
	primary->FindPlanetsRecursive(worlds);
	for(DaAtomList::const_iterator wi = worlds.cbegin(); wi != worlds.cend(); wi++)
	{
		const DaWorldSphere* glworld = dynamic_cast<const DaWorldSphere*>(*wi);
		if(glworld)
		{
			if(glworld->EnvLocation().Distance(loc) <= glworld->PilotAvoidRadius())
				return glworld;	// Blocked by globe world.
		}
	}

	// No suns or worlds block the location.
	return 0;
}

void DaSolarSystem::FindATC(const AuPoint& shipLoc, quint32 shipEmpire, const DaVessel*& atcStation, const DaAtom*& atcCity,
		const DaVessel*& enemyStation, const DaAtom*& enemyCity) const
{
	// Init
	atcStation = 0;
	atcCity = 0;
	enemyStation = 0;
	enemyCity = 0;
	if(ShroudLogic::BlocksATC(AuShroud::LevelOfSystem(this)))
		return;

	// Look for an ATC city and an enemy city that have scanners that can reach loc.
	DaAtomList cities;
	FindBdRecursive(cities);	// Find all bd atoms.
	for(DaAtomList::const_iterator ci = cities.cbegin(); ci != cities.cend(); ci++)
	{
		const DaBd* atom = dynamic_cast<const DaBd*>(*ci);
		if(!atom)
			continue;
		if(!atom->HasSensors() || !atom->SensorsWorking())
			continue;
		if(atom->IsPirate())
			continue;	// Pirate cities do not warn anyone off.

		POLITICAL_STANCE stance = PoliticalStance(atom->EmpireId(), shipEmpire);
		switch(stance)
		{
		case POL_Empire:
			// Empire city overrides any other city found so far.
			if(shipLoc.Distance(atom->EnvLocation()) < atom->SensorRange())
				atcCity = atom;
			break;
		case POL_Friend:
		case POL_Neutral:
		case POL_Vassal:
			// Non-empire friendly city does not override city already found; it could be an empire city.
			if(!atcCity && shipLoc.Distance(atom->EnvLocation()) < atom->SensorRange())
				atcCity = atom;
			break;
		case POL_Enemy:
			// Enemy city does not override city already found to save the math. We don't care which one it is.
			if(!enemyCity && shipLoc.Distance(atom->EnvLocation()) < atom->SensorRange())
				enemyCity = atom;
			break;
		}
	}

	// Look for an ATC station and an enemy station that have scanners that can reach loc.
	DaAtomList vessels;
	FindVesselsRecursive(vessels);
	for(DaAtomList::const_iterator vi = vessels.cbegin(); vi != vessels.cend(); vi++)
	{
		const DaVessel* station = dynamic_cast<const DaVessel*>(*vi);
		if(!station)
			continue;
		if(!station->IsSpaceStation())
			continue;
		if(!station->HasSensors() || !station->SensorsWorking())
			continue;
		if(station->IsPirateWithFreeWill())
			continue;	// Pirate stations do not warn anyone off.

		POLITICAL_STANCE stance = PoliticalStance(station->EmpireId(), shipEmpire);
		switch(stance)
		{
		case POL_Empire:
			// Empire station overrides any other station found so far.
			if(shipLoc.Distance(station->EnvLocation()) < station->SensorRange())
				atcStation = station;
			break;
		case POL_Friend:
		case POL_Neutral:
		case POL_Vassal:
			// Non-empire friendly station does not override station already found; it could be an empire station.
			if(!atcStation && shipLoc.Distance(station->EnvLocation()) < station->SensorRange())
				atcStation = station;
			break;
		case POL_Enemy:
			// Enemy station does not override station already found to save the math. We don't care which one it is.
			if(!enemyStation && shipLoc.Distance(station->EnvLocation()) < station->SensorRange())
				enemyStation = station;
			break;
		}
	}
}

void DaSolarSystem::DetectWarpSignatureRecursive(const AuId& systemId, quint32 warpFactors, const AuPoint& galaxyLoc)
{
	// Systems do not detect their own emissions.
	if(Is(systemId))
		return;
	DaAtom::DetectWarpSignatureRecursive(systemId, warpFactors, galaxyLoc);
}

// Only valid on scene master. Only used to provide 'detected systems' in starfield information.
void DaSolarSystem::DetectedBy(quint32 empire, quint32 signalStrength)
{
	//qDebug() << "DaSolarSystem::DetectedBy" << Id() << Name() << "empire" << empire << "signalStrength" << signalStrength
		//<< "already explored" << IsExploredBy(empire) << "already detected" << DetectedSignalStrength(empire);
	//Q_ASSERT(g_Au.IsSceneMaster());
	// Add empire id to detected-by list.
	m_DetectedByLock.lockForWrite();
	unordered_map<quint32, AuSysDet_>::iterator di = m_DetectedBy.find(empire);
	if(di == m_DetectedBy.end())
		m_DetectedBy.insert(pair<quint32, AuSysDet_>(empire, AuSysDet_(signalStrength)));
	else
		(*di).second.UpdateSignalStrength(signalStrength);

	// Remove detections that are more than 48 hours old, for systems that stop broadcasting.
	di = m_DetectedBy.begin();
	while(di != m_DetectedBy.end())
	{
		if((*di).second.m_When.ElapsedSec() < 60*60*48)	// Check for detection within the past 48 hours.
			di++;	// Detection is fresh enough.
		else
			di = m_DetectedBy.erase(di);
	}

	m_DetectedByLock.unlock();
	SetModified(NOTIFY_Database);	// Detected system information is only stored by the master server.
}

void DaSolarSystem::ExploredBy(quint32 empire)
{
	if(!empire)
		return;	// Empire 0 does not explore systems.
	if(IsExploredBy(empire))
		return;

	// Add empire id to explored list.
	m_ExploredByLock.lockForWrite();
	m_ExploredBy.append(empire);
	m_ExploredByLock.unlock();

	// Only the scene worker responsible for this solar system updates the database.
	if(!g_Au.IsSceneWorker())
		return;

	if(IsOnlyStarFieldLoaded())
		return;

	SetModified(NOTIFY_All);
	emit SolarSystemExplored(Id(), empire);
}

void DaSolarSystem::ScannedBy(quint32 empire, HABITABILITY genHab, quint32 genSeed)
{
	if(!empire)
		return;	// Empire 0 does not scan systems.
	// Add empire id to explored list.
	m_ScannedByLock.lockForWrite();
	m_ScannedBy.insert(empire);
	m_ScannedByLock.unlock();

	if(g_Au.IsSceneMaster() || g_Au.IsSceneManager())
	{
		// The scene master may not have the genHab and genSeed values from the finalized solar system. The client sends
		// them to us as a convenience when a system is scanned. They need to accompany starmap data so the client can regen
		// the resources properly for the scan report.
		if(m_GenHab != genHab)
			qWarning() << "warning: DaSolarSystem::ScannedBy" << Id() << Name() << "my genHab" << m_GenHab
				<< "scanned genHab" << genHab;
		m_GenHab = genHab;
		m_GenSeed = genSeed;
	}

	// Only the scene worker responsible for this solar system updates the database.
	if(!g_Au.IsSceneWorker())
		return;

	if(IsOnlyStarFieldLoaded())
		return;

	SetModified(NOTIFY_All);
	emit SolarSystemScanned(Id(), empire, m_GenHab, m_GenSeed);
}

void DaSolarSystem::CommodityAvailable(COMMODITYID cid, const AuId& bdId, quint32 empireId)
{
	m_CommodityExchangeLock.lockForWrite();
	m_CommodityExchange.AddSupplier(cid, bdId, empireId);
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::CommodityNotAvailable(COMMODITYID cid, const AuId& bdId)
{
	m_CommodityExchangeLock.lockForWrite();
	m_CommodityExchange.RemoveSupplier(cid, bdId);
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::CommoditySuppliers(COMMODITYID cid, quint32 importEmpireId, AuIdList& suppliers)
{
	m_CommodityExchangeLock.lockForRead();
	m_CommodityExchange.ListSuppliers(cid, importEmpireId, suppliers);
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::CommoditySupplierUpdate()
{
	// We will use a list of all bds and cities so there are no locking issues.
	DaAtomList bdsAndCities;
	FindBdRecursive(bdsAndCities);
	m_CommodityExchangeLock.lockForWrite();
	for(DaAtomList::const_iterator bi = bdsAndCities.cbegin(); bi != bdsAndCities.cend(); bi++)
		(*bi)->CommoditySupplies(m_CommodityExchange);
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::UpdateTradeConnections()
{
	// We will use a list of all bds and cities so there are no locking issues.
	DaAtomList bds;
	FindBdRecursive(bds);

	// Must do all the ground connections first, so each bd knows if it is connected to a wharf and/or airport.
	for(DaAtomList::const_iterator bi = bds.cbegin(); bi != bds.cend(); bi++)
	{
		DaBd* bd = (DaBd*)*bi;
		bd->UpdateGroundTradeConnections();
	}

	// Now we can do the sea connections, so each bd knows if it is connected to a wharf.
	for(DaAtomList::const_iterator bi = bds.cbegin(); bi != bds.cend(); bi++)
	{
		DaBd* bd = (DaBd*)*bi;
		bd->UpdateSeaTradeConnections();
	}

	// Finally we can do the air/space connections, knowing wharf and airport status of all buildings.
	for(DaAtomList::const_iterator bi = bds.cbegin(); bi != bds.cend(); bi++)
	{
		DaBd* bd = (DaBd*)*bi;
		bd->UpdateOffWorldTradeConnections(bds);
	}
}

void DaSolarSystem::CommodityCantinaSupplies(QList<COMMODITYID>& cidsAvailable, const QHash<AuId, int>& tradeConnections) const
{
	m_CommodityExchangeLock.lockForRead();
	m_CommodityExchange.CantinaSupplies(cidsAvailable, tradeConnections);
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::CommodityHQSupplies(QList<COMMODITYID>& cidsAvailable, const QHash<AuId, int>& tradeConnections) const
{
	m_CommodityExchangeLock.lockForRead();
	m_CommodityExchange.MilitaryHQSupplies(cidsAvailable, tradeConnections);
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::CommodityAirBaseSupplies(QList<COMMODITYID>& cidsAvailable, const QHash<AuId, int>& tradeConnections) const
{
	m_CommodityExchangeLock.lockForRead();
	m_CommodityExchange.MilitaryAirBaseSupplies(cidsAvailable, tradeConnections);
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::CommodityDockSupplies(QList<COMMODITYID>& cidsAvailable, const QHash<AuId, int>& tradeConnections) const
{
	m_CommodityExchangeLock.lockForRead();
	m_CommodityExchange.MilitaryDockSupplies(cidsAvailable, tradeConnections);
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::CommodityMotorPoolSupplies(QList<COMMODITYID>& cidsAvailable, const QHash<AuId, int>& tradeConnections) const
{
	m_CommodityExchangeLock.lockForRead();
	m_CommodityExchange.MilitaryMotorPoolSupplies(cidsAvailable, tradeConnections);
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::CommodityGrocerySupplies(QList<COMMODITYID>& cidsAvailable, const QHash<AuId, int>& tradeConnections) const
{
	m_CommodityExchangeLock.lockForRead();
	m_CommodityExchange.GrocerySupplies(cidsAvailable, tradeConnections);
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::CommodityRetailSupplies(QList<COMMODITYID>& cidsAvailable, const QHash<AuId, int>& tradeConnections) const
{
	m_CommodityExchangeLock.lockForRead();
	m_CommodityExchange.RetailSupplies(cidsAvailable, tradeConnections);
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::CommodityFindSupplies(QList<COMMODITYID>& cidsAvailable, const QList<COMMODITYID>& cidsSought,
		const QHash<AuId, int>& tradeConnections) const
{
	m_CommodityExchangeLock.lockForRead();
	m_CommodityExchange.FindSupplies(cidsAvailable, cidsSought, tradeConnections);
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::CommodityHospitalSupplies(QList<COMMODITYID>& cidsAvailable, const QHash<AuId, int>& tradeConnections) const
{
	m_CommodityExchangeLock.lockForRead();
	m_CommodityExchange.HospitalSupplies(cidsAvailable, tradeConnections);
	m_CommodityExchangeLock.unlock();
}

bool DaSolarSystem::IsTickingContents() const
{
	if(IsDead() || IsDying())
		return true;	// Must return true to finish dying.

	// Skip ticking solar systems that are loaded only for the star field.
	// NOTE: This means they won't die if assigned a time to die and they won't be removed when "Kill"ed.
	if(IsOnlyStarFieldLoaded())
		return false;

	// This time needs to be at least one full minute because officers call SetLastVisited once per minute.
	// Ticking is needed to keep their spacecraft moving.
	m_LastOfficerVisitLock.lockForRead();
	bool v = !m_LastOfficerVisit.IsNull() && m_LastOfficerVisit.ElapsedSec() <= 60*3;
	m_LastOfficerVisitLock.unlock();
	if(v)
		return true;

	// People call SetLastPersonScene on their current solar system every time they get a scene sync in DtSceneServer::SyncClient.
	// Ticking is needed so thinks around them continue moving.
	m_LastPersonVisitLock.lockForRead();
	bool tickMe = m_LastPersonScene.isValid() && m_LastPersonScene.ElapsedSec() <= 60*3;
	m_LastPersonVisitLock.unlock();
	return tickMe;
}

quint64 DaSolarSystem::MemoryUsage() const
{
	quint64 mem = DaAtom::MemoryUsage();
	mem += sizeof(DaSolarSystem) - sizeof(DaAtom);
	if(m_CatalogNameLock.tryLockForRead())
	{
		mem += StringMemoryUsage(m_CatalogName);
		m_CatalogNameLock.unlock();
	}
	if(m_DetectedByLock.tryLockForRead())
	{
		mem += (sizeof(quint32) + sizeof(AuSysDet_)) * m_DetectedBy.size();
		m_DetectedByLock.unlock();
	}
	if(m_EmpiresPresentLock.tryLockForRead())
	{
		mem += (sizeof(quint32) + sizeof(AuElapsedTimer)) * m_EmpiresPresent.size();
		m_EmpiresPresentLock.unlock();
	}
	if(m_ExploredByLock.tryLockForRead())
	{
		mem += sizeof(quint32) * m_ExploredBy.capacity();
		m_ExploredByLock.unlock();
	}
	if(m_ScannedByLock.tryLockForRead())
	{
		mem += sizeof(quint32) * m_ScannedBy.capacity();
		m_ScannedByLock.unlock();
	}
	mem += sizeof(m_LastAvatarAccountActiveLock);
	mem += sizeof(m_LastAvatarAccountActive);
	if(m_NameLock.tryLockForRead())
	{
		mem += StringMemoryUsage(m_sName);
		m_NameLock.unlock();
	}
	if(m_WormholesLock.tryLockForRead())
	{
		mem += m_Wormholes.MemoryUsage();
		m_WormholesLock.unlock();
	}
	if(m_CommodityExchangeLock.tryLockForRead())
	{
		mem += m_CommodityExchange.MemoryUsage();
		m_CommodityExchangeLock.unlock();
	}
	return mem;
}

DaBd* DaSolarSystem::FindParentBdInEnv()
{
	return 0;	// I am the environment. The search stops here.
}

const DaBd* DaSolarSystem::FindParentBdInEnv() const
{
	return 0;	// I am the environment. The search stops here.
}

DaCapsule* DaSolarSystem::FindParentCapsuleInEnv()
{
	return 0;	// I am the environment. The search stops here.
}

const DaCapsule* DaSolarSystem::FindParentCapsuleInEnv() const
{
	return 0;	// I am the environment. The search stops here.
}

DaDesignBase* DaSolarSystem::FindParentDesignBaseInEnv()
{
	return 0;	// I am the environment. The search stops here.
}

const DaDesignBase* DaSolarSystem::FindParentDesignBaseInEnv() const
{
	return 0;	// I am the environment. The search stops here.
}

DaDesigner* DaSolarSystem::FindParentDesignerInEnv()
{
	return 0;	// I am the environment. The search stops here.
}

const DaDesigner* DaSolarSystem::FindParentDesignerInEnv() const
{
	return 0;	// I am the environment. The search stops here.
}

DaWorld* DaSolarSystem::FindParentPlanetInEnv()
{
	return 0;	// I am the environment. The search stops here.
}

const DaWorld* DaSolarSystem::FindParentPlanetInEnv() const
{
	return 0;	// I am the environment. The search stops here.
}

DaSolarSystem* DaSolarSystem::FindParentSolarSystemInEnv()
{
	return this;
}

const DaSolarSystem* DaSolarSystem::FindParentSolarSystemInEnv() const
{
	return this;
}

DaStar* DaSolarSystem::FindParentStarInEnv()
{
	return 0;	// I am the environment. The search stops here.
}

const DaStar* DaSolarSystem::FindParentStarInEnv() const
{
	return 0;	// I am the environment. The search stops here.
}

DaVessel* DaSolarSystem::FindParentVesselInEnv()
{
	return 0;	// I am the environment. The search stops here.
}

const DaVessel* DaSolarSystem::FindParentVesselInEnv() const
{
	return 0;	// I am the environment. The search stops here.
}

DaWorldLL* DaSolarSystem::FindParentWorldInEnv()
{
	return 0;	// I am the environment. The search stops here.
}

const DaWorldLL* DaSolarSystem::FindParentWorldInEnv() const
{
	return 0;	// I am the environment. The search stops here.
}

void DaSolarSystem::WarpEngaged(quint32 warpFactors)
{
	bool callSetModified = false;
	m_WarpSignatureLock.lock();
	quint32 oldSig = m_WarpSignature;
	m_WarpSignature += warpFactors;
	if(!m_LastWarpMod.isValid() || m_LastWarpMod.ElapsedMin() > 10)
	{
		m_LastWarpMod.restart();
		callSetModified = true;
	}
	m_WarpSignatureLock.unlock();
	if(callSetModified)
		SetModified(NOTIFY_Database);
	if(!oldSig)
		TickTock();
}

const DaSolarSystem* DaSolarSystem::FindParentSolarSystem() const
{
	return this;
}

DaSolarSystem* DaSolarSystem::FindParentSolarSystem()
{
	return this;
}

bool DaSolarSystem::HasPirateBase(quint32& empireId) const
{
	const DgData& gd = g_Au.LockDataForRead();
	AuId base = gd.PirateBaseInSystem(Id(), empireId);	// Check for existing pirate base in this system.
	g_Au.UnlockData();
	return !base.IsNull();
}

void DaSolarSystem::PirateBaseEncounter()
{
	quint32 empireId;
	//qDebug() << "DaSolarSystem::PirateBaseEncounter" << *this << "final" << IsFinal() << "hasBase" << HasPirateBase(empireId);
	if(!IsFinal())
	{
		//qDebug() << "DaSolarSystem::PirateBaseEncounter" << *this << "NOT final";
		return;		// This system is not final?!
	}
	if(HasPirateBase(empireId))
	{
		//qDebug() << "DaSolarSystem::PirateBaseEncounter" << *this << "pirate base already here, empire" << empireId;
		return;		// A base is already here.
	}
	// Don't spawn a pirate base while any non-pirate units are present.
	m_EmpiresPresentLock.lockForRead();
	bool epres = false;
	for(unordered_map<quint32, AuElapsedTimer>::const_iterator ei = m_EmpiresPresent.cbegin(); ei != m_EmpiresPresent.cend(); ei++)
		if(!DgEmpire::IsPirate((*ei).first))
		{
			epres = true;	// A non-pirate is present in this system.
			break;
		}
	m_EmpiresPresentLock.unlock();
	if(epres)
	{
		//qDebug() << "DaSolarSystem::PirateBaseEncounter" << *this << "no encounter, non-pirate empires present";
		return;
	}

	// Choose a world for our pirate base. It must be a world that can be claimed by the pirate empire.
	DaAtom* world = FindHabitableWorld(HABITABLE_System);
	if(!world)
		world = FindHabitableWorld(HABITABLE_Unspecified);
	if(!world)
	{
		// Nothing remotely habitable.
		DaAtomList planets;
		FindPlanetsRecursive(planets);
		if(planets.empty())
		{
			//qDebug() << "DaSolarSystem::PirateBaseEncounter" << *this << "no worlds at all";
			return;	// No worlds at all.
		}
		DaAtomList worlds;
		for(DaAtomList::const_iterator pi = planets.cbegin(); pi != planets.cend(); pi++)
		{
			DaWorldLL* llworld = dynamic_cast<DaWorldLL*>(*pi);
			if(!llworld)
				continue;	// Skip non ll worlds. We would already have found ringworlds in FindHabitableWorld.
			if(llworld->Hydrographics() > 90)
				continue;	// Skip water/lava worlds.
			if(llworld->IsGasGiant())
				continue;	// Skip gas giants.
			if(llworld->BdHere() ||
					llworld->BaseHere() ||
					llworld->HQHere())
				continue;	// Skip world with any cities, bases or buildings.
			if(llworld->FindVessel())
				continue;	// Skip world with any spacecraft in the atmosphere or in orbit.
			if(llworld->FindPersonOnLine())
				continue;	// Skip world with any person who is on line.
			worlds.append(llworld);
		}
		if(worlds.empty())
		{
			//qDebug() << "DaSolarSystem::PirateBaseEncounter" << *this << "no usable worlds";
			return;	// No usable worlds.
		}
		if(worlds.size() == 1)
			world = worlds.first();
		else
			world = worlds[g_Au.Dice().Roll(1, (unsigned int)worlds.size(), -1)];
	}
	DaWorldLL* llworld = dynamic_cast<DaWorldLL*>(world);
	if(!llworld)
	{
		//qDebug() << "DaSolarSystem::PirateBaseEncounter" << *this << "world" << *world << "is not an LL world?";
		return;
	}
	llworld->PirateBaseEncounter();
}

DaAtom::ATOM_TYPE DaSolarSystem::AtomType() const
{
	return ATOM_SolarSystem;
}

bool DaSolarSystem::StarMapSearch(const AuStarMapSystemSearch& search) const
{
	// Name already checked by caller.
	// Range already checked by caller.
	DaStar* star = FindPrimaryStar();
	if(!star)
		return false;	// wut? No primary?

	// Create a list of all the stars and planets in the solar system.
	DaAtomList starsAndPlanets;

	// Append the primary star to the list.
	starsAndPlanets.append(star);

	// Append companion stars to the list. They are always subordinate to the primary.
	star->ListStars(starsAndPlanets);

	if(search.m_Stars)
	{
		if(starsAndPlanets.size() < search.m_Stars)
			return false;	// Less stars than the caller wanted.
		// Tally what kinds of stars we have.
		bool blackHole = false;
		bool neutronStar = false;
		bool starTypeO = false;
		bool starTypeB = false;
		bool starTypeA = false;
		bool starTypeF = false;
		bool starTypeG = false;
		bool starTypeK = false;
		bool starTypeM = false;
		for(DaAtomList::const_iterator spi = starsAndPlanets.begin(); spi != starsAndPlanets.end(); spi++)
		{
			const DaStar* star = dynamic_cast<const DaStar*>(*spi);
			if(!star)
				continue;
			switch(DaStar::BaseType(star->StarType()))
			{
			case DaStar::TYPE_O:
				starTypeO = true;
				break;
			case DaStar::TYPE_B:
				starTypeB = true;
				break;
			case DaStar::TYPE_A:
				starTypeA = true;
				break;
			case DaStar::TYPE_F:
				starTypeF = true;
				break;
			case DaStar::TYPE_G:
				starTypeG = true;
				break;
			case DaStar::TYPE_K:
				starTypeK = true;
				break;
			case DaStar::TYPE_M:
				starTypeM = true;
				break;
			case DaStar::TYPE_SupermassiveBlackHole:
			case DaStar::TYPE_StellarBlackHole:
				blackHole = true;
				break;
			case DaStar::TYPE_NeutronStar:
				neutronStar = true;
				break;
			}
		}
		bool foundSun = (search.m_BlackHole && blackHole) ||
			(search.m_NeutronStar && neutronStar) ||
			(search.m_StarTypeO && starTypeO) ||
			(search.m_StarTypeB && starTypeB) ||
			(search.m_StarTypeA && starTypeA) ||
			(search.m_StarTypeF && starTypeF) ||
			(search.m_StarTypeG && starTypeG) ||
			(search.m_StarTypeK && starTypeK) ||
			(search.m_StarTypeM && starTypeM);
		if(!foundSun)
			return false;
	}

	// Append all planets and moons to the list.
	star->FindPlanetsRecursive(starsAndPlanets);

	// Worlds
	if(search.m_Worlds)
	{
		// Tally what kinds of worlds we have.
		bool gasGiantInferno = false;
		bool gasGiantInner = false;
		bool gasGiantHabitable = false;
		bool gasGiantOuter = false;
		bool gasGiantFrigid = false;
		int globeInferno = 0;
		int globeInner = 0;
		int globeHabitable = 0;
		int globeOuter = 0;
		int globeFrigid = 0;
		bool ringInferno = false;
		bool ringInner = false;
		bool ringHabitable = false;
		bool ringOuter = false;
		bool ringFrigid = false;
		int ringworldArcs = 0;
		int worlds = 0;
		for(DaAtomList::const_iterator spi = starsAndPlanets.begin(); spi != starsAndPlanets.end(); spi++)
		{
			const DaWorld* world = dynamic_cast<const DaWorld*>(*spi);
			if(!world)
				continue;	// a sun?
			const DaWorldGasGiant* gg = dynamic_cast<const DaWorldGasGiant*>(world);
			if(gg)
			{
				switch(gg->OrbitZone())
				{
				case OZONE_Inferno:
					gasGiantInferno = true;
					break;
				case OZONE_Inner:
					gasGiantInner = true;
					break;
				case OZONE_Habitable:
					gasGiantHabitable = true;
					break;
				case OZONE_Outer:
					gasGiantOuter = true;
					break;
				case OZONE_Frigid:
				case OZONE_Penumbral:
					gasGiantFrigid = true;
					break;
				case OZONE_DeepSpace:
					break;
				}
				worlds++;
			}
			const DaWorldRing* ring = dynamic_cast<const DaWorldRing*>(world);
			if(ring)
			{
				switch(ring->OrbitZone())
				{
				case OZONE_Inferno:
					ringInferno = true;
					break;
				case OZONE_Inner:
					ringInner = true;
					break;
				case OZONE_Habitable:
					ringHabitable = true;
					break;
				case OZONE_Outer:
					ringOuter = true;
					break;
				case OZONE_Frigid:
				case OZONE_Penumbral:
					ringFrigid = true;
					break;
				case OZONE_DeepSpace:
					break;
				}
				worlds++;
			}
			const DaWorldGlobe* globe = dynamic_cast<const DaWorldGlobe*>(world);
			if(globe)
			{
				switch(globe->OrbitZone())
				{
				case OZONE_Inferno:
					if(globeInferno < globe->Radius100km())
						globeInferno = globe->Radius100km();		// Remember size of largest globe in the zone.
					break;
				case OZONE_Inner:
					if(globeInner < globe->Radius100km())
						globeInner = globe->Radius100km();			// Remember size of largest globe in the zone.
					break;
				case OZONE_Habitable:
					if(globeHabitable < globe->Radius100km())
						globeHabitable = globe->Radius100km();		// Remember size of largest globe in the zone.
					break;
				case OZONE_Outer:
					if(globeOuter < globe->Radius100km())
						globeOuter = globe->Radius100km();			// Remember size of largest globe in the zone.
					break;
				case OZONE_Frigid:
				case OZONE_Penumbral:
					if(globeFrigid < globe->Radius100km())
						globeFrigid = globe->Radius100km();			// Remember size of largest globe in the zone.
					break;
				case OZONE_DeepSpace:
					break;
				}
				worlds++;
			}
			const DaWorldRingSection* rw = dynamic_cast<const DaWorldRingSection*>(world);
			if(rw)
			{
				ringworldArcs++;
				if(rw->SectionIndex() == 0)
					worlds++;	// Count one world for each entire ringworld by counting arc section 0, which is the control center.
			}
		}

		if(search.m_GasGiantInferno ||
				search.m_GasGiantInner ||
				search.m_GasGiantHabitable ||
				search.m_GasGiantOuter ||
				search.m_GasGiantFrigid)
		{
			// Gas giant sought.
			bool ggok = false;
			if(search.m_GasGiantInferno && gasGiantInferno)
				ggok = true;
			if(search.m_GasGiantInner && gasGiantInner)
				ggok = true;
			if(search.m_GasGiantHabitable && gasGiantHabitable)
				ggok = true;
			if(search.m_GasGiantOuter && gasGiantOuter)
				ggok = true;
			if(search.m_GasGiantFrigid && gasGiantFrigid)
				ggok = true;
			if(!ggok)
				return false;
		}

		if(search.m_GlobeInferno ||
				search.m_GlobeInner ||
				search.m_GlobeHabitable ||
				search.m_GlobeOuter ||
				search.m_GlobeFrigid)
		{
			// Globe sought.
			bool glok = false;
			if(search.m_GlobeInferno && globeInferno >= search.m_GlobeInferno)
				glok = true;
			if(search.m_GlobeInner && globeInner >= search.m_GlobeInner)
				glok = true;
			if(search.m_GlobeHabitable && globeHabitable >= search.m_GlobeHabitable)
				glok = true;
			if(search.m_GlobeOuter && globeOuter >= search.m_GlobeOuter)
				glok = true;
			if(search.m_GlobeFrigid && globeFrigid >= search.m_GlobeFrigid)
				glok = true;
			if(!glok)
				return false;
		}

		if(search.m_RingInferno ||
				search.m_RingInner ||
				search.m_RingHabitable ||
				search.m_RingOuter ||
				search.m_RingFrigid)
		{
			// Ring sought.
			bool rok = false;
			if(search.m_RingInferno && ringInferno)
				rok = true;
			if(search.m_RingInner && ringInner)
				rok = true;
			if(search.m_RingHabitable && ringHabitable)
				rok = true;
			if(search.m_RingOuter && ringOuter)
				rok = true;
			if(search.m_RingFrigid && ringFrigid)
				rok = true;
			if(!rok)
				return false;
		}

		// Ringworlds
		if(search.m_RingworldArcs && ringworldArcs < search.m_RingworldArcs)
			return false;

		// Worlds in general
		if(search.m_Worlds && worlds < search.m_Worlds)
			return false;
	}

	// Natural resources
	if(!search.m_NaturalResources.empty())
	{
		if(search.m_AndOr)
		{
			// Must find at least one of the desired natural resources at the minimum Q.
			bool nifound = false;
			for(QList<int>::const_iterator ni = search.m_NaturalResources.cbegin(); ni != search.m_NaturalResources.cend(); ni++)
			{
				// Determine if any star or planet has the natural resource.
				for(DaAtomList::const_iterator spi = starsAndPlanets.begin(); spi != starsAndPlanets.end(); spi++)
					if((*spi)->FindNaturalResource((COMMODITYID)*ni, search.m_MinQ))
					{
						nifound = true;	// The natural resource was found in this system, at the minimum Q.
						break;
					}
				if(nifound)
					break;
			}
			if(!nifound)
				return false;	// None of the natural resources was found in this system, at the minimum Q.
		}
		else
		{
			// Must find all desired natural resources at the minimum Q.
			for(QList<int>::const_iterator ni = search.m_NaturalResources.cbegin(); ni != search.m_NaturalResources.cend(); ni++)
			{
				// Determine if any star or planet has the natural resource.
				bool nifound = false;
				for(DaAtomList::const_iterator spi = starsAndPlanets.begin(); spi != starsAndPlanets.end(); spi++)
					if((*spi)->FindNaturalResource((COMMODITYID)*ni, search.m_MinQ))
					{
						nifound = true;
						break;
					}
				if(!nifound)
					return false;	// The natural resource was not found in this system, at the minimum Q.
			}
		}
	}

	// Ran the gauntlet so this system matches the star map search.
	return true;
}

void DaSolarSystem::operator>>(QDataStream& out) const
{
	DaAtom::operator>>(out);
	quint8 ver = 1;
	quint8 verGenHab = (ver << 4) | GenHabWire();

	out << m_Final;
	out << verGenHab;
	out << m_GenSeed;
	out << m_HighestQShip;
	out << m_isOnlyStarFieldLoaded;
	out << m_StrongGravity;
	out << m_WormholesFinalized;

	m_HengeDestLock.lock();
	out << m_HengeDest;
	m_HengeDestLock.unlock();

	m_LastAvatarAccountActiveLock.lock();
	out << m_LastAvatarAccountActive;
	m_LastAvatarAccountActiveLock.unlock();

	m_CatalogNameLock.lockForRead();
	out << m_CatalogName;
	out << m_CatalogNameValid;
	m_CatalogNameLock.unlock();

	m_DetectedByLock.lockForRead();
	out << (quint32)m_DetectedBy.size();
	for(unordered_map<quint32, AuSysDet_>::const_iterator di = m_DetectedBy.cbegin(); di != m_DetectedBy.cend(); di++)
	{
		out << (*di).first;
		out << (*di).second;
	}
	m_DetectedByLock.unlock();

	m_EmpiresPresentLock.lockForRead();
	out << (quint32)m_EmpiresPresent.size();
	for(unordered_map<quint32, AuElapsedTimer>::const_iterator ei = m_EmpiresPresent.cbegin(); ei != m_EmpiresPresent.cend(); ei++)
	{
		out << (*ei).first;
		AuTime tm;
		out << tm;
	}
	m_EmpiresPresentLock.unlock();

	m_ExploredByLock.lockForRead();
	out << m_ExploredBy;
	m_ExploredByLock.unlock();

	m_ScannedByLock.lockForRead();
	out << m_ScannedBy;
	m_ScannedByLock.unlock();

	m_LastFlagInfluenceLock.lockForRead();
	out << m_LastFlagInfluence;
	m_LastFlagInfluenceLock.unlock();

	m_LastOfficerVisitLock.lockForRead();
	AuTime lastOfficerMod;
	out << lastOfficerMod;
	out << m_LastOfficerVisit;
	m_LastOfficerVisitLock.unlock();

	m_LastPersonVisitLock.lockForRead();
	AuTime lastPersonMod;
	out << lastPersonMod;
	AuTime lastPersonScene;
	out << lastPersonScene;
	out << m_LastPersonVisit;
	m_LastPersonVisitLock.unlock();

	m_LastPirateLock.lockForRead();
	AuTime lastPirateShip;
	out << lastPirateShip;
	AuTime lastPirateStation;
	out << lastPirateStation;
	m_LastPirateLock.unlock();

	m_NameLock.lockForRead();
	out << m_sName;
	m_NameLock.unlock();

	m_WarpSignatureLock.lock();
	AuTime lastWarpMod;
	out << lastWarpMod;
	out << m_WarpSignature;
	m_WarpSignatureLock.unlock();

	m_StarLightLock.lockForRead();
	out << m_StarLight;
	m_StarLightLock.unlock();

	m_WormholesLock.lockForRead();
	out << m_Wormholes;
	m_WormholesLock.unlock();

	m_CommodityExchangeLock.lockForRead();
	out << m_CommodityExchange;
	m_CommodityExchangeLock.unlock();
}

void DaSolarSystem::operator<<(QDataStream& in)
{
	DaAtom::operator<<(in);
	quint8 verGenHab;
	in >> m_Final;
	in >> verGenHab;
	m_GenHab = (HABITABILITY)(verGenHab & 0x07);
	m_CompanionsDescending = (verGenHab & c_GenHabDescending) != 0;
	quint8 ver = verGenHab >> 4;
	in >> m_GenSeed;
	in >> m_HighestQShip;
	in >> m_isOnlyStarFieldLoaded;
	in >> m_StrongGravity;
	in >> m_WormholesFinalized;

	if(ver >= 1)
	{
		m_HengeDestLock.lock();
		in >> m_HengeDest;
		m_HengeDestLock.unlock();
	}

	m_LastAvatarAccountActiveLock.lock();
	in >> m_LastAvatarAccountActive;
	m_LastAvatarAccountActiveLock.unlock();

	m_CatalogNameLock.lockForWrite();
	in >> m_CatalogName;
	in >> m_CatalogNameValid;
	m_CatalogNameLock.unlock();

	m_DetectedByLock.lockForWrite();
	m_DetectedBy.clear();
	quint32 ui32;
	in >> ui32;
	while(ui32--)
	{
		quint32 id;
		AuSysDet_ d;
		in >> id;
		in >> d;
		m_DetectedBy.insert(pair<quint32, AuSysDet_>(id, d));
	}
	m_DetectedByLock.unlock();

	m_EmpiresPresentLock.lockForWrite();
	m_EmpiresPresent.clear();
	in >> ui32;
	while(ui32--)
	{
		quint32 id;
		AuTime t;
		in >> id;
		in >> t;
		m_EmpiresPresent.insert(pair<quint32, AuElapsedTimer>(id, AuElapsedTimer::Now()));
	}
	m_EmpiresPresentLock.unlock();

	m_ExploredByLock.lockForWrite();
	in >> m_ExploredBy;
	m_ExploredByLock.unlock();

	m_ScannedByLock.lockForWrite();
	in >> m_ScannedBy;
	m_ScannedByLock.unlock();

	m_LastFlagInfluenceLock.lockForWrite();
	in >> m_LastFlagInfluence;
	m_LastFlagInfluenceLock.unlock();

	m_LastOfficerVisitLock.lockForWrite();
	AuTime lastOfficerMod;
	in >> lastOfficerMod;
	in >> m_LastOfficerVisit;
	m_LastOfficerVisitLock.unlock();

	m_LastPersonVisitLock.lockForWrite();
	AuTime lastPersonMod;
	in >> lastPersonMod;
	AuTime lastPersonScene;
	in >> lastPersonScene;
	in >> m_LastPersonVisit;
	m_LastPersonVisitLock.unlock();

	m_LastPirateLock.lockForWrite();
	AuTime lastPirateShip;
	in >> lastPirateShip;
	AuTime lastPirateStation;
	in >> lastPirateStation;
	m_LastPirateLock.unlock();

	m_NameLock.lockForWrite();
	in >> m_sName;
	m_NameLock.unlock();

	m_WarpSignatureLock.lock();
	AuTime lastWarpMod;
	in >> lastWarpMod;
	in >> m_WarpSignature;
	m_WarpSignatureLock.unlock();

	m_StarLightLock.lockForWrite();
	in >> m_StarLight;
	m_StarLightLock.unlock();

	m_WormholesLock.lockForWrite();
	in >> m_Wormholes;
	m_WormholesLock.unlock();

	m_CommodityExchangeLock.lockForWrite();
	in >> m_CommodityExchange;
	m_CommodityExchangeLock.unlock();
}

bool DaSolarSystem::IsSystem(const QString& systemName, GALAXY galaxy, HABITABILITY genHab, quint32 genSeed, bool isCoreBlackHole,
		const AuPoint& systemLoc, float starLight)
{
	Q_UNUSED(galaxy);
	Q_UNUSED(isCoreBlackHole);
	Q_UNUSED(starLight);
	if(systemName != Name())
	{
#if !defined(QT_NO_DEBUG)
		qDebug() << "DaSolarSystem::IsSystem" << *this << "systemName" << systemName << "differs from Name()" << Name();
#endif
		return false;
	}
	/* System prepared for scan does not retain this information.
	if(galaxy != Galaxy())
	{
#if !defined(QT_NO_DEBUG)
		qDebug() << "DaSolarSystem::IsSystem" << *this << "galaxy" << galaxy << "differs from Galaxy()" << Galaxy();
#endif
		return false;
	}
	*/
	if((quint8)genHab != GenHabWire())
	{
#if !defined(QT_NO_DEBUG)
		qDebug() << "DaSolarSystem::IsSystem" << *this << "genHab" << galaxy << "differs from m_GenHab" << m_GenHab;
#endif
		return false;
	}
	if(genSeed != m_GenSeed)
	{
#if !defined(QT_NO_DEBUG)
		qDebug() << "DaSolarSystem::IsSystem" << *this << "genSeed" << galaxy << "differs from m_GenSeed" << m_GenSeed;
#endif
		return false;
	}
	/* System prepared for scan does not retain this information.
	if(isCoreBlackHole != IsCoreBlackHole())
	{
#if !defined(QT_NO_DEBUG)
		qDebug() << "DaSolarSystem::IsSystem" << *this << "galaxy" << galaxy << "differs from Galaxy()" << Galaxy();
#endif
		return false;
	}
	*/
	// systemLoc is in galaxy coordinates. Convert to sector coordinates.
	AuPoint sectorLoc(systemLoc);
	sectorLoc.Round(10.);
	AuPoint systemLocSector = systemLoc - sectorLoc;
	if(systemLocSector != Location())
	{
#if !defined(QT_NO_DEBUG)
		qDebug() << "DaSolarSystem::IsSystem" << *this << "systemLoc" << systemLoc << "differs from Location()" << Location();
#endif
		return false;
	}
	/* System prepared for scan does not retain this information.
	if(starLight != StarLight())
	{
#if !defined(QT_NO_DEBUG)
		qDebug() << "DaSolarSystem::IsSystem" << *this << "starLight" << starLight << "differs from StarLight()" << StarLight();
#endif
		return false;
	}
	*/
	return true;
}

AuTime DaSolarSystem::AsteroidImpactTime(const AuId& targetId, AuPoint& asteroidLoc) const
{
	const DaAsteroid* roid = FindAsteroidRecursive(targetId);
	if(!roid)
		return AuTime();
	asteroidLoc = roid->EnvLocation();
	return roid->TargetTime();
}

void DaSolarSystem::AvatarAccountActiveRecursive(const AuIdList& land)
{
	if(IsOnlyStarFieldLoaded())
		return;
	if(!land.contains(Id()))
		return;
	// Nobody below me cares. DaAtom::AvatarAccountActiveRecursive(land);
	if(IsDead())
		return;

	// An avatar whose home is in this system has pinged that its account is active.
	//qDebug() << "DaSolarSystem::AvatarAccountActiveRecursive" << *this;
	SetLastAvatarAccountActive();
	SetModified(NOTIFY_Database);
}

float DaSolarSystem::AsteroidBeltDensity(const AuPoint& envLoc) const
{
	return AsteroidBeltDensityRecursive(envLoc);
}

AuPoint DaSolarSystem::GalaxyLoc() const
{
	const DaGalaxy* galaxy = FindParentGalaxy();
	if(!galaxy)
		return AuPoint(0,0);

	// This location will be in parsecs. System locations are rounded to one decimal place so we don't expect 1/100th's.
	AuPoint gloc;
	GetLocationRelativeToParent(gloc, galaxy);
	return gloc;
}

const DaStar* DaSolarSystem::FindDestinationStar(const AuId& id, const QString& name) const
{
	const DaAtom* star = FindIdRecursive(id);
	if(star)
		return dynamic_cast<const DaStar*>(star);

	// Didn't find it by id, try the name.
	star = FindPrimaryStar();
	if(!star)
		return 0;
	if(star->Name() == name)
		return dynamic_cast<const DaStar*>(star);

	DaAtomList stars;
	((const DaStar*)star)->ListStars(stars);
	for(DaAtomList::const_iterator si = stars.begin(); si != stars.end(); si++)
	{
		star = *si;
		if(star->Name() == name)
			return dynamic_cast<const DaStar*>(star);
	}
	
	return 0;
}

const DaWorld* DaSolarSystem::FindDestinationWorld(const AuId& id, const QString& name) const
{
	const DaAtom* world = FindIdRecursive(id);
	if(world)
		return dynamic_cast<const DaWorld*>(world);

	DaAtomList planets;
	FindPlanetsRecursive(planets);

	// First pass, compare literal planet names.
	for(DaAtomList::const_iterator pi = planets.cbegin(); pi != planets.cend(); pi++)
	{
		const DaWorld* world = (const DaWorld*)(*pi);
		if(world->Name() == name)
			return world;
	}

	// Second pass, compare catalog names in case the order was created using system scan data. This takes more work.
	QString myCat(CatalogName());
	QString myName(Name());
	for(DaAtomList::const_iterator pi = planets.cbegin(); pi != planets.cend(); pi++)
	{
		const DaWorld* world = (const DaWorld*)(*pi);
		if(world->DefaultName(myCat) == name || world->DefaultName(myName) == name)
			return world;
	}

	return 0;
}

bool DaSolarSystem::CouldHaveRingworld() const
{
	if(GenHab() == HABITABLE_EmptySystem)
		return false;

	AuDice dice(m_GenSeed);
	// Determine the general nature of the system: solitary, binary, or trinary
	// The core is always at least a binary, so blackhole always has a companion star.
	bool isCoreBlackHole = IsCoreBlackHole();
	int lNature = dice.Roll(2,6, isCoreBlackHole ? 6 : 0);	// +6 guarantees a secondary star.
	bool isStellarBlackHole = false;
	if(!isCoreBlackHole && m_GenHab == HABITABLE_System)
	{
		// Check to see if this is a stellar black hole system.
		int nat = dice.Roll(1,100);
		if(nat <= 2)	// 2% chance?
		{
			isStellarBlackHole = true;
			lNature = dice.Roll(2,6, 6);	// +6 guarantees a secondary star.
		}
	}
	int lStars;
	if(lNature >= 12)
		lStars = 3;	// trinary system
	else if(lNature >= 8)
		lStars = 2;	// binary system
	else
		lStars = 1;	// solitary system

	GALAXY galaxy = Galaxy();
	DaAtomList starsInSystem;
	int lCompTypeMod=0,lCompSizeMod=0;
	DaStar* pPrimary = 0;
	QList<int> starNumbers;
	for(int lStar=0; lStar<lStars; lStar++)
	{
		DaStar* pStar = new DaStar;
		starsInSystem.append(pStar);
		if(lStar == 0)
		{
			// primary star
			pPrimary = pStar;
			if(isCoreBlackHole)
			{
				// Create the black hole star.
				pStar->GenSupermassiveBlackHole(dice, galaxy, lCompTypeMod, lCompSizeMod);

				// Init orbit zones now that we know the type and size of the star.
				pStar->InitBlackHoleZones(galaxy);
			}
			else if(isStellarBlackHole)
			{
				// Create the black hole star.
				pStar->GenStellarBlackHole(dice, lCompTypeMod, lCompSizeMod);

				// Init orbit zones now that we know the type and size of the star.
				pStar->InitBlackHoleZones(GALAXY_Count);
			}
			else
			{
				// 1% chance for a neutron star
				if(m_GenHab == HABITABLE_System && dice.Roll(1,100) <= 1)
					pStar->GenNeutronStar(dice, lCompTypeMod, lCompSizeMod);
				else
				{
					lCompTypeMod = pStar->GenPrimaryType(dice);
					dice.Random();
					lCompSizeMod = pStar->GenPrimarySize(dice);
				}
				pStar->InitZones();		// Init orbit zones now that we know the type and size of the star.
			}
		}
		else
		{
			// Companion stars orbit the primary.
			int companion;
			if(m_GenHab == HABITABLE_System && (pPrimary->IsAnyBlackHole() || pPrimary->IsNeutronStar()))
				companion = lStar;	// Push companions of black holes and neutron stars farther out.
			else
				companion = lStar-1;
			char chCompanionOrbit = pPrimary->GenCompanionOrbit(dice, companion);
			dice.Random();
			Q_ASSERT(chCompanionOrbit >= 0);
			pStar->SetOrbit(chCompanionOrbit);

			// Determine maximum number of orbits.
			// Minimum orbit that can be occupied by the companion star.
			char chMinOrb = pPrimary->MinOrbitAvailableFrom(chCompanionOrbit);
			// Maximum number of orbits for companion.
			char chCompMaxOrbits = chCompanionOrbit - chMinOrb;
			if(chCompMaxOrbits > chCompanionOrbit/2)
			{
				chCompMaxOrbits = chCompanionOrbit/2;
				chMinOrb = chCompanionOrbit - chCompMaxOrbits;
			}
			pStar->SetMaxOrbits(chCompMaxOrbits);

			// Generate a companion star that fits within the orbit space available.
			do
			{
				// 1% chance for a neutron star
				if(m_GenHab == HABITABLE_System && dice.Roll(1,100) <= 1)
					pStar->GenNeutronStar(dice, lCompTypeMod, lCompSizeMod);
				else
				{
					pStar->GenCompanionType(dice, lCompTypeMod);
					dice.Random();
					pStar->GenCompanionSize(dice, lCompSizeMod);
				}
				pStar->InitZones();		// Init orbit zones now that we know the type and size of the star.
			}
			while(pStar->RadiusInOrbits() > chCompMaxOrbits);

			// reserve orbit zones around parent
			// max orbit this star might use around primary.
			char chMaxOrb = chCompanionOrbit + chCompMaxOrbits;
			pPrimary->ReserveZones(chMinOrb, chMaxOrb);
		}
		if(m_GenHab == HABITABLE_System)
			pStar->ApplyExoticType(m_GenSeed, lStar);
	}

	// Check for ringworlds around the stars in the system.
	bool couldHave = false;
	for(DaAtomList::const_iterator it = starsInSystem.cbegin(); it != starsInSystem.cend(); it++)
	{
		DaStar* star = (DaStar*)*it;
		if(star->CouldHaveRingworld(GenSeed(), starsInSystem))
		{
			couldHave = true;
			break;
		}
	}

	// Delete our star clones.
	starsInSystem.DeleteContents();
	return couldHave;
}

//static
GALAXY DaSolarSystem::WormholeDestGalaxy(GALAXY fromGalaxy, const AuPoint& vecToDest)
{
	for(int gcon=0; gcon<s_GConCount; gcon++)
		if(s_GConns[gcon].m_FromGalaxy == fromGalaxy)
			if(s_GConns[gcon].m_VecToDest == vecToDest)
				return s_GConns[gcon].m_ToGalaxy;

#if !defined(QT_NO_DEBUG)
	qDebug() << "DaSolarSystem::WormholeDestGalaxy fromGalaxy" << GalaxyName(fromGalaxy) << "vec" << vecToDest << "NO DEST GALAXY";
	for(int gcon=0; gcon<s_GConCount; gcon++)
		if(s_GConns[gcon].m_FromGalaxy == fromGalaxy)
			qDebug() << " toGalaxy" << GalaxyName(s_GConns[gcon].m_ToGalaxy) << "vec" << s_GConns[gcon].m_VecToDest;
#endif
	return GALAXY_Count;
}

// This function only gets called in solo play and on scene worker servers.
void DaSolarSystem::RememberHengeDestination(const AuId& mySectorId,
		const AuId& fromSysId, quint8 fromSun, quint8 fromShadowPanels, quint8 fromArcSegment,
		ATOM_TYPE worldAtomType, const QString& worldCatName, const QString& worldName,
		const AuGlobeLLF& hengLL, bool hasBreathableAtm, ORBITZONE orbitZone, bool outsideCity,
		quint8 toSun, quint8 toArcSegment)
{
	if(IsFinal())
		return;		// n/a for finalized systems.
	m_HengeDestLock.lock();

	// Remove any entry that this new one replaces.
	QList<AuHengeDest_>::iterator hi = m_HengeDest.begin();
	while(hi != m_HengeDest.end())
	{
		if((*hi).IsHenge(mySectorId, fromSysId, fromSun, fromShadowPanels, fromArcSegment, toSun, toArcSegment))
			hi = m_HengeDest.erase(hi);
		else
			hi++;
	}

	// Add the new henge entry.
	AuHengeDest_ hd(mySectorId,
			fromSysId, fromSun, fromShadowPanels, fromArcSegment,
			worldAtomType, worldCatName, worldName,
			hengLL, hasBreathableAtm, orbitZone, outsideCity,
			toSun, toArcSegment);
	m_HengeDest.append(hd);

	m_HengeDestLock.unlock();
	SetModified(NOTIFY_Database);
}

void DaSolarSystem::CreateHengeDestinations()
{
	//Q_ASSERT(IsFinal());
	m_HengeDestLock.lock();
	QList<AuHengeDest_> hengeDest(m_HengeDest);
	m_HengeDest.clear();
	m_HengeDestLock.unlock();

	for(QList<AuHengeDest_>::const_iterator hi = hengeDest.cbegin(); hi != hengeDest.cend(); hi++)
		HengeCreated((*hi).m_FromSysId, (*hi).m_FromSun, (*hi).m_FromShadowPanels, (*hi).m_FromArcSegment, (*hi).m_ToSun,
				(*hi).m_ToArcSegment);
}


bool DaSolarSystem::WormholesReady()
{
	if(!m_WormholesPositioned && !IsOnlyStarFieldLoaded() && !g_Au.IsSceneClient())
		if(PositionWormholesOnce())
			SetModified();
	return m_WormholesPositioned;
}

bool DaSolarSystem::PositionWormholesOnce()
{
	static QMutex s_PositionLock;
	QMutexLocker lock(&s_PositionLock);
	if(m_WormholesPositioned)
		return false;
	return PositionWormholes();
}

bool DaSolarSystem::FindRouteWormholeTo(const AuId& toSystem, bool negativeOk, AuPoint& loc) const
{
	m_WormholesLock.lockForRead();
	for(AuWormholeArray::const_iterator it = m_Wormholes.cbegin(); it != m_Wormholes.cend(); it++)
	{
		if(!negativeOk && (*it).DrivePolarity() == AuWormhole::Negative)
			continue;
		else if((*it).DrivePolarity() != AuWormhole::Positive && (*it).DrivePolarity() != AuWormhole::Negative)
			continue;
		if((*it).ToSystem() == toSystem)
		{
			loc = (*it).Location(this);
			m_WormholesLock.unlock();
			return true;
		}
	}
	m_WormholesLock.unlock();
	return false;
}
