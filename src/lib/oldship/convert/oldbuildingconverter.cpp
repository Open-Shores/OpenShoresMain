// Copyright (c) 2026 OpenShores

#include "oldbuildingconverter.h"
#include "oldbuildingspots.h"

#include "aubdreport.h"
#include "audef.h"
#include "auglobal.h"
#include "autexturelib.h"
#include "dgdata.h"
#include <QProgressDialog>
#include <cmath>

namespace OldShip
{

const double SiteMargin = 10.0;
const double FlagTop = 31.5;
const double FlagWidth = 7.5, FlagHeight = 5.0;
const double FlagHoist = 0.2;
const double FlagGap = 0.01;
const double LampHeight = 25.5;
const QLatin1String IndustryFaultHead("The blueprint cannot be used for the ");

static int LowestDeck(const OldBuilding::Design& b)
{
	int lo, hi;
	b.DeckRange(lo, hi);
	return lo;
}

static int HighestDeck(const OldBuilding::Design& b)
{
	int lo, hi;
	b.DeckRange(lo, hi);
	return hi;
}

static COMMODITYID HullModuleOf(int material)
{
	switch(material)
	{
	case BM_Wood: return CID_WoodHullModule;
	case BM_Lumber: return CID_LumberHullModule;
	case BM_Metal: return CID_MetalHullModule;
	case BM_Magmium: return CID_MagmiumHullModule;
	case BM_Vulcium: return CID_VulciumHullModule;
	}
	return CID_StoneHullModule;
}

int BuildingAtlas(int material)
{
	switch(material)
	{
	case BM_Wood: return TEXLIB_OldBuildingWood;
	case BM_Lumber: return TEXLIB_OldBuildingLumber;
	case BM_Metal: return TEXLIB_OldBuildingMetal;
	case BM_Magmium: return TEXLIB_OldBuildingMagmium;
	case BM_Vulcium: return TEXLIB_OldBuildingVulcium;
	}
	return TEXLIB_OldBuildingStone;
}

QString BuildingMaterialName(int material)
{
	switch(material)
	{
	case BM_Wood: return QObject::tr("wood (logs)");
	case BM_Lumber: return QObject::tr("lumber");
	case BM_Metal: return QObject::tr("metal");
	case BM_Magmium: return QObject::tr("magmium");
	case BM_Vulcium: return QObject::tr("vulcium");
	}
	return QObject::tr("stone");
}

bool ConvertBuilding(const OldBuilding::Design& building, AuBdDesign& out, QStringList& log, BuildingInfo* info,
		const BuildingOptions* options)
{
	BuildingInfo own;
	BuildingConverter c(building, out, log, info ? *info : own, options ? *options : BuildingOptions());
	return c.Run();
}

bool AnalyzeConvertedBuilding(AuBdDesign& design, AuBdReport& report, QStringList& msgs)
{
	QProgressDialog progress;
	progress.setMinimumDuration(1000000);
	bool ok = design.FinalizeDesign(msgs, progress);
	progress.reset();
	design.ReportDesign(report);
	return ok;
}

static OldBuilding::Design WithoutSpots(const OldBuilding::Design& building)
{
	OldBuilding::Design drawn(building);
	drawn.details.clear();
	for(size_t i = 0; i < building.details.size(); i++)
		if(!IsSpot(building.details[i].type))
			drawn.details.push_back(building.details[i]);
	return drawn;
}

BuildingModel::BuildingModel(const OldBuilding::Design& building, int material)
	: m_Building(building), m_Lo(LowestDeck(building)), m_Hi(HighestDeck(building)), m_Drawn(WithoutSpots(building)),
	m_BdBuilder(m_Drawn, material, building.industry, m_Lo, m_Hi), m_AsShip(m_BdBuilder.AsShip())
{
	m_AsShip.name = building.name;
	m_AsShip.architect = building.architect;
	m_AsShip.minDeck = m_Lo;
	m_AsShip.maxDeck = m_Hi;
}

BuildingConverter::BuildingConverter(const OldBuilding::Design& building, AuBdDesign& design, QStringList& log,
		BuildingInfo& info, const BuildingOptions& options)
	: BuildingModel(building, options.material), Converter(m_AsShip, design, log, info, ConvertOptions()), m_BdInfo(info),
	m_BdOptions(options), m_HasIndustry(false), m_SensorStations(0)
{
	m_Options.keepOrigin = options.keepOrigin;
	m_BdInfo.industry = building.industry;
	m_BdInfo.material = options.material;
	const DgData& gd = g_Au.LockDataForRead();
	for(DbIndustryArray::const_iterator ii = gd.m_bIndustryArray.cbegin(); ii != gd.m_bIndustryArray.cend(); ii++)
		if((int)(*ii).IndustryId() == building.industry && building.industry != IID_None && (*ii).Structure() == BD_Building)
		{
			m_Industry = *ii;
			m_HasIndustry = true;
			m_BdInfo.industryName = (*ii).m_name;
		}
	g_Au.UnlockData();
}

Tri BuildingConverter::AsTri(const OldBuilding::BTri& b)
{
	Tri t;
	for(int k = 0; k < 3; k++)
	{
		Vertex& v = t.v[k];
		v.pos = b.v[k].pos;
		v.normal = b.v[k].normal;
		v.u = (float)b.v[k].u;
		v.v = (float)b.v[k].v;
		v.ints[0] = b.door;
		v.ints[1] = b.window;
	}
	return t;
}

void BuildingConverter::RenderModels()
{
	std::vector<OldBuilding::Opening> openings;
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		const Detail& d = m_Ship.details[i];
		int t = d.type;
		if(t == DETAILTYPE_LargeHullDoor || t == DETAILTYPE_Door || t == DETAILTYPE_CrewDoor || t == DETAILTYPE_HullDoor
				|| t == DETAILTYPE_LargeDoor || t == DETAILTYPE_LargeCrewDoor || DetailType::IsAnyHatch(t))
		{
			OldBuilding::Opening o;
			o.id = d.id;
			o.type = t;
			o.deck = d.deck;
			o.loc = d.Loc();
			bool repeated = false;
			for(size_t k = 0; k < openings.size(); k++)
				repeated = repeated || openings[k].id == o.id;
			if(repeated)
			{
				Skip(QObject::tr("Door %1 %2 has a duplicate id. No door made.").arg(t).arg(Where(d)));
				continue;
			}
			if(o.id == 0)
			{
				Skip(QObject::tr("Door %1 %2 has no id. No door made.").arg(t).arg(Where(d)));
				continue;
			}
			openings.push_back(o);
			DoorData dd;
			dd.detail = (int)i;
			m_Doors.append(dd);
		}
	}
	m_BdBuilder.SetOpenings(openings, true);
	m_DoorMade.fill(false, m_Doors.size());
	m_DoorPart.fill(0, m_Doors.size());

