// Copyright (c) 2026 OpenShores

#include "aunaming.h"
//
#include "audnabase.h"
#include "auglobal.h"
#include "auspecies.h"
#include "dabd.h"
#include "dasector.h"
#include "dasolarsystem.h"
#include "dgdata.h"

static AuNameListChoices Choices(quint32 empireId)
{
	if(!empireId)
		return AuNameListChoices();
	const DgData& gd = g_Au.LockDataForRead();
	AuNameListChoices choices = gd.EmpireNameLists(empireId);
	g_Au.UnlockData();
	return choices;
}

static AuNameList::SEX NameSex(const AuSpecies& species, int chroma)
{
	if(chroma < 0)
		return AuNameList::SEX_Unknown;
	AuDNABase* dna = species.CreateDNA();
	if(!dna)
		return AuNameList::SEX_Unknown;
	const GENDER gender = dna->Gender((AuDNABase::CHROMATID)chroma);
	delete dna;
	if(gender == Male)
		return AuNameList::SEX_Male;
	if(gender == Female)
		return AuNameList::SEX_Female;
	return AuNameList::SEX_Unknown;
}

AuNameListRef AuNaming::ListFor(const DaAtom* context, quint32 empireId, const AuId& cityId)
{
	if(!empireId && context)
		empireId = context->EmpireId();
	const AuNameListChoices choices = Choices(empireId);
	if(choices.IsEmpty())
		return AuNameListRef::Classic();

	AuId city(cityId);
	quint64 systemId = 0, sectorId = 0;
	if(context)
	{
		if(city.IsNull())
		{
			const DaBd* bd = dynamic_cast<const DaBd*>(context);
			city = bd ? bd->CapitolId() : context->InBdCity();
		}
		const DaSolarSystem* system = context->FindParentSolarSystem();
		if(system)
			systemId = system->Id().GetID();
		const DaSector* sector = context->FindParentSector();
		if(sector)
			sectorId = sector->Id().GetID();
	}
	return choices.Resolve(city.GetID(), systemId, sectorId);
}

QString AuNaming::Person(const DaAtom* context, const AuSpecies& species, int chroma, quint32 empireId)
{
	return ListFor(context, empireId).List().Name(AuNameList::KIND_Person, g_Au.Dice(), NameSex(species, chroma));
}

QString AuNaming::Person(const DaAtom* context, quint32 empireId)
{
	return ListFor(context, empireId).List().Name(AuNameList::KIND_Person, g_Au.Dice());
}

QString AuNaming::Ship(quint32 empireId)
{
	const AuNameListChoices choices = Choices(empireId);
	const AuNameListRef ref = choices.m_Empire.IsInherit() ? AuNameListRef::Classic() : choices.m_Empire;
	return ref.List().Name(AuNameList::KIND_Ship, g_Au.Dice());
}

QString AuNaming::City(const DaAtom* context, quint32 empireId)
{
	return ListFor(context, empireId).List().Name(AuNameList::KIND_City, g_Au.Dice());
}
