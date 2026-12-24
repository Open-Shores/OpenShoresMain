// Copyright (c) 2026 OpenShores

#ifndef VekTarRoster_H
#define VekTarRoster_H

#include <cmath>
#include <cstdio>

enum VEKTAR_SHIP
{
	VEKTAR_Raider,
	VEKTAR_Mote,
	VEKTAR_Lancer,
	VEKTAR_Gunship,
	VEKTAR_Carrier,
	VEKTAR_Battleship,
	VEKTAR_Dreadnought,
	VEKTAR_ShipCount
};

enum VEKTAR_TIER
{
	VEKTAR_TierDeepCore,
	VEKTAR_TierInnerCore,
	VEKTAR_TierBand,
	VEKTAR_TierOuter,
	VEKTAR_TierRim,
	VEKTAR_TierCount
};

enum VEKTAR_KIND
{
	VEKTAR_KindNone,
	VEKTAR_KindProbe,
	VEKTAR_KindSwarm,
	VEKTAR_KindRaid
};

#define VEKTAR_FLEET_MAX			10
#define VEKTAR_RAIDERS_MAX			3
#define VEKTAR_CARRIER_ESCORT		2
#define VEKTAR_CARRIER_PERCENT		25
#define VEKTAR_BATTLESHIP_PERCENT	10
#define VEKTAR_DREADNOUGHT_PERCENT	10
#define VEKTAR_LANCER_WEIGHT		6
#define VEKTAR_GUNSHIP_WEIGHT		3
#define VEKTAR_CARRIER_LAUNCH_MIN	30
#define VEKTAR_CARRIER_MOTES_MAX	4
#define VEKTAR_REGEN_PERCENT		1
#define VEKTAR_COMMAND_REGEN_ESCORT	1
#define VEKTAR_COMMAND_REGEN_WARSHIP	2
#define VEKTAR_COMMAND_SCAN_SEC		60
#define VEKTAR_COMMAND_FORGET_SEC	600
#define VEKTAR_COMMAND_SYSTEMS_MAX	256
#define VEKTAR_COMMAND_STUN_SEC		30
#define VEKTAR_BATTLESHIP_RETARGET_MIN	2
#define VEKTAR_BATTLESHIP_SWITCH_RATIO	1.5
#define VEKTAR_CAPITAL_LIFE_MIN		180

class VekTarFleet
{
public:
	int m_Kind;
	int m_Count[VEKTAR_ShipCount];

	VekTarFleet() : m_Kind(VEKTAR_KindNone)
	{
		for(int t=0; t<VEKTAR_ShipCount; t++)
			m_Count[t] = 0;
	}

	int Total() const
	{
		int n = 0;
		for(int t=0; t<VEKTAR_ShipCount; t++)
			n += m_Count[t];
		return n;
	}
};

class VekTarRoster
{
public:
	enum { RoleExplorer = 1, RoleFreighter = 2, RoleMilitary = 3 };

	static int Role(int type)
	{
		static const int roles[VEKTAR_ShipCount] =
		{
			RoleExplorer, RoleExplorer, RoleMilitary, RoleMilitary, RoleFreighter, RoleMilitary, RoleMilitary
		};
		return roles[type];
	}

	static int Slot(int type)
	{
		static const int positions[VEKTAR_ShipCount] = { 1, 0, 0, 1, 0, 2, 3 };
		return positions[type];
	}

	static unsigned Unlocked(int tier)
	{
		static const unsigned masks[VEKTAR_TierCount] =
		{
			(1u << VEKTAR_Mote) | (1u << VEKTAR_Lancer) | (1u << VEKTAR_Gunship) | (1u << VEKTAR_Carrier) |
				(1u << VEKTAR_Battleship) | (1u << VEKTAR_Dreadnought),
			(1u << VEKTAR_Mote) | (1u << VEKTAR_Lancer) | (1u << VEKTAR_Gunship) | (1u << VEKTAR_Carrier) |
				(1u << VEKTAR_Battleship),
			(1u << VEKTAR_Mote) | (1u << VEKTAR_Lancer) | (1u << VEKTAR_Gunship),
			(1u << VEKTAR_Raider) | (1u << VEKTAR_Mote),
			(1u << VEKTAR_Raider)
		};
		return masks[tier];
	}

	static int WarshipCap(int tier)
	{
		if(tier == VEKTAR_TierDeepCore)
			return 5;
		if(tier == VEKTAR_TierInnerCore)
			return 4;
		return 3;
	}