	OldBuilding::BTriList outside, inside, ground;
	OldBuilding::Builder::Sections sections;
	m_BdBuilder.RenderExterior(outside, false, &sections);
	m_BdBuilder.RenderInteriorDecks(inside, ground);
	m_BdBuilder.RenderExterior(inside, true);

	Vec3 lo(1e30, 1e30, 1e30), hi(-1e30, -1e30, -1e30);
	m_BdInfo.groundHoles = (int)ground.size();
	for(size_t i = 0; i < sections.ground + sections.shell && i < outside.size(); i++)
	{
		if(outside[i].window == 4)
		{
			m_BdInfo.groundHoles++;
			continue;
		}
		const Tri t = AsTri(outside[i]);
		for(int k = 0; k < 3; k++)
		{
			const Vec3& p = t.v[k].pos;
			lo = Vec3(MIN(lo.x, p.x), MIN(lo.y, p.y), MIN(lo.z, p.z));
			hi = Vec3(MAX(p.x, hi.x), MAX(p.y, hi.y), MAX(p.z, hi.z));
		}
		int door = t.v[0].ints[0] - 10;
		if(door >= 0 && door < m_Doors.size())
			m_Doors[door].outside.append(t);
		else
			m_Hull.append(t);
	}
	for(size_t i = 0; i < inside.size(); i++)
	{
		if(inside[i].window == 4)
		{
			m_BdInfo.groundHoles++;
			continue;
		}
		const Tri t = AsTri(inside[i]);
		int door = t.v[0].ints[0] - 10;
		if(door >= 0 && door < m_Doors.size())
			m_Doors[door].inside.append(t);
		else
			m_Inside.append(t);
	}

	for(size_t i = 0; i < m_Building.rooms.size(); i++)
	{
		if(!m_Building.rooms[i].IsRoof())
			continue;
		OldBuilding::BTriList roof;
		m_BdBuilder.RenderRoof(roof, m_Building.rooms[i]);
		if(roof.empty())
			continue;
		for(size_t k = 0; k < roof.size(); k++)
			m_Roofs.append(AsTri(roof[k]));
		m_RoofSizes.append((int)roof.size());
	}

	if(!m_Hull.isEmpty() && !m_Options.keepOrigin)
	{
		m_Offset = Vec3((lo.x + hi.x) / 2, (lo.y + hi.y) / 2, -m_BdOptions.groundLift);
		m_BdInfo.lift = m_BdOptions.groundLift;
	}
	m_Info.offset = AuPoint(m_Offset.x, m_Offset.y, m_Offset.z);
}

bool BuildingConverter::RenderFitting(TriList& out, const Detail& d) const
{
	OldBuilding::BTriList tris;
	if(!m_BdBuilder.RenderFitting(tris, d))
		return false;
	for(size_t i = 0; i < tris.size(); i++)
		out.push_back(AsTri(tris[i]));
	return true;
}

void BuildingConverter::Decorate(AuScFace& face, const Tri& t) const
{
	if(t.v[0].ints[1] == 3)
		face.SetSelfIllumination(1.f);
}

