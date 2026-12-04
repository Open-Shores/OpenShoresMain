// Copyright (c) 2026 OpenShores

#include "oldbuildingconverter.h"
#include "oldbuildingspots.h"

#include "audef.h"
#include <cmath>

namespace OldShip
{

const double SpotGap = 6.0;
const double SpotBody = 1.0;
const double SpotPastWay = 2.0;
const double SpacecraftClear = 20.0;
const double BasinDepth = 32.8;
const double BasinMargin = 10.0;

static AuScIcon* MakeIcon(AuScPart::PART_TYPE type, const AuPoint& at, float turn)
{
	AuScPart* part = AuScPart::Create(type);
	AuScIcon* icon = dynamic_cast<AuScIcon*>(part);
	if(!icon)
	{
		delete part;
		return 0;
	}
	icon->MakeIcon(at, turn, AuMatrix4x4());
	return icon;
}

static void RecordSpot(ConvertInfo& info, AuScPart::PART_TYPE type, quint16 id, const QString& room, const QString& what,
		const AuPoint& at)
{
	if(!id || (type != AuScPart::Part_GroundVehicleParkingSpot && type != AuScPart::Part_SpaceVehicleParkingSpot))
		return;
	ConvertInfo::StationInfo si;
	si.detailType = 0;
	si.detailId = 0;
	si.part = id;
	si.room = room;
	si.what = what;
	si.at = at;
	info.parking.append(si);
}

static void KeepSpotClear(QVector<Converter::KeepClear>& keep, int deck, const P2& c, double turn, const AuScIcon& icon)
{
	double l = icon.IconLeft() + SpotBody, r = icon.IconRight() + SpotBody;
	double b = icon.IconBack() + SpotBody, f = icon.IconFore() + SpotBody;
	const P2 local[4] = { P2(-l, -b), P2(r, -b), P2(r, f), P2(-l, f) };
	Converter::KeepClear kc = { deck, Polygon() };
	for(int q = 0; q < 4; q++)
		kc.inner.append(P2(c.x + local[q].x * cos(turn) - local[q].y * sin(turn),
				c.y + local[q].x * sin(turn) + local[q].y * cos(turn)));
	keep.append(kc);
}

static int IndustryRoom(const Converter& c, const QSet<int>& taken, int preferredType)
{
	int best = -1;
	double bestArea = 0;
	for(int r = 0; r < c.m_Rooms.size(); r++)
	{
		if(!c.Walkable(r) || taken.contains(r))
			continue;
		const RoomData& rd = c.m_Rooms[r];
		if(rd.type == preferredType)
			return r;
		if(rd.type == ROOMTYPE_Hall || rd.type == ROOMTYPE_FuelCell || rd.type == ROOMTYPE_GravityWell
				|| rd.type == ROOMTYPE_OpenToBelow)
			continue;
		double area = fabs(SignedArea(rd.inner));
		if(area > bestArea)
		{
			bestArea = area;
			best = r;
		}
	}
	return best;
}

void BuildingConverter::BuildingBounds(double& x0, double& x1, double& y0, double& y1) const
{
	x0 = 1e30; x1 = -1e30; y0 = 1e30; y1 = -1e30;
	QVector<Tri> all = m_Hull;
	all += m_Roofs;
	all += m_Poles;
	for(int i = 0; i < m_Doors.size(); i++)
		all += m_Doors[i].outside;
	for(int i = 0; i < all.size(); i++)
		for(int k = 0; k < 3; k++)
		{
			const Vec3& p = all[i].v[k].pos;
			x0 = MIN(x0, p.x); x1 = MAX(p.x, x1);
			y0 = MIN(y0, p.y); y1 = MAX(p.y, y1);
		}
}

void BuildingConverter::BuildParkingSpots()
{
	m_SiteExtra.clear();
	m_Basins.clear();
	if(!m_HasIndustry)
		return;
	double bx0, bx1, by0, by1;
	BuildingBounds(bx0, bx1, by0, by1);
	if(bx0 > bx1)
		return;
	double ground = m_Offset.z;
	bool coastal = DbIndustry::IsCoastal((INDUSTRYID)m_Building.industry);
	double front = coastal ? -1.0 : 1.0;
	double rowEdge = coastal ? by0 : by1;

	struct Kind
	{
		AuScPart::PART_TYPE		part;
		SpotKind				spot;
		qint8					need;
		const char*				name;
	};
	const Kind kinds[] =
	{
		{ AuScPart::Part_GroundVehicleParkingSpot, Spot_Ground, m_Industry.ParkGround(), "ground vehicle parking spot" },
		{ AuScPart::Part_SpaceVehicleParkingSpot, Spot_Space, m_Industry.ParkSpace(), "space vehicle parking spot" },
		{ AuScPart::Part_RocketParkingSpot, Spot_Rocket, m_Industry.ParkSpace(), "space rocket parking spot" },
		{ AuScPart::Part_WaterVehicleParkingSpot, Spot_Water, m_Industry.ParkWater(), "water vehicle parking spot" },
		{ AuScPart::Part_SpacecraftParkingSpot, Spot_Spacecraft, m_Industry.ParkSpacecraft(), "spacecraft parking spot" },
	};
	int spaceMade = 0;
	for(size_t k = 0; k < sizeof(kinds) / sizeof(kinds[0]); k++)
	{
		const Kind& kind = kinds[k];
		int count = 0;

		for(size_t i = 0; i < m_Building.details.size(); i++)
		{
			const Detail& d = m_Building.details[i];
			if(SpotKindOf(d.type) != kind.spot)
				continue;
			if(!Allowed(kind.need))
			{
				Skip(QObject::tr("The %1 %2 is left out. A %3 building cannot have one.").arg(kind.name).arg(Where(d))
						.arg(m_BdInfo.industryName));
				continue;
			}
			const Vec3 loc = d.Loc();
			int room = RoomAt(d.deck, P2(loc.x, loc.y), 0.05);
			double z = Walkable(room) ? m_Rooms[room].floorZ + VoidFloor : ground;
			AuScIcon* icon = MakeIcon(kind.part, At(loc.x, loc.y, z), (float)SpotTurn(d.type));
			if(!icon)
				continue;
			if(Walkable(room))
			{
				icon->SetGroupName(m_Rooms[room].name);
				KeepSpotClear(m_KeepClear, d.deck, P2(loc.x, loc.y), SpotTurn(d.type), *icon);
			}
			else if(kind.part == AuScPart::Part_WaterVehicleParkingSpot)
				m_Basins.append(QPair<P2, P2>(P2(loc.x - icon->IconLeft() - BasinMargin, loc.y - icon->IconBack() - BasinMargin),
						P2(loc.x + icon->IconRight() + BasinMargin, loc.y + icon->IconFore() + BasinMargin)));
			else
			{
				m_SiteExtra.append(P2(loc.x - icon->IconLeft(), loc.y - icon->IconBack()));
				m_SiteExtra.append(P2(loc.x + icon->IconRight(), loc.y + icon->IconFore()));
			}
			quint16 id = Add(*icon, QString("%1 %2").arg(kind.name).arg(Where(d)));
			if(id)
				count++;
			RecordSpot(m_Info, kind.part, id, Walkable(room) ? m_Rooms[room].name : QString(), QString(kind.name),
					icon->Center());
			delete icon;
		}
		int need = kind.need - count;
		if(kind.part == AuScPart::Part_SpaceVehicleParkingSpot)
			spaceMade = count;
		else if(kind.part == AuScPart::Part_RocketParkingSpot)
			need = kind.need - spaceMade - count;
		if(kind.part == AuScPart::Part_RocketParkingSpot || need <= 0)
			continue;

		if(kind.part == AuScPart::Part_GroundVehicleParkingSpot)
			for(int r = 0; r < m_Rooms.size() && need > 0; r++)
			{
				const RoomData& rd = m_Rooms[r];
				if(rd.type != ROOMTYPE_VehicleBay || !Walkable(r))
					continue;
				AuScIcon* icon = MakeIcon(kind.part, At(rd.center, rd.floorZ + VoidFloor), 0.f);
				if(!icon)
					continue;
				const P2 c = rd.center;
				const P2 corner[4] = { P2(c.x - icon->IconLeft(), c.y - icon->IconBack()), P2(c.x + icon->IconRight(), c.y - icon->IconBack()),
						P2(c.x + icon->IconRight(), c.y + icon->IconFore()), P2(c.x - icon->IconLeft(), c.y + icon->IconFore()) };
				bool fits = true;
				for(int q = 0; q < 4; q++)
					fits = fits && Contains(rd.inner, corner[q]);
				if(fits)
				{
					icon->SetGroupName(rd.name);
					KeepSpotClear(m_KeepClear, rd.deck, c, 0.0, *icon);
					quint16 id = Add(*icon, QString("%1 in the garage %2").arg(kind.name).arg(rd.name));
					if(id)
					{
						need--;
						RecordSpot(m_Info, kind.part, id, rd.name, QString(kind.name), icon->Center());
					}
				}
				delete icon;
			}

		if(kind.part == AuScPart::Part_SpacecraftParkingSpot)
		{
			double cy = (by0 + by1) / 2;
			for(int i = 0; i < need; i++)
			{
				double r = GroundSpawnSizeLimit();
				double cx = i % 2 == 0 ? bx1 + SpacecraftClear + r + (i / 2) * (2 * r + SpotGap)
						: bx0 - SpacecraftClear - r - (i / 2) * (2 * r + SpotGap);
				AuScIcon* icon = MakeIcon(kind.part, At(cx, cy, ground), 0.f);
				if(!icon)
					continue;
				m_SiteExtra.append(P2(cx - icon->IconLeft(), cy - icon->IconBack()));
				m_SiteExtra.append(P2(cx + icon->IconRight(), cy + icon->IconFore()));
				Add(*icon, QString("%1 %2").arg(kind.name).arg(i + 1));
				delete icon;
			}
		}
		else if(kind.part == AuScPart::Part_WaterVehicleParkingSpot)
		{
			AuScIcon* probe = MakeIcon(kind.part, AuPoint(), 0.f);
			if(!probe)
				continue;
			double width = probe->IconLeft() + probe->IconRight(), depth = probe->IconBack() + probe->IconFore();
			delete probe;
			double cy = by1 + SpotGap + depth / 2 + BasinMargin;
			double span = need * width + (need - 1) * SpotGap;
			for(int i = 0; i < need; i++)
			{
				double cx = (bx0 + bx1) / 2 - span / 2 + width / 2 + i * (width + SpotGap);
				AuScIcon* icon = MakeIcon(kind.part, At(cx, cy, ground), 0.f);
				if(!icon)
					continue;
				Add(*icon, QString("%1 %2").arg(kind.name).arg(i + 1));
				delete icon;
			}
			m_Basins.append(QPair<P2, P2>(P2((bx0 + bx1) / 2 - span / 2 - BasinMargin, cy - depth / 2 - BasinMargin),
					P2((bx0 + bx1) / 2 + span / 2 + BasinMargin, cy + depth / 2 + BasinMargin)));
		}
		else if(need > 0)
		{
			AuScIcon* probe = MakeIcon(kind.part, AuPoint(), 0.f);
			if(!probe)
				continue;
			double width = probe->IconLeft() + probe->IconRight(), depth = probe->IconBack() + probe->IconFore();
			delete probe;
			double nearEdge = rowEdge + front * SpotGap;
			for(int w = 0; w < m_HullWays.size(); w++)
			{
				const HullWay& way = m_HullWays[w];
				if(way.n.y * front < 0.5)
					continue;
				double past = (way.mid + way.n * way.from).y + front * SpotPastWay;
				nearEdge = front > 0 ? MAX(past, nearEdge) : MIN(nearEdge, past);
			}
			double cy = nearEdge + front * depth / 2;
			double span = need * width + (need - 1) * SpotGap;
			for(int i = 0; i < need; i++)
			{
				double cx = (bx0 + bx1) / 2 - span / 2 + width / 2 + i * (width + SpotGap);
				AuScIcon* icon = MakeIcon(kind.part, At(cx, cy, ground), front > 0 ? 0.f : (float)PI);
				if(!icon)
					continue;
				m_SiteExtra.append(P2(cx - width / 2, cy - depth / 2));
				m_SiteExtra.append(P2(cx + width / 2, cy + depth / 2));
				quint16 id = Add(*icon, QString("%1 %2").arg(kind.name).arg(i + 1));
				RecordSpot(m_Info, kind.part, id, QString(), QString(kind.name), icon->Center());
				delete icon;
			}
			rowEdge = cy + front * depth / 2;
		}
	}
	if(!m_Basins.isEmpty())
		Note(QObject::tr("Water vehicle parking spots are on the north side. Face that side to the sea."));
}

void BuildingConverter::BuildBasins()
{
	for(int i = 0; i < m_Basins.size(); i++)
	{
		const P2 lo = m_Basins[i].first, hi = m_Basins[i].second;
		double z = m_Offset.z - BasinDepth;
		AuPointArray boundary;
		boundary.append(At(lo.x, lo.y, z));
		boundary.append(At(lo.x, hi.y, z));
		boundary.append(At(hi.x, hi.y, z));
		boundary.append(At(hi.x, lo.y, z));
		AuScSite site;
		site.MakeSite(boundary, AuMatrix4x4());
		Add(site, QString("sunken site %1 of the water vehicle spots").arg(i + 1));
	}
}

void BuildingConverter::BuildIndustryNeeds()
{
	if(!m_HasIndustry)
		return;
	QStringList added;
	QMap<int, int> have;
	for(int i = 0; i < m_Info.stations.size(); i++)
		have[m_Info.stations[i].detailType]++;

	QSet<int> taken;

	struct Need
	{
		int					detailType;
		qint8				rule;
		AuScPart::PART_TYPE	part;
		COMMODITYID			module;
		int					roomType;
		const char*			name;
	};
	const Need needs[] =
	{
		{ DETAILTYPE_SensorStation, m_Industry.Sensor(), AuScPart::Part_ConsoleSensor, CID_SensorModule,
				ROOMTYPE_SensorRoom, "radar station" },
		{ DETAILTYPE_ShieldStation, m_Industry.Shield(), AuScPart::Part_ConsoleShield, CID_EnergyShieldModule,
				ROOMTYPE_ShieldRoom, "shield station" },
		{ DETAILTYPE_FireControlStation, m_Industry.WeaponBay(), AuScPart::Part_ConsoleFireControl,
				CID_BallisticWeaponBayModule, ROOMTYPE_WeaponBay,
				"fire control station" },
		{ DETAILTYPE_MedicStation, m_Industry.Surgery(), AuScPart::Part_ConsoleMedic, CID_SurgeryMedicalModule,
				ROOMTYPE_Sickbay, "doctor's station" },
		{ DETAILTYPE_TroopStation, m_Industry.GuardPost(), AuScPart::Part_TroopPost, CID_Invalid, ROOMTYPE_Barracks,
				"troop station" },
	};
	for(size_t n = 0; n < sizeof(needs) / sizeof(needs[0]); n++)
	{
		const Need& need = needs[n];
		for(int i = have.value(need.detailType); i < need.rule; i++)
		{
			int room = IndustryRoom(*this, taken, need.roomType);
			if(room < 0)
			{
				Skip(QObject::tr("The %1 industry needs a %2. The building has no room for one.").arg(m_BdInfo.industryName)
						.arg(need.name));
				break;
			}
			taken.insert(room);
			const RoomData& rd = m_Rooms[room];
			AuPoint at = At(rd.center, rd.floorZ + VoidFloor);
			AuScIcon* icon = MakeIcon(need.part, at, 0.f);
			if(!icon)
				break;
			if(need.module != CID_Invalid)
				icon->SetModule(need.module);
			AuScConsoleMedic* medic = dynamic_cast<AuScConsoleMedic*>(icon);
			if(medic)
				medic->SetPatient(AuScPart::Patient_Prone, At(rd.center.x + 3.0, rd.center.y, rd.floorZ + VoidFloor),
						At(rd.center.x + 3.0, rd.center.y + 1.0, rd.floorZ + VoidFloor));
			icon->SetGroupName(rd.name);
			quint16 id = Add(*icon, QString("%1 for the industry, in %2").arg(need.name).arg(rd.name));
			delete icon;
			if(!id)
				break;
			if(need.detailType == DETAILTYPE_SensorStation)
				m_SensorStations++;
			if(need.detailType == DETAILTYPE_FireControlStation)
				GiveBayVolume(id);
			ConvertInfo::StationInfo si;
			si.detailType = need.detailType;
			si.detailId = 0;
			si.part = id;
			si.room = rd.name;
			si.what = need.name;
			si.at = at;
			m_Info.stations.append(si);
			added.append(QObject::tr("a %1 in %2").arg(need.name).arg(rd.name));
		}
	}

	if(m_Industry.Turret() > 0)
	{
		QVector<Vec3> places;
		for(size_t i = 0; i < m_Building.details.size(); i++)
			if(DetailType::IsTurret(m_Building.details[i].type) || DetailType::IsWallTurret(m_Building.details[i].type))
				places.append(m_Building.details[i].Loc());
		if(places.size() < m_Industry.Turret())
		{
			double bx0, bx1, by0, by1, top = -1e30;
			BuildingBounds(bx0, bx1, by0, by1);
			for(int i = 0; i < m_Hull.size(); i++)
				for(int k = 0; k < 3; k++)
					top = MAX(m_Hull[i].v[k].pos.z, top);
			for(int i = 0; i < m_Roofs.size(); i++)
				for(int k = 0; k < 3; k++)
					top = MAX(m_Roofs[i].v[k].pos.z, top);
			while(places.size() < m_Industry.Turret())
				places.append(Vec3((bx0 + bx1) / 2 + places.size() * 4.0, (by0 + by1) / 2, top + 1.0));
		}
		for(int i = 0; i < m_Industry.Turret(); i++)
		{
			const Vec3 c = places[i];
			double s = 0.4;
			const Vec3 px(c.x + s, c.y, c.z), nx(c.x - s, c.y, c.z), py(c.x, c.y + s, c.z), ny(c.x, c.y - s, c.z),
					pz(c.x, c.y, c.z + s), nz(c.x, c.y, c.z - s);
			const Vec3 ring[4] = { px, py, nx, ny };
			QVector<Tri> tris;
			for(int q = 0; q < 4; q++)
				for(int up = 0; up < 2; up++)
				{
					Tri t;
					t.v[0].pos = up ? pz : nz;
					t.v[1].pos = up ? ring[q] : ring[(q + 1) % 4];
					t.v[2].pos = up ? ring[(q + 1) % 4] : ring[q];
					tris.append(t);
				}
			AuScFaceList faces;
			AddFaces(faces, tris);
			AuScTurret turret;
			turret.SetBasePivot(At(c));
			turret.SetBaseAxis(AuPoint(0, 0, 1));
			turret.AddFaces(faces);
			turret.SetModule(CID_BallisticWeaponTurretModule);
			if(Add(turret, QString("turret %1 for the industry").arg(i + 1)))
				added.append(QObject::tr("a ballistic turret at (%1, %2, %3)").arg(c.x, 0, 'f', 1).arg(c.y, 0, 'f', 1)
						.arg(c.z, 0, 'f', 1));
		}
	}

	int posts = 0;
	for(int r = 0; r < m_Rooms.size() && posts < 12; r++)
	{
		const RoomData& rd = m_Rooms[r];
		if(!Walkable(r) || rd.type == ROOMTYPE_Hall || rd.type == ROOMTYPE_FuelCell || rd.type == ROOMTYPE_GravityWell
				|| rd.type == ROOMTYPE_VehicleBay || rd.type == ROOMTYPE_OpenToBelow)
			continue;
		const P2 at(rd.center.x - 2.0, rd.center.y - 2.0);
		if(!Contains(rd.inner, at))
			continue;
		AuScIcon* icon = MakeIcon(AuScPart::Part_CitizenPost, At(at, rd.floorZ + VoidFloor), 0.f);
		if(!icon)
			continue;
		icon->SetGroupName(rd.name);
		if(Add(*icon, QString("citizen post in %1").arg(rd.name)))
			posts++;
		delete icon;
	}
	if(posts)
		added.append(Counted(posts, QObject::tr("1 citizen post"), QObject::tr("%1 citizen posts")));
	if(!added.isEmpty())
		Log(QObject::tr("Added for the %1 industry: %2.").arg(m_BdInfo.industryName).arg(added.join(", ")));
}

}