	static const char* LogName(int type)
	{
		static const char* names[VEKTAR_ShipCount] =
		{
			"Buzzer", "Mote", "Lancer", "Gunship", "Carrier", "Battleship", "Dreadnought"
		};
		return names[type];
	}

	static const char* TypeLogName(int type)
	{
		if(type < 0 || type >= VEKTAR_ShipCount)
			return "";
		return LogName(type);
	}

	static bool IsCapital(int type)
	{
		return type == VEKTAR_Carrier || type == VEKTAR_Battleship || type == VEKTAR_Dreadnought;
	}

	static bool CanBeCommanded(int type)
	{
		return type >= 0 && type < VEKTAR_ShipCount && type != VEKTAR_Dreadnought;
	}

	static int RegenPercent(int type, bool commanded)
	{
		if(type < 0 || type >= VEKTAR_ShipCount)
			return 0;
		if(type == VEKTAR_Dreadnought)
			return VEKTAR_REGEN_PERCENT;
		if(type < VEKTAR_Lancer)
			return commanded ? VEKTAR_COMMAND_REGEN_ESCORT : 0;
		return commanded ? VEKTAR_COMMAND_REGEN_WARSHIP : VEKTAR_REGEN_PERCENT;
	}

	static bool CommandRescanDue(long long scannedMs, long long nowMs)
	{
		return !scannedMs || nowMs < scannedMs || nowMs - scannedMs >= VEKTAR_COMMAND_SCAN_SEC * 1000LL;
	}

	static bool CommandScanForgotten(long long scannedMs, long long nowMs)
	{
		return nowMs < scannedMs || nowMs - scannedMs > VEKTAR_COMMAND_FORGET_SEC * 1000LL;
	}

	static bool Outweighs(double candidateMass, double currentMass)
	{
		return candidateMass >= currentMass * VEKTAR_BATTLESHIP_SWITCH_RATIO;
	}

	static const char* TierLogName(int tier)
	{
		static const char* names[VEKTAR_TierCount] = { "DeepCore", "InnerCore", "Band", "Outer", "Rim" };
		return names[tier];
	}

	static const char* KindLogName(int kind)
	{
		static const char* names[] = { "None", "Probe", "Swarm", "Raid" };
		return names[kind];
	}

	static bool ParseBreakpoints(const char* text, int* breaks)
	{
		int b[VEKTAR_TierCount - 1];
		if(!text || sscanf(text, "%d,%d,%d,%d", &b[0], &b[1], &b[2], &b[3]) != VEKTAR_TierCount - 1)
			return false;
		for(int i=0; i<VEKTAR_TierCount - 1; i++)
			if(b[i] < 1 || b[i] > 100 || (i && b[i] <= b[i-1]))
				return false;
		for(int i=0; i<VEKTAR_TierCount - 1; i++)
			breaks[i] = b[i];
		return true;
	}

	static int Tier(double radiusFraction, const int* breaks)
	{
		for(int t=0; t<VEKTAR_TierCount - 1; t++)
			if(radiusFraction * 100 < breaks[t])
				return t;
		return VEKTAR_TierRim;
	}

	static int MassMatch(double victimMass, double shipMass)
	{
		if(shipMass <= 0)
			return 1;
		double n = ceil(victimMass / shipMass);
		if(n < 1)
			return 1;
		if(n > 99)
			return 99;
		return (int)n;
	}

	template<class R> static int KindOfTier(int tier, R& roll)
	{
		switch(tier)
		{
		case VEKTAR_TierRim:
			return VEKTAR_KindRaid;
		case VEKTAR_TierOuter:
			return roll(2) == 1 ? VEKTAR_KindRaid : VEKTAR_KindProbe;
		case VEKTAR_TierBand:
			return roll(2) == 1 ? VEKTAR_KindProbe : VEKTAR_KindSwarm;
		default:
			return VEKTAR_KindSwarm;
		}
	}

	template<class R> static int Count(int type, int raidersMax, int warshipsMax, R& roll)
	{
		int n = 1;
		switch(type)
		{
		case VEKTAR_Raider:
			n = raidersMax <= 1 ? 1 : roll(raidersMax);
			if(n > VEKTAR_RAIDERS_MAX)
				n = VEKTAR_RAIDERS_MAX;
			break;
		case VEKTAR_Mote:
			n = roll(3) + 1;
			break;
		case VEKTAR_Lancer:
		case VEKTAR_Gunship:
			n = warshipsMax <= 1 ? 1 : roll(warshipsMax);
			if(n > 3)
				n = 3;
			break;
		default:
			break;
		}
		return n;
	}

