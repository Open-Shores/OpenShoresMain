// Copyright (c) 2026 OpenShores

#include "oldshipconverter.h"

#include <cmath>

namespace OldShip
{

static Vec3 Middle(const Tri& t)
{
	return Vec3((t.v[0].pos.x + t.v[1].pos.x + t.v[2].pos.x) / 3, (t.v[0].pos.y + t.v[1].pos.y + t.v[2].pos.y) / 3,
			(t.v[0].pos.z + t.v[1].pos.z + t.v[2].pos.z) / 3);
}

static QString DetailName(int t)
{
	if(t == DETAILTYPE_ManeuverDrive) return QString("maneuver drive");
	if(t == DETAILTYPE_PowerPlant) return QString("power plant");
	if(t == DETAILTYPE_Sensors) return QString("sensors");
	if(t == DETAILTYPE_Shields) return QString("shields");
	if(t == DETAILTYPE_WeaponSystem) return QString("weapon system");
	if(t == DETAILTYPE_FtlDrive) return QString("FTL drive");
	if(t == DETAILTYPE_LifeSupport) return QString("life support");
	if(t == DETAILTYPE_SurgeryUnit) return QString("surgery unit");
	if(t == DETAILTYPE_TransporterPad) return QString("transporter pad");
	if(DetailType::Bunks(t) == 2) return QString("double berth");
	if(DetailType::Bunks(t) == 1) return QString("single berth");
	if(DetailType::IsAnyHatch(t)) return QString("ladder");
	if(DetailType::IsStairs(t)) return QString("stairs");
	return QString("detail type %1").arg(t);
}

static void AddKeel(const Converter& c, AuScFaceList& faces, const QVector<Tri>& tris)
{
	for(int i = 0; i < tris.size(); i++)
	{
		const Tri& t = tris[i];
		const Vec3 n = Cross(t.v[1].pos - t.v[0].pos, t.v[2].pos - t.v[0].pos);
		double length = sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
		if(length < .00000001 || fabs(n.z) < 0.999 * length || t.v[0].normal.z >= 0)
			continue;
		const AuPoint down(0, 0, -1), drop(0, 0, -KeelDepth);
		AuPoint a = c.At(t.v[0].pos), b = c.At(t.v[1].pos), d = c.At(t.v[2].pos);
		AddTri(faces, a, b, d, down);
		AddTri(faces, a + drop, b + drop, d + drop, down);
	}
}

static void AddRoof(const Converter& c, AuScFaceList& faces, const QVector<Tri>& tris)
{
	for(int i = 0; i < tris.size(); i++)
	{
		const Tri& t = tris[i];
		const Vec3 n = Cross(t.v[1].pos - t.v[0].pos, t.v[2].pos - t.v[0].pos);
		double length = sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
		if(length < .00000001 || fabs(n.z) < 0.999 * length || t.v[0].normal.z <= 0)
			continue;
		const AuPoint up(0, 0, 1), under(0, 0, -(DeckHeight - VoidCeiling) + SolidSkin), over(0, 0, c.RoofSolidRise());
		AuPoint a = c.At(t.v[0].pos), b = c.At(t.v[1].pos), d = c.At(t.v[2].pos);
		AddTri(faces, a + under, b + under, d + under, up);
		AddTri(faces, a + over, b + over, d + over, up);
	}
}

void Converter::BuildHull()
{
	QMap<int, QVector<Tri> > byDeck;
	for(int i = 0; i < m_Hull.size(); i++)
	{
		const Tri& t = m_Hull[i];
		const Vec3 mid = Middle(t);
		int deck;
		double z0 = t.v[0].pos.z;
		if(t.v[0].ints[1] & CapShapedTag)
			deck = (t.v[0].ints[1] & 0xff) - 64;
		else if(fabs(t.v[1].pos.z - z0) < .000001 && fabs(t.v[2].pos.z - z0) < .000001)
		{
			int level = ClosestDeck(z0);
			deck = t.v[0].normal.z > 0 ? level - 1 : level;
		}
		else
			deck = (int)floor(mid.z / DeckHeight);
		deck = MAX(MIN(m_Ship.maxDeck, deck), m_Ship.minDeck);
		byDeck[deck].append(t);
	}
	for(QMap<int, QVector<Tri> >::const_iterator di = byDeck.constBegin(); di != byDeck.constEnd(); di++)
	{
		AuScFaceList faces;
		m_PaintHull = true;
		AddFaces(faces, di.value());
		m_PaintHull = false;
		if(faces.isEmpty())
			continue;
		AuScHull hull;
		hull.AddFaces(faces);
		if(Add(hull, QString("hull of deck %1").arg(di.key())))
			m_Info.hullTriangles += faces.size();

		AuScFaceList keel;
		AddKeel(*this, keel, di.value());
		if(!keel.isEmpty())
		{
			AuScBarrier barrier;
			barrier.AddFaces(keel);
			barrier.SetFaceOpacity(VoidOpacity);
			Add(barrier, QString("solid under the bottom of deck %1").arg(di.key()));
		}
		AuScFaceList roof;
		AddRoof(*this, roof, di.value());
		if(!roof.isEmpty())
		{
			AuScBarrier barrier;
			barrier.AddFaces(roof);
			barrier.SetFaceOpacity(VoidOpacity);
			Add(barrier, QString("solid over the top of deck %1").arg(di.key()));
		}
	}
	for(int i = 0; i < m_Doors.size(); i++)
	{
		AuScFaceList plug;
		if(m_DoorMade[i] && m_DoorPart[i])
			AddKeel(*this, plug, m_Doors[i].outside);
		if(plug.isEmpty())
			continue;
		AuScBarrier barrier;
		barrier.AddFaces(plug);
		barrier.SetFaceOpacity(VoidOpacity);
		barrier.SetAssociatedPart(m_DoorPart[i], AuScDoor::Closed);
		Add(barrier, QString("solid under the hull hatch %1").arg(Where(m_Ship.details[m_Doors[i].detail])));
	}
	for(int i = 0; i < m_Doors.size(); i++)
	{
		AuScFaceList plug;
		if(m_DoorMade[i] && m_DoorPart[i])
			AddRoof(*this, plug, m_Doors[i].outside);
		if(plug.isEmpty())
			continue;
		AuScBarrier barrier;
		barrier.AddFaces(plug);
		barrier.SetFaceOpacity(VoidOpacity);
		barrier.SetAssociatedPart(m_DoorPart[i], AuScDoor::Closed);
		Add(barrier, QString("solid over the hull hatch %1").arg(Where(m_Ship.details[m_Doors[i].detail])));
	}
	BuildWallSolids();
}

void Converter::BuildWallSolids()
{
	double wallDepth = WallSolidDepth();
	QMap<int, AuScFaceList*> byDeck;
	for(int r = 0; r < m_Rooms.size(); r++)
	{
		const RoomData& rd = m_Rooms[r];
		int n = rd.poly.size();
		Polygon inside;
		if(rd.inner.size() != n || n < 3 || !Inset(rd.inner, -SolidSkin, inside))
			continue;
		double z0 = rd.floorZ - (DeckHeight - VoidCeiling) + 0.3 + OffGrid, z1 = rd.floorZ + VoidCeiling + 0.3 + OffGrid;
		for(int k = 0; k < n; k++)
		{
			const P2& a = rd.poly[k];
			const P2& b = rd.poly[(k + 1) % n];
			double length = (b - a).Length();
			const P2 u = (b - a).Unit(), out = u.Left() * -1.0;
			int count = MAX((int)floor(length / 0.25 + 0.5), 1);
			QVector<int> solid(count);
			for(int i = 0; i < count; i++)
			{
				const P2 q = a + u * (length * (i + 0.5) / count);
				int is = RoomAt(rd.deck, q + out * 0.3) < 0 ? 1 : 0;
				for(int o = 0; o < m_OpenSpans.size() && is; o++)
					if(m_OpenSpans[o].deck == rd.deck && fabs(u.Cross(m_OpenSpans[o].u)) < 0.1
							&& fabs((q - m_OpenSpans[o].mid).Dot(m_OpenSpans[o].u)) <= m_OpenSpans[o].half + 0.15
							&& fabs((q - m_OpenSpans[o].mid).Cross(m_OpenSpans[o].u)) < 0.5)
						is = 0;
				for(int o = 0; o < m_HullDoorSpans.size() && is; o++)
				{
					const HullDoorSpan& span = m_HullDoorSpans[o];
					if(span.deck != rd.deck || fabs(u.Cross(span.u)) > 0.1 || fabs((q - span.mid).Cross(span.u)) > 0.5)
						continue;
					double off = fabs((q - span.mid).Dot(span.u));
					if(off <= span.half + 0.15)
						is = 0;
					else if(off <= span.half + 1.3)
						is = 2;
				}
				for(int o = 0; o < m_WallClear.size() && is; o++)
					if(m_WallClear[o].deck == rd.deck && (q - m_WallClear[o].at).Length() < m_WallClear[o].radius)
						is = 0;
				solid[i] = is;
			}
			const P2& before = rd.poly[(k + n - 1) % n];
			const P2& after = rd.poly[(k + 2) % n];
			const P2 ub = (a - before).Unit(), ua = (after - b).Unit();
			bool turnsAtStart = RoomAt(rd.deck, a - ub * 0.2 + ub.Left() * -0.3) < 0;
			bool turnsAtEnd = RoomAt(rd.deck, b + ua * 0.2 + ua.Left() * -0.3) < 0;
			double pastStart = turnsAtStart ? (ub.Cross(u) > 0 ? wallDepth + OffGrid : -OffGrid) : OffGrid;
			double pastEnd = turnsAtEnd ? (u.Cross(ua) > 0 ? wallDepth + OffGrid : -OffGrid) : OffGrid;
			double skinIn = (inside[k] - a).Dot(out) * -1.0;
			for(int i = 0; i < count; )
			{
				if(!solid[i])
				{
					i++;
					continue;
				}
				int j = i;
				while(j < count && solid[j] == solid[i])
					j++;
				bool thin = solid[i] == 2;
				double s0 = length * i / count + OffGrid, s1 = length * j / count + OffGrid,
						depth = thin ? 0.05 : wallDepth;
				P2 in0 = a + u * s0 - out * skinIn, out0 = a + u * s0 + out * depth;
				P2 in1 = a + u * s1 - out * skinIn, out1 = a + u * s1 + out * depth;
				if(i == 0)
				{
					in0 = turnsAtStart ? inside[k] : a - u * pastStart - out * skinIn;
					out0 = a - u * pastStart + out * depth;
				}
				if(j == count)
				{
					in1 = turnsAtEnd ? inside[(k + 1) % n] : b + u * pastEnd - out * skinIn;
					out1 = b + u * pastEnd + out * depth;
				}
				Polygon plan;
				plan << out0 << out1 << in1 << in0;
				if(SignedArea(plan) > 0.01)
				{
					QVector<AuPoint> bottom, top;
					for(int c = 0; c < 4; c++)
					{
						bottom.append(At(plan[c], z0));
						top.append(At(plan[c], z1));
					}
					if(!byDeck.contains(rd.deck))
						byDeck.insert(rd.deck, new AuScFaceList);
					AddPrism(*byDeck[rd.deck], bottom, top);
				}
				i = j;
			}
		}
	}
	for(QMap<int, AuScFaceList*>::iterator di = byDeck.begin(); di != byDeck.end(); di++)
	{
		AuScBarrier barrier;
		barrier.AddFaces(**di);
		barrier.SetFaceOpacity(VoidOpacity);
		Add(barrier, QString("solid in the hull walls of deck %1").arg(di.key()));
		delete *di;
	}
	for(int i = 0; i < m_HullDoorSpans.size(); i++)
	{
		const HullDoorSpan& s = m_HullDoorSpans[i];
		int room = RoomAt(s.deck, s.mid - s.n);
		if(!Walkable(room))
			continue;
		double floorZ = s.deck * DeckHeight;
		double skinIn = DistanceTo(m_Rooms[room].inner, s.mid) - SolidSkin;
		if(skinIn <= 0)
			continue;
		AuScFaceList plug;
		AddWallBox(plug, s.mid, s.u, s.n, -skinIn, wallDepth, s.half + 0.15, floorZ - (DeckHeight - VoidCeiling) + 0.3,
				floorZ + VoidCeiling + 0.3);
		AuScBarrier barrier;
		barrier.AddFaces(plug);
		barrier.SetFaceOpacity(VoidOpacity);
		barrier.SetAssociatedPart(s.part, AuScDoor::Closed);
		Add(barrier, QString("solid in the hull door of part %1").arg(s.part));
	}
}

void Converter::BuildRoomSurfaces()
{
	QVector<QVector<Tri> > byRoom(m_Rooms.size() + 1);
	for(int i = 0; i < m_Inside.size(); i++)
	{
		const Tri& t = m_Inside[i];
		const Vec3 mid = Middle(t);
		const Vec3& n = t.v[0].normal;
		const Vec3 in(mid.x + n.x * 0.25, mid.y + n.y * 0.25, mid.z + n.z * 0.25);
		int deck = MAX(MIN(m_Ship.maxDeck, (int)floor(in.z / DeckHeight)), m_Ship.minDeck);
		int room = RoomAt(deck, P2(in.x, in.y), 1000000000.);
		byRoom[room < 0 ? m_Rooms.size() : room].append(t);
	}
	for(int r = 0; r <= m_Rooms.size(); r++)
	{
		AuScFaceList faces;
		m_PaintRoom = r < m_Rooms.size() ? r : -1;
		AddFaces(faces, byRoom[r]);
		m_PaintRoom = -1;
		if(faces.isEmpty())
			continue;
		AuScRoom room;
		room.AddFaces(faces);
		if(r < m_Rooms.size())
			room.SetGroupName(m_Rooms[r].name);
		room.SetInteriorLighting(false, r < m_Rooms.size() ? (INTERIOR_LIGHT)InsideLight(r) : INTLIGHT_Bright);
		if(Add(room, r < m_Rooms.size() ? QString("surfaces of %1").arg(m_Rooms[r].name) : QString("surfaces of no room")))
			m_Info.roomTriangles += faces.size();
	}
}

void Converter::BuildFittings()
{
	QSet<QString> seen;
	m_Design.Parts().RefreshObstructionsCache();
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		const Detail& d = m_Ship.details[i];
		int t = d.type;
		TriList tris;
		if(!RenderFitting(tris, d) || tris.empty())
			continue;
		double sx = 0, sy = 0, sz = 0, su = 0;
		for(size_t k = 0; k < tris.size(); k++)
			for(int v = 0; v < 3; v++)
			{
				sx += tris[k].v[v].pos.x;
				sy += tris[k].v[v].pos.y;
				sz += tris[k].v[v].pos.z;
				su += tris[k].v[v].u + tris[k].v[v].v;
			}
		QString key = QString("%1/%2/%3/%4/%5").arg(tris.size()).arg(sx, 0, 'f', 2).arg(sy, 0, 'f', 2).arg(sz, 0, 'f', 2)
				.arg(su, 0, 'f', 3);
		if(seen.contains(key))
		{
			Skip(QObject::tr("A second %1 %2 is left out. The game refuses two identical parts.").arg(DetailName(t)).arg(Where(d)));
			continue;
		}
		seen.insert(key);

		bool ladder = DetailType::IsAnyHatch(t);
		int deck = ladder ? d.deck - 1 : d.deck;
		const Vec3 loc = d.Loc();
		int room = RoomAt(deck, P2(loc.x, loc.y), 0.05);
		if(room < 0)
		{
			Skip(QObject::tr("The %1 %2 is not in a room. Its model is left out.").arg(DetailName(t)).arg(Where(d)));
			continue;
		}
		QVector<Tri> list;
		bool outside = false, inside = false;
		for(size_t k = 0; k < tris.size(); k++)
		{
			list.append(tris[k]);
			for(int v = 0; v < 3 && !(outside && inside); v++)
			{
				bool in = m_Design.Parts().IsInsideObstructionModel(At(tris[k].v[v].pos));
				outside = outside || !in;
				inside = inside || in;
			}
		}
		if(!inside)
		{
			Skip(QObject::tr("The %1 %2 is outside the hull. Its model is left out.").arg(DetailName(t)).arg(Where(d)));
			continue;
		}
		AuScFaceList faces;
		AddFaces(faces, list);
		if(faces.isEmpty())
			continue;
		AuScMesh plain;
		AuScRoom poking;
		poking.SetInteriorLighting(false, INTLIGHT_Bright);
		AuScMeshBase& mesh = outside ? (AuScMeshBase&)poking : (AuScMeshBase&)plain;
		mesh.AddFaces(faces);
		mesh.SetGroupName(m_Rooms[room].name);
		if(Add(mesh, QString("%1 %2").arg(DetailName(t)).arg(Where(d))))
			m_Info.fittingTriangles += faces.size();
	}
}

}
