// Copyright (c) 2026 OpenShores

#ifndef AuCustomWorlds_H
#define AuCustomWorlds_H

#include "auatom.h"
#include <QList>
#include <QString>
#include <QVector>

class AUATOM_DLL AuCustomWorld
{
public:
	struct Feature
	{
		Feature() : m_LatDeg(0), m_LonDeg(0), m_ToLatDeg(0), m_ToLonDeg(0), m_RadiusKm(0), m_WidthKm(0), m_HeightM(0),
				m_FloorM(0), m_Scale(1), m_AngleDeg(-1) {}

		QString							m_Type;
		QString							m_Kind;
		double							m_LatDeg;
		double							m_LonDeg;
		double							m_ToLatDeg;
		double							m_ToLonDeg;
		double							m_RadiusKm;
		double							m_WidthKm;
		double							m_HeightM;
		double							m_FloorM;
		double							m_Scale;
		double							m_AngleDeg;
	};

	AuCustomWorld();

	QString								m_Key;
	QString								m_System;
	int									m_Star;
	int									m_Planet;
	static const int					HabitablePlanet = -1;
	int									m_Moon;
	int									m_Tag;

	QString								m_Name;
	quint32								m_Seed;
	int									m_RadiusKm;
	int									m_AtmDensity;
	int									m_AtmType;
	int									m_Water;
	int									m_Style;
	bool								m_RandomFeatures;
	QList<Feature>						m_Features;

	QString								m_HeightmapFile;
	double								m_LowM;
	double								m_HighM;
	double								m_Detail;
	int									m_HmW;
	int									m_HmH;
	QVector<quint16>					m_Hm;

	inline bool HasHeightmap() const
	{
		return m_HmW > 1 && m_HmH > 1;
	}

	double HeightmapM(double lat, double lon) const;
};

class AUATOM_DLL AuCustomWorlds
{
public:
	static bool HasAny();
	static const AuCustomWorld* Match(const QString& systemCatalogName, int star, int planet, int moon);
	static const AuCustomWorld* ByTag(int tag);

	static inline int TagOf(float terrainWaterFactor)
	{
		return terrainWaterFactor <= -2.f ? (int)(-terrainWaterFactor + .5f) : 0;
	}

	static int LandformKind(const QString& name);
};

#endif
