// Copyright (c) 2026 OpenShores

#ifndef AuNaming_H
#define AuNaming_H

#include "auid.h"
#include "aunamelist.h"

class AuSpecies;
class DaAtom;

namespace AuNaming
{
	AuNameListRef ListFor(const DaAtom* context, quint32 empireId = 0, const AuId& cityId = AuId());

	QString Person(const DaAtom* context, const AuSpecies& species, int chroma, quint32 empireId = 0);

	QString Person(const DaAtom* context, quint32 empireId = 0);

	QString Ship(quint32 empireId);

	QString City(const DaAtom* context, quint32 empireId = 0);
}

#endif
