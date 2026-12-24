// Copyright (c) 2026 OpenShores

#ifndef ShroudLogic_H
#define ShroudLogic_H

#include "vektarroster.h"
#include <algorithm>
#include <functional>
#include <map>
#include <vector>

#define SHROUD_LEVEL_MAX			5
#define SHROUD_CORE_LEVEL_MIN		4
#define SHROUD_BAND_LEVEL_MAX		4
#define SHROUD_CORE_FLIP_PERCENT	10
#define SHROUD_SPREAD_LEVEL_MIN		3
#define SHROUD_DECAY_LEVEL_MIN		2
#define SHROUD_DECAY_DAYS			7
#define SHROUD_BLOCK_DAYS			7
#define SHROUD_CAP_MIN				8
#define SHROUD_CAP_PER_PLAYER		4
#define SHROUD_ACTIVE_DAYS			7
#define SHROUD_ATC_LEVEL			3
#define SHROUD_SEED					0x53687264u
#define SHROUD_SECTOR_PC			10
#define SHROUD_EDGE_SLACK_PERCENT	8
#define SHROUD_POLL_SEC				300
#define SHROUD_RESET				6
#define SHROUD_WIRE_PRESENT			0x80
#define SHROUD_WIRE_SHIFT			4
#define SHROUD_SENSOR_PERCENTS		{ 100, 90, 70, 50, 30, 30 }
#define SHROUD_ENCOUNTER_PERCENTS	{ 0.f, 5.f, 15.f, 30.f, 45.f, 60.f }

enum SHROUD_ZONE
{
	SHROUD_ZoneCore,
	SHROUD_ZoneBand,
	SHROUD_ZoneOutside
};

class ShroudKey
{
public:
	int x;
	int y;
	int z;

	ShroudKey() : x(0), y(0), z(0)
	{
	}

	ShroudKey(int kx, int ky, int kz) : x(kx), y(ky), z(kz)
	{
	}

	bool operator<(const ShroudKey& o) const
	{
		if(x != o.x)
			return x < o.x;
		if(y != o.y)
			return y < o.y;
		return z < o.z;
	}

	bool operator==(const ShroudKey& o) const
	{
		return x == o.x && y == o.y && z == o.z;
	}

	bool operator!=(const ShroudKey& o) const
	{
		return !(*this == o);
	}
};

class ShroudRow
{
public:
	int m_Level;
	int m_Changed;
	int m_BlockUntil;

	ShroudRow() : m_Level(0), m_Changed(0), m_BlockUntil(0)
	{
	}

	ShroudRow(int level, int changed, int blockUntil) : m_Level(level), m_Changed(changed), m_BlockUntil(blockUntil)
	{
	}

	bool operator==(const ShroudRow& o) const
	{
		return m_Level == o.m_Level && m_Changed == o.m_Changed && m_BlockUntil == o.m_BlockUntil;
	}

	bool operator!=(const ShroudRow& o) const
	{
		return !(*this == o);
	}
};

typedef std::map<ShroudKey, ShroudRow> ShroudRows;
typedef std::function<double(const ShroudKey&)> ShroudFractionFn;
typedef std::function<bool(const ShroudKey&)> ShroudStarsFn;
typedef std::function<int(const ShroudKey&)> ShroudNodesFn;

class ShroudTickResult
{
public:
	int m_Sources;
	int m_Blocked;
	int m_Raised;
	int m_Decayed;
	int m_Capped;
	int m_Cap;
	int m_Band;
	int m_BandAt[SHROUD_LEVEL_MAX + 1];

	ShroudTickResult() : m_Sources(0), m_Blocked(0), m_Raised(0), m_Decayed(0), m_Capped(0), m_Cap(0), m_Band(0)
	{
		for(int l=0; l<=SHROUD_LEVEL_MAX; l++)
			m_BandAt[l] = 0;
	}
};

