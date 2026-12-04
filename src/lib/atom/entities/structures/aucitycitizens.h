// Copyright (c) 2026 OpenShores

#ifndef AuCityCitizens_H
#define AuCityCitizens_H

#include <QtGlobal>

class DaBd;

class AuCityCitizens
{
public:
	static void Tick(DaBd* capitol);

	static bool IsWalker(quint32 npcId);
};

#endif