void BuildingConverter::DoorPicture(AuScFaceList& faces, const QVector<Tri>& tris, int picture) const
{
	double keep = picture < 0 ? 1.0 : picture == 0 ? 0.5 : 0.125;
	Vec3 lo(1e30, 1e30, 1e30), hi(-1e30, -1e30, -1e30);
	for(int i = 0; i < tris.size(); i++)
		for(int k = 0; k < 3; k++)
		{
			const Vec3& p = tris[i].v[k].pos;
			lo = Vec3(MIN(lo.x, p.x), MIN(lo.y, p.y), MIN(lo.z, p.z));
			hi = Vec3(MAX(p.x, hi.x), MAX(p.y, hi.y), MAX(p.z, hi.z));
		}
	bool flat = hi.z - lo.z < 0.5;
	bool alongX = hi.x - lo.x >= hi.y - lo.y;
	for(int i = 0; i < tris.size(); i++)
	{
		Tri t = tris[i];
		if(keep < 1.0)
			for(int k = 0; k < 3; k++)
			{
				Vec3& p = t.v[k].pos;
				if(!flat)
					p.z = hi.z - (hi.z - p.z) * keep;
				else if(alongX)
					p.x = lo.x + (p.x - lo.x) * keep;
				else
					p.y = lo.y + (p.y - lo.y) * keep;
			}
		const Vec3 n = Cross(t.v[1].pos - t.v[0].pos, t.v[2].pos - t.v[0].pos);
		if(n.x * n.x + n.y * n.y + n.z * n.z < 1e-16)
			continue;
		faces.append(Face(t));
	}
}

QString BuildingConverter::RoomTypeName(int type) const
{
	static const char* names[25] =
	{
		"", "Barracks", "Command Center", "Cell", "", "Storage", "Hall", "", "Shop", "Liquid Storage", "Kitchen", "Gravity Well",
		"", "Garage", "Living Room", "Open to Story Below", "Radar Room", "Shield Room", "Doctor's Office", "Bedroom",
		"Transporter Room", "Weapon Room", "Roof", "Roof", "Roof",
	};
	return type >= 0 && type < 25 ? QString(names[type]) : QString();
}

void BuildingConverter::VoidProperties(AuScRoomVoid& v, const RoomData& rd, bool doorway) const
{
	static const HOLD_ACCESS access[25] =
	{
		HOLD_Inaccessible, HOLD_Armory, HOLD_Inaccessible, HOLD_Inaccessible, HOLD_Inaccessible,
		HOLD_Hold, HOLD_Inaccessible, HOLD_Inaccessible, HOLD_Inaccessible,
		HOLD_Inaccessible, HOLD_Pantry, HOLD_Inaccessible, HOLD_Inaccessible, HOLD_VehicleBay,
		HOLD_Bar, HOLD_Inaccessible, HOLD_Inaccessible, HOLD_Inaccessible, HOLD_Pharmacy,
		HOLD_Wardrobe, HOLD_Inaccessible, HOLD_Armory, HOLD_Inaccessible, HOLD_Inaccessible,
		HOLD_Inaccessible,
	};
	v.SetHoldAccess(!doorway && rd.type >= 0 && rd.type < 25 ? access[rd.type] : HOLD_Inaccessible);
	v.SetPersonnelAccess(PERSONNEL_Everyone);
	v.SetGravity(rd.type == ROOMTYPE_GravityWell ? G_Zero : G_Natural, AuPoint(0, 0, 1));
}

double BuildingConverter::HullOpeningReach(int roomType) const
{
	double reach = 0;
	const int types[2] = { 0x1d, roomType };
	for(int i = 0; i < 2; i++)
	{
		const OldBuilding::TblProfile& profile = OldBuilding::WallProfile(true, types[i], m_BdOptions.material, false);
		for(int k = 0; k < profile.npoints; k++)
			reach = MAX(profile.points[k * 3], reach);
	}
	return reach;
}

quint64 BuildingConverter::MemoryLimit() const
{
	return AuBdReport::SizeLimit();
}

void BuildingConverter::GiveBayVolume(quint16 part)
{
	Bd().SetBayVolume(part, 1);
}

double BuildingConverter::WallSolidDepth() const
{
	return 2.0;
}

double BuildingConverter::RoofSolidRise() const
{
	return 2.0 + 0.2137;
}

double BuildingConverter::HullVoidDrop(int deck) const
{
	return deck == 0 ? 1.0 : 0.0;
}

double BuildingConverter::HullVoidFrom(double reach) const
{
	return MAX(0.25, reach / 2 - 0.2);
}

double BuildingConverter::DoorwayReach(double reach) const
{
	return HullVoidFrom(reach) + 0.4;
}

void BuildingConverter::BuildSurroundings()
{
	BuildRoofs();
	BuildWindows();
	BuildPoles();
	BuildParkingSpots();
	BuildSite();
	BuildBasins();
	BuildLivestockPosts();
	BuildTurretPlugs();
	BuildThresholds();
	BuildOpenGround();
}