class ShroudLogic
{
public:
	static unsigned Hash(const ShroudKey& k, unsigned salt)
	{
		unsigned h = (unsigned)k.x * 73856093u ^ (unsigned)k.y * 19349663u ^ (unsigned)k.z * 83492791u ^ salt * 2654435761u;
		h = (h ^ (h >> 13)) * 1274126177u;
		h ^= h >> 16;
		return h;
	}

	static int ZoneOf(double fraction, const int* breaks)
	{
		int tier = VekTarRoster::Tier(fraction, breaks);
		if(tier <= VEKTAR_TierInnerCore)
			return SHROUD_ZoneCore;
		if(tier == VEKTAR_TierBand)
			return SHROUD_ZoneBand;
		return SHROUD_ZoneOutside;
	}

	static int MinLevel(int zone)
	{
		return zone == SHROUD_ZoneCore ? SHROUD_CORE_LEVEL_MIN : 0;
	}

	static int MaxLevel(int zone)
	{
		if(zone == SHROUD_ZoneCore)
			return SHROUD_LEVEL_MAX;
		if(zone == SHROUD_ZoneBand)
			return SHROUD_BAND_LEVEL_MAX;
		return 0;
	}

	static int Clamp(int level, int zone)
	{
		return std::max(MinLevel(zone), std::min(MaxLevel(zone), level));
	}

	static int SeededLevel(const ShroudKey& k, double fraction, const int* breaks)
	{
		if(ZoneOf(fraction, breaks) != SHROUD_ZoneCore)
			return 0;
		int level = fraction * 100 < breaks[0] ? SHROUD_LEVEL_MAX : SHROUD_CORE_LEVEL_MIN;
		if((int)(Hash(k, SHROUD_SEED) % 100) < SHROUD_CORE_FLIP_PERCENT)
			level = level == SHROUD_LEVEL_MAX ? SHROUD_CORE_LEVEL_MIN : SHROUD_LEVEL_MAX;
		return level;
	}

	static int Level(const ShroudRows& rows, const ShroudKey& k, double fraction, const int* breaks)
	{
		ShroudRows::const_iterator ri = rows.find(k);
		if(ri != rows.end())
			return ri->second.m_Level;
		return SeededLevel(k, fraction, breaks);
	}

	static int SensorPercent(int level)
	{
		static const int percents[SHROUD_LEVEL_MAX + 1] = SHROUD_SENSOR_PERCENTS;
		if(level <= 0)
			return 100;
		return percents[std::min(level, SHROUD_LEVEL_MAX)];
	}

	static float EncounterChance(int level)
	{
		static const float chances[SHROUD_LEVEL_MAX + 1] = SHROUD_ENCOUNTER_PERCENTS;
		if(level <= 0)
			return 0;
		return chances[std::min(level, SHROUD_LEVEL_MAX)];
	}

	static bool BlocksATC(int level)
	{
		return level >= SHROUD_ATC_LEVEL;
	}

	static int Cap(int activePlayers)
	{
		return std::max(SHROUD_CAP_MIN, SHROUD_CAP_PER_PLAYER * activePlayers);
	}

	static unsigned char Wire(int level)
	{
		return (unsigned char)(SHROUD_WIRE_PRESENT | (std::max(0, std::min(level, SHROUD_LEVEL_MAX)) << SHROUD_WIRE_SHIFT));
	}

	static bool Keep(const ShroudKey& k, const ShroudRow& row, int today, double fraction, const int* breaks)
	{
		return row.m_Level != SeededLevel(k, fraction, breaks) || row.m_BlockUntil > today;
	}

	static void Neighbours(const ShroudKey& k, std::vector<ShroudKey>& out)
	{
		out.clear();
		for(int dx=-1; dx<=1; dx++)
			for(int dy=-1; dy<=1; dy++)
				for(int dz=-1; dz<=1; dz++)
					if(dx || dy || dz)
						out.push_back(ShroudKey(k.x + dx, k.y + dy, k.z + dz));
	}

