// Copyright (c) 2026 OpenShores

#include "oldshipconverter.h"

#include "auscparts.h"
#include "auoldplanmodel.h"
#include <cmath>
#include <memory>

namespace OldShip
{

static bool IsBuiltFromPlan(const AuScPart& part)
{
	return part.Type() == AuScPart::Part_Mesh || part.Type() == AuScPart::Part_Hull || part.Type() == AuScPart::Part_Room;
}

bool MakeSimple(const Design& ship, AuScDesign& design, const ConvertInfo& info, QStringList& log)
{
	QList<quint16> drop;
	for(AuScParts::const_iterator pi = design.Parts().cbegin(); pi != design.Parts().cend(); pi++)
	{
		if((*pi)->IsRoomVoid() || (*pi)->IsHullVoid() || ((*pi)->IsPath() && !(*pi)->IsLadderPath()) || (*pi)->IsBarrier())
			drop.append(pi.key());
	}
	for(int i = 0; i < drop.size(); i++)
	{
		AuScParts deleted;
		design.PartDelete(drop[i], deleted);
	}

	std::vector<uint8_t> data;
	ship.Write(data);
	QHash<qint32, quint16> doorParts;
	for(int i = 0; i < info.doors.size(); i++)
	{
		if(info.doors[i].part)
			doorParts.insert(info.doors[i].detailId, info.doors[i].part);
	}
	QStringList roomNames;
	QByteArray roomAccess, roomSunlit, roomLight;
	for(size_t r = 0; r < ship.rooms.size(); r++)
	{
		QString name;
		for(int i = 0; i < info.rooms.size() && name.isEmpty(); i++)
			if(info.rooms[i].room == (int)r)
				name = info.rooms[i].name;
		roomNames.append(name);
		roomAccess.append((char)ShipRoomHoldAccess(ship.rooms[r].type));
		roomSunlit.append((char)(!name.isEmpty() && design.Parts().RoomIsSunlit(name) ? 1 : 0));
		roomLight.append((char)(name.isEmpty() ? INTLIGHT_Bright : design.Parts().RoomLight(name)));
	}

	quint32 hullVolume = AuScOldPlan::FlatHullVolume(ship);
	AuPoint hullMin, hullMax, modelMin, modelMax;
	design.Parts().HullExtents(hullMin, hullMax);
	design.Parts().ModelExtents(modelMin, modelMax);

	AuScOldPlan plan;
	if(!plan.SetPlan(QByteArray((const char*)data.data(), (int)data.size()), info.offset, doorParts,
			roomNames, roomAccess))
	{
		log.append(QString(LogFailed) + QObject::tr(" to make the old plan. The old design does not read back."));
		return false;
	}
	plan.SetCompact(hullVolume, hullMin, hullMax, modelMin, modelMax, roomSunlit, roomLight);
	plan.SetExpanded(true);
	plan.MakeIcon(AuPoint(0, 0, 0), 0.f, AuMatrix4x4());
	AuScParts added;
	if(!design.PartAdd(plan, added))
	{
		log.append(QString(LogFailed) + QObject::tr(" to add the old plan to the blueprint."));
		return false;
	}
	for(AuScParts::const_iterator pi = design.Parts().cbegin(); pi != design.Parts().cend(); pi++)
	{
		if(IsBuiltFromPlan(*(*pi)))
			design.Parts().SetGenerated(pi.key());
	}
	for(QHash<qint32, quint16>::const_iterator di = doorParts.cbegin(); di != doorParts.cend(); di++)
	{
		AuScParts::const_iterator pi = design.Parts().constFind(*di);
		if(pi != design.Parts().cend() && dynamic_cast<const AuScStatePart*>(*pi))
			design.Parts().SetRefilled(*di);
	}
	design.SetHullVolume(design.Parts().HullVolume());
	return true;
}

static bool SameFace(const AuScFace& a, const AuScFace& b)
{
	AuPoint amin, amax, bmin, bmax;
	a.Extents(amin, amax);
	b.Extents(bmin, bmax);
	return fabs(amin.x - bmin.x) < .01 && fabs(amin.y - bmin.y) < .01 && fabs(amin.z - bmin.z) < .01
			&& fabs(amax.x - bmax.x) < .01 && fabs(amax.y - bmax.y) < .01 && fabs(amax.z - bmax.z) < .01;
}

static bool RestoreLooks(AuScParts& parts, const AuScOldPlan& looks)
{
	std::unique_ptr<AuScDesign> built;
	ConvertInfo info;
	for(int keep = 1; keep >= 0 && !built; keep--)
	{
		std::unique_ptr<AuScDesign> attempt(new AuScDesign);
		QStringList log;
		ConvertInfo attemptInfo;
		ConvertOptions options;
		options.keepOrigin = keep != 0;
		if(!Convert(*looks.Design(), *attempt, log, &attemptInfo, &options))
			continue;
		if(keep && !(attemptInfo.offset - looks.Offset()).FuzzyEquals(AuPoint(0, 0, 0)))
			continue;
		built.swap(attempt);
		info = attemptInfo;
	}
	if(!built)
		return false;
	AuScDesign& full = *built;
	AuMatrix4x4 move;
	AuPoint shift = info.offset - looks.Offset();
	bool moved = !shift.FuzzyEquals(AuPoint(0, 0, 0));
	if(moved)
		move.Translate(shift);
	int restored = 0;
	for(AuScParts::iterator pi = full.Parts().begin(); pi != full.Parts().end(); pi++)
	{
		AuScParts::iterator have = parts.find(pi.key());
		if(have == parts.end() || (*have)->Type() != (*pi)->Type())
			continue;
		QList<AuScFaceList*> from, to;
		(*pi)->FaceLists(from);
		(*have)->FaceLists(to);
		if(from.isEmpty() || from.size() != to.size())
			continue;
		bool any = false, same = true;
		for(int l = 0; l < from.size() && same; l++)
		{
			same = from[l]->size() == to[l]->size();
			for(int f = 0; f < from[l]->size() && !any; f++)
				any = (*from[l])[f]->Look() != 0;
		}
		if(!same || !any)
			continue;
		if(moved)
			(*pi)->Transform(move);
		for(int l = 0; l < from.size() && same; l++)
			for(int f = 0; f < from[l]->size() && same; f++)
				same = SameFace(*(*from[l])[f], *(*to[l])[f]);
		if(!same)
			continue;
		for(int l = 0; l < from.size(); l++)
			for(int f = 0; f < from[l]->size(); f++)
				(*to[l])[f]->SetLook((*from[l])[f]->Look());
		restored++;
	}
	return restored > 0;
}

void AddLooksPlan(const Design& ship, AuScDesign& design, const ConvertInfo& info)
{
	std::vector<uint8_t> data;
	ship.Write(data);
	AuScOldPlan plan;
	plan.SetLooksOnly(true);
	if(!plan.SetPlan(QByteArray((const char*)data.data(), (int)data.size()), info.offset,
			QHash<qint32, quint16>(), QStringList(), QByteArray()))
		return;
	plan.MakeIcon(AuPoint(0, 0, 0), 0.f, AuMatrix4x4());
	AuScParts added;
	design.PartAdd(plan, added);
}

bool ExpandPlan(AuScParts& parts)
{
	const AuScOldPlan* plan = parts.OldPlan();
	if(!plan)
	{
		const AuScOldPlan* looks = parts.LooksPlan();
		return looks && looks->Design() && RestoreLooks(parts, *looks);
	}
	if(!plan->Design())
		return false;
	AuScDesign full;
	QStringList log;
	ConvertInfo info;
	ConvertOptions options;
	if(!Convert(*plan->Design(), full, log, &info, &options))
		return false;
	AuMatrix4x4 move;
	AuPoint shift = info.offset - plan->Offset();
	bool moved = !shift.FuzzyEquals(AuPoint(0, 0, 0));
	if(moved)
		move.Translate(shift);
	int built = 0;
	QSet<quint16> doors;
	for(QHash<qint32, quint16>::const_iterator di = plan->DoorParts().cbegin(); di != plan->DoorParts().cend(); di++)
		doors.insert(*di);
	for(AuScParts::const_iterator pi = full.Parts().cbegin(); pi != full.Parts().cend(); pi++)
	{
		if(doors.contains(pi.key()))
		{
			AuScParts::iterator have = parts.find(pi.key());
			const AuScStatePart* stored = have != parts.end() ? dynamic_cast<const AuScStatePart*>(*have) : 0;
			if(!stored || stored->HasStateFaces() || stored->Type() != (*pi)->Type())
				continue;
			AuScPart* door = (*pi)->Clone();
			if(moved)
				door->Transform(move);
			delete *have;
			*have = door;
			parts.SetRefilled(pi.key());
			continue;
		}
		if(!IsBuiltFromPlan(*(*pi)) || parts.contains(pi.key()))
			continue;
		AuScPart* part = (*pi)->Clone();
		if(moved)
			part->Transform(move);
		parts.insert(pi.key(), part);
		parts.SetGenerated(pi.key());
		built++;
	}
	return built > 0;
}

void RegisterPlanExpander()
{
	AuScParts::SetPlanExpander(&ExpandPlan);
}

}