void BuildingConverter::BuildOpenGround()
{
	AuScFaceList faces;
	for(int i = 0; i < m_Hull.size(); i++)
	{
		const Tri& t = m_Hull[i];
		if(fabs(t.v[0].pos.z) > .000001 || fabs(t.v[1].pos.z) > .000001 || fabs(t.v[2].pos.z) > .000001 || t.v[0].normal.z <= 0)
			continue;
		Polygon plan;
		for(int k = 0; k < 3; k++)
			plan.append(P2(t.v[k].pos.x, t.v[k].pos.y));
		double area = SignedArea(plan);
		if(fabs(area) < .000001)
			continue;
		if(area < 0)
			qSwap(plan[1], plan[2]);
		QVector<AuPoint> bottom, top;
		for(int k = 0; k < 3; k++)
		{
			bottom.append(At(plan[k], m_Offset.z));
			top.append(At(plan[k], 0.9));
		}
		AddPrism(faces, bottom, top);
	}
	if(faces.isEmpty())
		return;
	AddHullVoid(faces, 0, QString("hull void over the stories below the ground"));
}

void BuildingConverter::AddLevelSlab(AuScFaceList& faces, const P2& mid, const P2& u, const P2& n, double from, double to,
		double half, double zLow, double zHigh, bool up) const
{
	const P2 c[4] = { mid - u * half + n * from, mid + u * half + n * from, mid + u * half + n * to, mid - u * half + n * to };
	const AuPoint look(0, 0, up ? 1 : -1);
	const double heights[2] = { zLow, zHigh };
	for(int i = 0; i < 2; i++)
		AddQuad(faces, At(c[0], heights[i]), At(c[1], heights[i]), At(c[2], heights[i]), At(c[3], heights[i]), look);
}

void BuildingConverter::BuildTurretPlugs()
{
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		const Detail& d = m_Ship.details[i];
		if(!DetailType::IsTurret(d.type) || DetailType::IsWallTurret(d.type))
			continue;
		const Vec3 loc = d.Loc();
		const P2 at(loc.x, loc.y);
		int room = RoomAt(d.deck, at, 0.05);
		if(!Walkable(room))
			continue;
		double floorZ = d.deck * DeckHeight, half = GridUnit + 0.3 + OffGrid;
		AuScFaceList faces;
		if(RoomAt(d.deck - 1, at, 0.05) < 0)
			AddLevelSlab(faces, at, P2(1, 0), P2(0, 1), -half, half, half, floorZ - KeelDepth, floorZ, false);
		if(RoomAt(d.deck + 1, at, 0.05) < 0)
			AddLevelSlab(faces, at, P2(1, 0), P2(0, 1), -half, half, half, floorZ + VoidCeiling + SolidSkin,
					floorZ + DeckHeight + RoofSolidRise(), true);
		if(faces.isEmpty())
			continue;
		AuScBarrier barrier;
		barrier.AddFaces(faces);
		barrier.SetFaceOpacity(VoidOpacity);
		Add(barrier, QString("solid at the turret %1").arg(Where(d)));
	}
}

void BuildingConverter::BuildThresholds()
{
	struct Way { int deck; P2 mid, u, n; double half; };
	QVector<Way> ways;
	for(int i = 0; i < m_HullDoorSpans.size(); i++)
	{
		const Way w = { m_HullDoorSpans[i].deck, m_HullDoorSpans[i].mid, m_HullDoorSpans[i].u, m_HullDoorSpans[i].n,
				m_HullDoorSpans[i].half };
		ways.append(w);
	}
	for(int i = 0; i < m_OpenSpans.size(); i++)
	{
		const Span& s = m_OpenSpans[i];
		const P2 left = s.u.Left();
		bool roomLeft = RoomAt(s.deck, s.mid + left) >= 0, roomRight = RoomAt(s.deck, s.mid - left) >= 0;
		if(roomLeft == roomRight)
			continue;
		const Way w = { s.deck, s.mid, s.u, roomLeft ? left * -1.0 : left, s.half };
		ways.append(w);
	}
	for(int i = 0; i < ways.size(); i++)
	{
		const Way& w = ways[i];
		if(w.deck == 0)
			continue;
		double floorZ = w.deck * DeckHeight;
		AuScFaceList faces;
		AddLevelSlab(faces, w.mid + w.u * OffGrid, w.u, w.n, -0.3, 2.5, w.half + 0.3, floorZ - KeelDepth, floorZ, false);
		AuScBarrier barrier;
		barrier.AddFaces(faces);
		barrier.SetFaceOpacity(VoidOpacity);
		Add(barrier, QString("solid under the exterior doorway on deck %1").arg(w.deck));
	}
}

bool BuildingConverter::AddNew(AuScPart& part, const QString& what)
{
	int before = m_Design.Parts().size();
	return Add(part, what) && m_Design.Parts().size() > before;
}