	static void CoreEdge(int radiusSectors, const ShroudFractionFn& fraction, const int* breaks, std::vector<ShroudKey>& out)
	{
		out.clear();
		int reach = (int)(radiusSectors * (breaks[VEKTAR_TierBand - 1] + SHROUD_EDGE_SLACK_PERCENT) / 100.0) + 2;
		double inner = (breaks[VEKTAR_TierBand - 1] - SHROUD_EDGE_SLACK_PERCENT) / 100.0;
		std::vector<ShroudKey> around;
		for(int x=-reach; x<=reach; x++)
			for(int y=-reach; y<=reach; y++)
				for(int z=-reach; z<=reach; z++)
				{
					ShroudKey k(x, y, z);
					double f = fraction(k);
					if(f < inner || ZoneOf(f, breaks) != SHROUD_ZoneCore)
						continue;
					Neighbours(k, around);
					for(size_t i=0; i<around.size(); i++)
						if(ZoneOf(fraction(around[i]), breaks) == SHROUD_ZoneBand)
						{
							out.push_back(k);
							break;
						}
				}
	}

	static void FilterEdge(std::vector<ShroudKey>& edge, const ShroudFractionFn& fraction, const ShroudStarsFn& stars,
			const int* breaks)
	{
		std::vector<ShroudKey> kept;
		std::vector<ShroudKey> around;
		for(size_t e=0; e<edge.size(); e++)
		{
			Neighbours(edge[e], around);
			for(size_t i=0; i<around.size(); i++)
				if(ZoneOf(fraction(around[i]), breaks) == SHROUD_ZoneBand && stars(around[i]))
				{
					kept.push_back(edge[e]);
					break;
				}
		}
		edge.swap(kept);
	}

	static int BandAtLeastOne(const ShroudRows& rows, const ShroudFractionFn& fraction, const int* breaks)
	{
		int n = 0;
		for(ShroudRows::const_iterator ri = rows.begin(); ri != rows.end(); ri++)
			if(ri->second.m_Level >= 1 && ZoneOf(fraction(ri->first), breaks) == SHROUD_ZoneBand)
				n++;
		return n;
	}

	static void Prune(ShroudRows& rows, int today, const ShroudFractionFn& fraction, const int* breaks)
	{
		ShroudRows::iterator ri = rows.begin();
		while(ri != rows.end())
		{
			if(Keep(ri->first, ri->second, today, fraction(ri->first), breaks))
				ri++;
			else
				ri = rows.erase(ri);
		}
	}

	static int Set(ShroudRows& rows, const ShroudKey& k, int level, int today, double fraction, const int* breaks)
	{
		int seeded = SeededLevel(k, fraction, breaks);
		ShroudRows::iterator ri = rows.find(k);
		int blockUntil = ri != rows.end() ? ri->second.m_BlockUntil : 0;
		if(level == SHROUD_RESET)
		{
			if(ri != rows.end())
				rows.erase(ri);
			return seeded;
		}
		level = Clamp(level, ZoneOf(fraction, breaks));
		ShroudRow row(level, today, blockUntil);
		if(Keep(k, row, today, fraction, breaks))
			rows[k] = row;
		else if(ri != rows.end())
			rows.erase(ri);
		return level;
	}

	static int NodeKilled(ShroudRows& rows, const ShroudKey& k, int today, double fraction, const int* breaks)
	{
		int zone = ZoneOf(fraction, breaks);
		if(zone == SHROUD_ZoneOutside)
			return 0;
		int level = Clamp(Level(rows, k, fraction, breaks) - 1, zone);
		rows[k] = ShroudRow(level, today, today + SHROUD_BLOCK_DAYS);
		return level;
	}

