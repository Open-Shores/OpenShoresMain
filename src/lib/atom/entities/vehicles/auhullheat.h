// Copyright (c) 2026 OpenShores

#ifndef AuHullHeat_H
#define AuHullHeat_H

#include <QtGlobal>
#include "auelapsedtimer.h"
#include "aumath.h"

class AuHullHeat
{
public:
	AuHullHeat()
	{
		m_Level = 0.f;
	}

	float Update(float stress, float fillSeconds = 0.f)
	{
		float dt = 0.f;
		if(m_Time.isValid())
			dt = m_Time.restart()/1000.f;
		else
			m_Time.start();
		if(stress > 1.f)
			m_Level += MIN(dt, 5.f)/(fillSeconds > 0.f ? fillSeconds : MAX(10.f - (stress - 1.f)*20.f, 2.f));
		else
			m_Level -= dt/15.f;
		m_Level = MAX(MIN(1.f, m_Level), 0.f);
		return m_Level;
	}

	float LevelNow() const
	{
		if(!m_Time.isValid())
			return m_Level;
		float idle = m_Time.elapsed()/1000.f;
		return idle > 1.5f ? MAX(m_Level - idle/15.f, 0.f) : m_Level;
	}

	void SetLevel(float level)
	{
		m_Level = MAX(MIN(1.f, level), 0.f);
		m_Time.restart();
	}

private:
	float								m_Level;
	AuElapsedTimer						m_Time;
};

#define d_CloakDrainSeconds 60.f

class AuCloakStrain
{
public:
	AuCloakStrain()
	{
		m_Level = 0.f;
	}

	float Update(bool cloaked, float fillSeconds)
	{
		float dt = 0.f;
		if(m_Time.isValid())
			dt = m_Time.restart()/1000.f;
		else
			m_Time.start();
		dt = MIN(dt, 5.f);
		if(cloaked)
			m_Level += dt/MAX(fillSeconds, 1.f);
		else
			m_Level -= dt/d_CloakDrainSeconds;
		m_Level = MAX(MIN(1.f, m_Level), 0.f);
		return m_Level;
	}

	float LevelNow() const
	{
		if(!m_Time.isValid())
			return m_Level;
		float idle = m_Time.elapsed()/1000.f;
		return idle > 1.5f ? MAX(m_Level - idle/d_CloakDrainSeconds, 0.f) : m_Level;
	}

	void SetLevel(float level)
	{
		m_Level = MAX(MIN(1.f, level), 0.f);
		m_Time.restart();
	}

private:
	float								m_Level;
	AuElapsedTimer						m_Time;
};

#endif