void BuildingConverter::BuildWindows()
{
	if(!m_BdOptions.litWindows)
		return;
	double setBack = 0.15;
	const int textures[2] = { OldBuilding::BT_HullWallWindow, OldBuilding::BT_HullTopBottomWindow };
	double low[2], high[2];
	for(int k = 0; k < 2; k++)
	{
		float s, t, u, v;
		OldBuilding::BuildingTexture(textures[k], s, t, u, v);
		low[k] = MIN(t, v) - .0001;
		high[k] = MAX(v, t) + .0001;
	}
	QMap<int, AuScFaceList*> byRoom;
	for(int i = 0; i < m_Hull.size(); i++)
	{
		const Tri& t = m_Hull[i];
		bool panes = false;
		for(int k = 0; k < 2 && !panes; k++)
			panes = t.v[0].v >= low[k] && t.v[0].v <= high[k] && t.v[1].v >= low[k] && t.v[1].v <= high[k] && t.v[2].v >= low[k]
					&& t.v[2].v <= high[k];
		if(!panes || t.v[0].ints[1] == 3)
			continue;
		Vec3 n = Cross(t.v[1].pos - t.v[0].pos, t.v[2].pos - t.v[0].pos);
		double length = sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
		if(length < .00000001)
			continue;
		n = n * (1.0 / length);
		if(n.x * t.v[0].normal.x + n.y * t.v[0].normal.y + n.z * t.v[0].normal.z < 0)
			n = n * -1.0;
		const Vec3 mid((t.v[0].pos.x + t.v[1].pos.x + t.v[2].pos.x) / 3, (t.v[0].pos.y + t.v[1].pos.y + t.v[2].pos.y) / 3,
				(t.v[0].pos.z + t.v[1].pos.z + t.v[2].pos.z) / 3);
		const Vec3 within = mid - n * 1.5;
		int deck = MAX(MIN(m_Hi, (int)floor(within.z / DeckHeight)), m_Lo);
		int room = RoomAt(deck, P2(within.x, within.y), 4.0);
		AuScPoint p[3];
		for(int k = 0; k < 3; k++)
			p[k] = AuScPoint(At(t.v[k].pos - n * setBack), 0.5f, 0.5f, AuPoint(n.x, n.y, n.z));
		AuScFaceTri glass(p[0], p[1], p[2]);
		glass.SetTextureIndex(SCTEXI_Material);
		glass.SetPaint(QColor(34, 44, 58, 255));
		glass.SetOpacity(0.5f);
		if(!byRoom.contains(room))
			byRoom.insert(room, new AuScFaceList);
		byRoom[room]->AddFace(glass);
	}
	for(QMap<int, AuScFaceList*>::iterator ri = byRoom.begin(); ri != byRoom.end(); ri++)
	{
		AuScWindow window;
		window.AddFaces(**ri);
		window.SetGroupName(ri.key() >= 0 ? QString("%1 windows").arg(m_Rooms[ri.key()].name) : QString("Windows"));
		if(AddNew(window, QString("glass of the windows of %1").arg(ri.key() >= 0 ? m_Rooms[ri.key()].name : QString("no room"))))
		{
			m_BdInfo.windows++;
			m_BdInfo.windowTriangles += (*ri)->size();
		}
		delete *ri;
	}
}

void BuildingConverter::BuildRoofs()
{
	int from = 0;
	for(int r = 0; r < m_RoofSizes.size(); r++)
	{
		AuScFaceList faces;
		AddFaces(faces, m_Roofs.mid(from, m_RoofSizes[r]));
		from += m_RoofSizes[r];
		if(faces.isEmpty())
			continue;
		AuScHull hull;
		hull.AddFaces(faces);
		if(AddNew(hull, QString("roof %1").arg(r + 1)))
		{
			m_BdInfo.roofs++;
			m_BdInfo.roofTriangles += faces.size();
		}
	}
}

void BuildingConverter::BuildPoles()
{
	for(size_t i = 0; i < m_Building.details.size(); i++)
	{
		const Detail& d = m_Building.details[i];
		if(d.type != DETAILTYPE_FlagPole && d.type != DETAILTYPE_LightPole)
			continue;
		OldBuilding::BTriList pole;
		if(d.type == DETAILTYPE_FlagPole)
			m_BdBuilder.CreateFlagPole(pole, d.Loc());
		else
			m_BdBuilder.CreateStreetLight(pole, d.Loc());
		QVector<Tri> tris;
		for(size_t k = 0; k < pole.size(); k++)
			tris.append(AsTri(pole[k]));
		m_Poles += tris;
		AuScFaceList faces;
		AddFaces(faces, tris);
		if(faces.isEmpty())
			continue;
		AuScMesh mesh;
		mesh.AddFaces(faces);
		QString what = d.type == DETAILTYPE_FlagPole ? QString("flag pole") : QString("light pole");
		if(!AddNew(mesh, QString("%1 %2").arg(what).arg(Where(d))))
			continue;
		m_BdInfo.poleTriangles += faces.size();
		if(d.type == DETAILTYPE_FlagPole)
		{
			m_BdInfo.flagPoles++;
			const Vec3 foot = d.Loc();
			for(int side = 0; side < 2; side++)
			{
				AuMatrix4x4 plane;
				plane.Translate(At(foot.x, foot.y + (side ? FlagGap : -FlagGap), foot.z + FlagTop - FlagHeight));
				if(side)
					plane.RotateZ(PI);
				plane.RotateX(PI / 2);
				AuScEmpireFlag flag;
				flag.MakeScreen(side ? AuPoint(-FlagHoist - FlagWidth, 0, 0) : AuPoint(FlagHoist, 0, 0),
						side ? AuPoint(-FlagHoist, FlagHeight, 0) : AuPoint(FlagHoist + FlagWidth, FlagHeight, 0), AuMatrix4x4());
				flag.Transform(plane);
				if(AddNew(flag, QString("empire flag of the flag pole %1").arg(Where(d))))
					m_BdInfo.flags++;
			}
			continue;
		}
		m_BdInfo.lightPoles++;
		AuScLightBulb bulb;
		const Vec3 at = d.Loc();
		bulb.MakeIcon(At(at.x, at.y, at.z + LampHeight), 0.f, AuMatrix4x4());
		Add(bulb, QString("light bulb of the light pole %1").arg(Where(d)));
	}
}

