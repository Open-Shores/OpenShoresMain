// Copyright (c) 2026 OpenShores

#ifndef AuGeoLandform_H
#define AuGeoLandform_H

#include "augeologicalfeature.h"

class AuGeoLandform : public AuGeologicalFeature
{
public:
	enum KIND
	{
		KIND_CraterChain,
		KIND_Basin,
		KIND_Rille,
		KIND_Scarp,
		KIND_RayCrater,
		KIND_CalderaLake,
		KIND_ShieldVolcano,
		KIND_LavaChannel,
		KIND_CollapsePits,
		KIND_Lake,
		KIND_Atoll,
		KIND_Fjord,
		KIND_Delta,
		KIND_Sinkholes,
		KIND_Escarpment,
		KIND_DuneField,
		KIND_SaltFlat,
		KIND_Buttes,
		KIND_DryCanyon,
		KIND_GlacialValley,
		KIND_IceSheet,
		KIND_Cryovolcano,
		KIND_CrevasseField,
		KIND_GreatCrater,
		KIND_WorldRift,
		KIND_TitanCaldera,
		KIND_StoneForest,
		KIND_ImpactTrain,
		KIND_InlandSea,
		KIND_RingMountains,
		KIND_DuneSea,
		KIND_GlacierThrone,
		KIND_ShatteredPlateau,
		KIND_SpiralMesa,
		KIND_BullseyeDome,
		KIND_ThousandLakes,
		KIND_Fjordland,
		KIND_ArchipelagoCrown,
		KIND_SkySteps,
		KIND_BlackGlassPlain,
		KIND_TheScar,
		KIND_TwinPeaks,
		KIND_SunkenForest,
		KIND_CraterGarden,
		KIND_CinderConeField,
		KIND_IceLabyrinth,
		KIND_CanyonDelta,
		KIND_ChasmPit,
		KIND_MountainWall,
		KIND_StairFallsGorge,
		KIND_PetrifiedGrove,
		KIND_StarfallField,
		KIND_Count
	};

private:
	quint8								m_Kind;
	AuGlobeLLF							m_LL2;
	float								m_Radius;
	float								m_Width;
	float								m_Height;
	float								m_BaseMSL;
	quint32								m_Seed;
	AuGeoReach							m_Reach;

public:
	AuGeoLandform(int kind = KIND_CraterChain);
	AuGeoLandform(const AuGeoLandform& c);

	void CustomInit(const DaWorldLL& llworld, const AuDice& dice, const AuGeologicalFeatures& existing, const AuGlobeLLF& ll,
			double scale, double angle);

	virtual double AdjustAltMSL(const DaWorldLL& llworld, const AuGlobeLL& ll, double altMSL, bool& hideRocks, int& hideGrass,
			bool& hideShrubs, bool& hideTrees, WORLDTEX_TYPE& pavementType, int& onRoadOrGrader, AuTime& newest) const;

	virtual double AdjustAltMSL(const DaWorldLL& llworld, const AuGlobeLL& ll, double altMSL, WORLDTEX_TYPE& pavementType,
			int& onRoadOrGrader, AuTime& newest) const;

	virtual double AdjustAltMSLUndeveloped(const DaWorldLL& llworld, const AuGlobeLL& ll, double altMSL) const;

	virtual AuGeologicalFeature* Clone() const;

public:
	virtual bool operator==(const AuGeologicalFeature& c) const;
	virtual void operator<<(QDataStream& in);
	virtual void operator>>(QDataStream& out) const;

	static quint8 GeoType(int kind)
	{
		return (quint8)(32 + kind);
	}

	static bool IsGeoType(quint8 type)
	{
		return type >= 32 && type < 32 + KIND_Count;
	}

	virtual QString IndigenousName(HYDROGRAPHIC_LIQUID hliq, quint32 worldGenSeed) const;

	inline int Kind() const
	{
		return m_Kind;
	}

	virtual const AuGlobeLLF& LL2() const
	{
		return m_LL2;
	}

	virtual quint64 MemoryUsage() const;

	virtual QString Name() const;

	virtual bool OutOfReach(const AuPoint& unit, double radius) const;

	bool ClimateAdjust(const DaWorldLL& llworld, const AuGlobeLL& ll, double& moisture, double& growthFloor) const;

	inline bool IsWonder() const
	{
		return m_Kind >= KIND_GreatCrater;
	}

	virtual float Radius() const
	{
		return m_Radius;
	}

	virtual void RandomInit(const DaWorldLL& llworld, const AuDice& dice, const AuGeologicalFeatures& existing);

	virtual QString TransporterName(HYDROGRAPHIC_LIQUID hliq) const;

	virtual quint8 Type() const
	{
		return GeoType(m_Kind);
	}

	virtual float Width() const
	{
		return m_Width;
	}

private:
	bool IsArc() const;
	bool IsLinear() const;
	double Extent() const;
	double WonderShape(const DaWorldLL& llworld, const AuGlobeLL& ll, double altMSL, bool* hidePlants, bool* hideRocks,
			WORLDTEX_TYPE* pavementType) const;
	void WonderInit(const DaWorldLL& llworld, AuDice& dice, const AuGeologicalFeatures& existing);
	double Shape(const DaWorldLL& llworld, const AuGlobeLL& ll, double altMSL, bool* hidePlants, bool* hideRocks,
			WORLDTEX_TYPE* pavementType) const;
};

#endif