	template<class R> static void Swarm(int tier, unsigned usable, int warshipsMax, VekTarFleet& fleet, R& roll)
	{
		if(usable & (1u << VEKTAR_Mote))
			fleet.m_Count[VEKTAR_Mote] = roll(3) + 1;
		int warships = warshipsMax <= 1 ? 1 : roll(warshipsMax);
		if(warships > WarshipCap(tier))
			warships = WarshipCap(tier);

		int dreadWindow = (Unlocked(tier) & (1u << VEKTAR_Dreadnought)) ? VEKTAR_DREADNOUGHT_PERCENT : 0;
		int capitalRoll = roll(100);
		if((usable & (1u << VEKTAR_Dreadnought)) && capitalRoll <= dreadWindow)
		{
			fleet.m_Count[VEKTAR_Dreadnought] = 1;
			warships--;
		}
		else if((usable & (1u << VEKTAR_Battleship)) && capitalRoll > dreadWindow &&
				capitalRoll <= dreadWindow + VEKTAR_BATTLESHIP_PERCENT)
		{
			fleet.m_Count[VEKTAR_Battleship] = 1;
			warships--;
		}

		if(warships > 0 && (usable & (1u << VEKTAR_Carrier)) && roll(100) <= VEKTAR_CARRIER_PERCENT)
		{
			fleet.m_Count[VEKTAR_Carrier] = 1;
			warships--;
			if(usable & (1u << VEKTAR_Mote))
				fleet.m_Count[VEKTAR_Mote] += VEKTAR_CARRIER_ESCORT;
		}

		int lancerWeight = (usable & (1u << VEKTAR_Lancer)) ? VEKTAR_LANCER_WEIGHT : 0;
		int gunshipWeight = (usable & (1u << VEKTAR_Gunship)) ? VEKTAR_GUNSHIP_WEIGHT : 0;
		for(; warships > 0 && lancerWeight + gunshipWeight; warships--)
		{
			if(roll(lancerWeight + gunshipWeight) <= lancerWeight)
				fleet.m_Count[VEKTAR_Lancer]++;
			else
				fleet.m_Count[VEKTAR_Gunship]++;
		}
	}

	template<class R> static VekTarFleet Plan(int tier, int kind, int forcedType, unsigned loaded, int raidersMax,
			int warshipsMax, R& roll)
	{
		VekTarFleet fleet;
		if(forcedType >= 0)
		{
			if(!(loaded & (1u << forcedType)))
				return fleet;
			fleet.m_Kind = kind;
			fleet.m_Count[forcedType] = Count(forcedType, raidersMax, warshipsMax, roll);
			if(forcedType == VEKTAR_Carrier && (loaded & (1u << VEKTAR_Mote)))
				fleet.m_Count[VEKTAR_Mote] = VEKTAR_CARRIER_ESCORT;
			return fleet;
		}

		unsigned usable = loaded & Unlocked(tier);
		if(kind == VEKTAR_KindRaid && !(usable & (1u << VEKTAR_Raider)))
			kind = VEKTAR_KindProbe;
		if(kind == VEKTAR_KindProbe && !(usable & (1u << VEKTAR_Mote)))
			kind = (usable & (1u << VEKTAR_Raider)) ? VEKTAR_KindRaid : VEKTAR_KindNone;
		fleet.m_Kind = kind;
		if(kind == VEKTAR_KindRaid)
			fleet.m_Count[VEKTAR_Raider] = Count(VEKTAR_Raider, raidersMax, warshipsMax, roll);
		else if(kind == VEKTAR_KindProbe)
			fleet.m_Count[VEKTAR_Mote] = Count(VEKTAR_Mote, raidersMax, warshipsMax, roll);
		else if(kind == VEKTAR_KindSwarm)
			Swarm(tier, usable, warshipsMax, fleet, roll);

		while(fleet.Total() > VEKTAR_FLEET_MAX && fleet.m_Count[VEKTAR_Mote])
			fleet.m_Count[VEKTAR_Mote]--;
		if(!fleet.Total())
			fleet.m_Kind = VEKTAR_KindNone;
		return fleet;
	}
};

#endif