void BuildingConverter::BuildSite()
{
	double x0, x1, y0, y1;
	BuildingBounds(x0, x1, y0, y1);
	for(int i = 0; i < m_SiteExtra.size(); i++)
	{
		x0 = MIN(x0, m_SiteExtra[i].x); x1 = MAX(m_SiteExtra[i].x, x1);
		y0 = MIN(y0, m_SiteExtra[i].y); y1 = MAX(m_SiteExtra[i].y, y1);
	}
	x0 -= SiteMargin; y0 -= SiteMargin; x1 += SiteMargin; y1 += SiteMargin;

	quint8 pavement;
	int industry = m_Building.industry;
	bool field = m_HasIndustry && m_Industry.Field() > 0;
	if(field || industry == IID_Farm || industry == IID_Orchard || industry == IID_LoggingCamp || industry == IID_House
			|| industry == IID_Park || industry == IID_Zoo)
		pavement = WORLDTEX_DirtCrackedSmooth;
	else if(industry == IID_Mine || industry == IID_Well || industry == IID_WindPowerPlant || industry == IID_SolarPowerPlant)
		pavement = WORLDTEX_RockTan;
	else if(m_BdOptions.material == BM_Wood)
		pavement = WORLDTEX_DirtSmooth;
	else if(m_BdOptions.material == BM_Vulcium)
		pavement = WORLDTEX_Tarmac;
	else if(m_BdOptions.material == BM_Magmium || m_BdOptions.material == BM_Metal)
		pavement = WORLDTEX_ConcreteHeavy;
	else
		pavement = WORLDTEX_CobblestoneLight;

	if(field)
	{
		double need = m_Industry.Field() * (double)AuBdDesign::AreaFirstField() * FeetPerMeter() * FeetPerMeter() * 1.02;
		double have = (x1 - x0) * (y1 - y0);
		if(have < need)
		{
			double grow = sqrt(need / have);
			double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, hx = (x1 - x0) / 2 * grow, hy = (y1 - y0) / 2 * grow;
			x0 = cx - hx; x1 = cx + hx; y0 = cy - hy; y1 = cy + hy;
		}
	}

	double z = m_Offset.z;
	AuPointArray boundary;
	boundary.append(At(x0, y0, z));
	boundary.append(At(x0, y1, z));
	boundary.append(At(x1, y1, z));
	boundary.append(At(x1, y0, z));
	AuScSite site;
	site.MakeSite(boundary, AuMatrix4x4());
	site.SetPavement(pavement);
	if(!Add(site, QString("site")))
		return;
	m_BdInfo.siteLo = At(x0, y0, z);
	m_BdInfo.siteHi = At(x1, y1, z);
}

void BuildingConverter::BuildLivestockPosts()
{
	if(!m_HasIndustry || m_Industry.LivestockPost() <= 0)
		return;
	for(int i = 0; i < m_Industry.LivestockPost() && i < 10; i++)
	{
		AuScLivestockPost post;
		post.MakeIcon(AuPoint(m_BdInfo.siteLo.x + 4.0 + 6.0 * i, m_BdInfo.siteLo.y + 4.0, 0.0), 0.f, AuMatrix4x4());
		Add(post, QString("livestock post %1").arg(i + 1));
	}
}

void BuildingConverter::SetProperties()
{
	AuBdDesign& design = Bd();
	QString name = QString::fromUtf8(m_Building.name.c_str()).trimmed();
	if(name.isEmpty())
		name = QString("Old Building");
	design.SetName(name);
	design.SetDescription(QString());

	AuDesignTex palette[SCTEXI_Count];
	design.TexturePalette(palette);
	palette[AtlasSlot].SetTexLibId((quint16)BuildingAtlas(m_BdOptions.material));
	design.SetTexturePalette(palette);

	design.SetStructure(BD_Building);
	design.SetHullModule(HullModuleOf(m_BdOptions.material));
	BuildIndustryNeeds();
	SetIndustry();
}