	static ShroudTickResult Tick(ShroudRows& rows, int today, int activePlayers, const std::vector<ShroudKey>& coreEdge,
			const ShroudFractionFn& fraction, const ShroudStarsFn& stars, const ShroudNodesFn& nodes, const int* breaks)
	{
		ShroudTickResult result;
		result.m_Cap = Cap(activePlayers);
		int band = BandAtLeastOne(rows, fraction, breaks);

		std::vector<std::pair<unsigned, ShroudKey> > order;
		std::map<ShroudKey, int> sourceLevel;
		for(ShroudRows::const_iterator ri = rows.begin(); ri != rows.end(); ri++)
			if(ri->second.m_Level >= SHROUD_SPREAD_LEVEL_MIN && ZoneOf(fraction(ri->first), breaks) == SHROUD_ZoneBand)
				sourceLevel[ri->first] = ri->second.m_Level;
		for(size_t i=0; i<coreEdge.size(); i++)
			sourceLevel[coreEdge[i]] = Level(rows, coreEdge[i], fraction(coreEdge[i]), breaks);
		for(std::map<ShroudKey, int>::const_iterator si = sourceLevel.begin(); si != sourceLevel.end(); si++)
		{
			ShroudRows::const_iterator ri = rows.find(si->first);
			if(ri != rows.end() && ri->second.m_BlockUntil > today)
			{
				result.m_Blocked++;
				continue;
			}
			if(si->second < SHROUD_SPREAD_LEVEL_MIN)
				continue;
			order.push_back(std::make_pair(Hash(si->first, SHROUD_SEED ^ (unsigned)today), si->first));
		}
		std::sort(order.begin(), order.end());
		result.m_Sources = (int)order.size();

		std::map<ShroudKey, bool> raised;
		std::vector<ShroudKey> around;
		std::vector<ShroudKey> candidates;
		std::vector<ShroudKey> deeper;
		for(size_t oi=0; oi<order.size(); oi++)
		{
			ShroudKey s = order[oi].second;
			int top = sourceLevel[s] - 1;
			Neighbours(s, around);
			candidates.clear();
			deeper.clear();
			for(size_t i=0; i<around.size(); i++)
			{
				ShroudKey n = around[i];
				if(raised.count(n))
					continue;
				double f = fraction(n);
				if(ZoneOf(f, breaks) != SHROUD_ZoneBand)
					continue;
				int level = Level(rows, n, f, breaks);
				if(level >= top || level >= SHROUD_BAND_LEVEL_MAX || !stars(n))
					continue;
				candidates.push_back(n);
				if(level >= 1)
					deeper.push_back(n);
			}
			if(candidates.empty())
				continue;
			if(band >= result.m_Cap)
			{
				if(deeper.empty())
				{
					result.m_Capped++;
					continue;
				}
				candidates.swap(deeper);
			}
			ShroudKey pick = candidates[Hash(s, (unsigned)today) % candidates.size()];
			double f = fraction(pick);
			int level = Level(rows, pick, f, breaks);
			ShroudRows::const_iterator pi = rows.find(pick);
			int blockUntil = pi != rows.end() ? pi->second.m_BlockUntil : 0;
			rows[pick] = ShroudRow(level + 1, today, blockUntil);
			if(level == 0)
				band++;
			raised[pick] = true;
			result.m_Raised++;
		}

		for(ShroudRows::iterator ri = rows.begin(); ri != rows.end(); ri++)
		{
			ShroudRow& row = ri->second;
			if(raised.count(ri->first) || row.m_Level < SHROUD_DECAY_LEVEL_MIN || today - row.m_Changed < SHROUD_DECAY_DAYS)
				continue;
			if(ZoneOf(fraction(ri->first), breaks) != SHROUD_ZoneBand || nodes(ri->first) > 0)
				continue;
			row.m_Level--;
			row.m_Changed = today;
			result.m_Decayed++;
		}

		Prune(rows, today, fraction, breaks);
		for(ShroudRows::const_iterator ri = rows.begin(); ri != rows.end(); ri++)
			if(ZoneOf(fraction(ri->first), breaks) == SHROUD_ZoneBand)
			{
				result.m_BandAt[std::min(std::max(ri->second.m_Level, 0), SHROUD_LEVEL_MAX)]++;
				if(ri->second.m_Level >= 1)
					result.m_Band++;
			}
		return result;
	}
};

#endif // ShroudLogic_H