void BuildingConverter::SetIndustry()
{
	AuBdDesign& design = Bd();
	if(!m_HasIndustry)
	{
		design.SetIndustryId(IID_None);
		Note(QObject::tr("Industry %1 cannot be built from a blueprint. Set the industry in the design's properties.")
				.arg(m_Building.industry));
		return;
	}
	const DbIndustry& rule = m_Industry;
	design.SetIndustryId((INDUSTRYID)m_Building.industry);

	QStringList given;
	quint32 total = 0;
	struct Space { qint8 count; quint32 each; const char* name; void (AuBdDesign::*set)(quint32); };
	qint8 offices = rule.Office();
	qint8 shops = rule.Shop();
	if(shops == 0 && (m_Building.industry == IID_Mine || m_Building.industry == IID_Bank || m_Building.industry == IID_Wharf))
		shops = 1;
	if(offices == 0 && (shops > 0 || rule.Generator() > 0))
		offices = 1;
	const Space spaces[] =
	{
		{ rule.Arena(), AuBdDesign::VolumeFirstArena(), "arena", &AuBdDesign::SetArenaVolume },
		{ rule.Auditorium(), AuBdDesign::VolumeFirstAuditorium(), "auditorium", &AuBdDesign::SetAuditoriumVolume },
		{ rule.HomeLarge(), AuBdDesign::VolumeFirstHomeLarge(), "large home", &AuBdDesign::SetHomeLargeVolume },
		{ rule.HomeMedium(), AuBdDesign::VolumeFirstHomeMedium(), "medium home", &AuBdDesign::SetHomeMediumVolume },
		{ rule.HomeSmall(), AuBdDesign::VolumeFirstHomeSmall(), "small home", &AuBdDesign::SetHomeSmallVolume },
		{ rule.Lounge(), AuBdDesign::VolumeFirstLounge(), "lounge", &AuBdDesign::SetLoungeVolume },
		{ offices, AuBdDesign::VolumeFirstOffice(), "office", &AuBdDesign::SetOfficeVolume },
		{ shops, AuBdDesign::VolumeFirstShop(), "workshop", &AuBdDesign::SetShopVolume },
		{ rule.Store(), AuBdDesign::VolumeFirstStore(), "store", &AuBdDesign::SetStoreVolume },
		{ rule.Generator(), AuBdDesign::VolumeFirstGenerator(), "generator", &AuBdDesign::SetPowerPlantVolume },
		{ rule.CargoStorage(), 1, "cubic meter of storage", &AuBdDesign::SetHoldVolume },
		{ rule.Battery(), 1, "cubic meter of battery", &AuBdDesign::SetCapacitorVolume },
	};
	for(size_t i = 0; i < sizeof(spaces) / sizeof(spaces[0]); i++)
	{
		if(spaces[i].count <= 0)
			continue;
		quint32 volume = (quint32)spaces[i].count * spaces[i].each;
		(design.*spaces[i].set)(volume);
		total += volume;
		given.append(QObject::tr("%1 x %2 (%3 cubic meters)").arg((int)spaces[i].count).arg(spaces[i].name).arg(volume));
	}
	if(rule.Battery() > 0)
		design.SetCapacitorModule(CID_CapacitorModule);
	if(rule.Generator() > 0)
	{
		COMMODITYID plant = CID_Invalid;
		switch(m_Building.industry)
		{
		case IID_CoalPowerPlant: plant = CID_CoalPowerPlantModule; break;
		case IID_GasolinePowerPlant: plant = CID_GasolinePowerPlantModule; break;
		case IID_HydroelectricPowerPlant: plant = CID_HydroelectricPowerPlantModule; break;
		case IID_HydrogenPowerPlant: plant = CID_HydrogenPowerPlantModule; break;
		case IID_NaturalGasPowerPlant: plant = CID_NaturalGasPowerPlantModule; break;
		case IID_NuclearPowerPlant: plant = CID_NuclearPowerPlantModule; break;
		case IID_SolarPowerPlant: plant = CID_SolarPowerPlantModule; break;
		case IID_WindPowerPlant: plant = CID_WindPowerPlantModule; break;
		}
		design.SetPowerPlantModule(plant);
	}
	int shieldStations = 0;
	for(int i = 0; i < m_Info.stations.size(); i++)
		if(m_Info.stations[i].detailType == DETAILTYPE_ShieldStation)
			shieldStations++;
	if(m_SensorStations)
	{
		quint32 volume = (quint32)MAX((int)rule.Sensor(), 1);
		design.SetSensorVolume(volume);
		total += volume;
		given.append(QObject::tr("%1 cubic meters of radar").arg(volume));
	}
	if(shieldStations)
	{
		quint32 volume = (quint32)MAX((int)rule.Shield(), 1);
		design.SetShieldVolume(volume);
		total += volume;
		given.append(QObject::tr("%1 cubic meters of shields").arg(volume));
	}
	for(int i = 0; i < m_Info.stations.size(); i++)
		if(m_Info.stations[i].detailType == DETAILTYPE_FireControlStation)
			total += 1;

	double cubicFeet = 0;
	for(int r = 0; r < m_Rooms.size(); r++)
		cubicFeet += fabs(SignedArea(m_Rooms[r].poly)) * DeckHeight;
	double holds = cubicFeet / CubicFeetPerCubicMeter();
	Log(QObject::tr("Industry %1 (%2). The blueprint must hold %3. Given %4 cubic meters in all. The rooms hold about %5.")
			.arg(m_BdInfo.industryName).arg(m_Building.industry)
			.arg(given.isEmpty() ? QObject::tr("nothing in particular") : given.join(", ")).arg(total).arg((int)holds));
	if(total > holds)
		Note(QObject::tr("The %1 industry requires %2 cubic meters. The building holds about %3.").arg(m_BdInfo.industryName)
				.arg(total).arg((int)holds));

	CheckBuildingIndustry(design, m_BdInfo, m_Log);
}

void CheckBuildingIndustry(const AuBdDesign& design, BuildingInfo& info, QStringList& log)
{
	QString head = QString(LogNotDone) + QString(IndustryFaultHead);
	for(int i = log.size(); i > 0; i--)
		if(log[i - 1].startsWith(head))
			log.removeAt(i - 1);
	for(int i = info.skipped.size(); i > 0; i--)
		if(info.skipped[i - 1].startsWith(IndustryFaultHead))
			info.skipped.removeAt(i - 1);
	info.industryFault.clear();

	DbIndustry rule;
	bool known = false;
	const DgData& gd = g_Au.LockDataForRead();
	for(DbIndustryArray::const_iterator ii = gd.m_bIndustryArray.cbegin(); ii != gd.m_bIndustryArray.cend(); ii++)
		if((*ii).IndustryId() == design.IndustryId() && design.IndustryId() != IID_None && (*ii).Structure() == BD_Building)
		{
			rule = *ii;
			known = true;
		}
	g_Au.UnlockData();
	if(!known)
		return;
	AuBdReport report;
	design.ReportDesign(report);
	int fault = report.IndustryCanUse(rule);
	if(!fault)
		return;
	info.industryFault = AuBdReport::IndustryCanUseMessage(fault);
	QString line = QString(IndustryFaultHead) + QObject::tr("%1 industry. %2.").arg(info.industryName)
			.arg(info.industryFault);
	info.skipped.append(line);
	log.append(QString(LogNotDone) + line);
}

void BuildingConverter::ReportTurrets()
{
	int wall = 0, flat = 0;
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		int t = m_Ship.details[i].type;
		if(DetailType::IsWallTurret(t))
			wall++;
		else if(DetailType::IsTurret(t))
			flat++;
	}
	if(wall + flat)
		Note(QObject::tr("Turrets are decoration only. Wall %1, ceiling or floor %2.").arg(wall).arg(flat));
}

void BuildingConverter::ReportTheRest()
{
	int shipOnly = 0;
	for(size_t i = 0; i < m_Building.details.size(); i++)
	{
		int t = m_Building.details[i].type;
		if(t == DETAILTYPE_EngineerStation || t == DETAILTYPE_ManeuverDrive || t == DETAILTYPE_Helm
				|| t == DETAILTYPE_PowerRelayStation || t == DETAILTYPE_PowerPlant || t == DETAILTYPE_Sensors
				|| t == DETAILTYPE_Shields || t == DETAILTYPE_WeaponSystem || t == DETAILTYPE_FtlDrive
				|| t == DETAILTYPE_LifeSupport || (t >= DETAILTYPE_SpaceFighterLoc && t <= DETAILTYPE_SpaceFighterLocLast)
				|| (t >= DETAILTYPE_VehicleLoc && t <= DETAILTYPE_VehicleLocLast) || t == DETAILTYPE_CaptainsChair
				|| t == DETAILTYPE_PivotPoint || t == DETAILTYPE_ContrailEmitter)
			shipOnly++;
	}
	if(shipOnly)
		Note(Counted(shipOnly, QObject::tr("1 piece of spacecraft equipment was left out."),
				QObject::tr("%1 pieces of spacecraft equipment were left out.")));
	for(int i = 0; i < m_Info.doors.size(); i++)
	{
		const ConvertInfo::DoorInfo& door = m_Info.doors[i];
		if(door.kind != ConvertInfo::DoorInfo::HullDoor && door.kind != ConvertInfo::DoorInfo::HullOpening)
			continue;
		double height = door.sideB.z - 1.0;
		if(height > 1.0)
			Note(QObject::tr("The exterior door or opening of %1 is %2 ft above the ground.").arg(door.roomA).arg(height, 0, 'f', 1));
		else if(height < -1.0)
			Note(QObject::tr("The exterior door or opening of %1 is %2 ft below the ground.").arg(door.roomA).arg(-height, 0, 'f', 1));
	}
}

}
