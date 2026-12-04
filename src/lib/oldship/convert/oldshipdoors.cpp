// Copyright (c) 2026 OpenShores

#include "oldshipconverter.h"

#include <cmath>
#include <memory>

namespace OldShip
{

static bool DoorTile(const Tri& t, ShipTex& half)
{
	static const ShipTex tiles[9] =
	{
		ST_IntDoorHalfOpen, ST_CrewDoorHalfOpen, ST_HullDoorHalfOpen, ST_LargeDoorHalfOpen, ST_LargeCrewDoorHalfOpen,
		ST_LargeHullDoorHalfOpen, ST_IntHatchHalfOpen, ST_CrewHatchHalfOpen, ST_HullHatchHalfOpen,
	};
	float u = (t.v[0].u + t.v[1].u + t.v[2].u) / 3, v = (t.v[0].v + t.v[1].v + t.v[2].v) / 3;
	for(int i = 0; i < 9; i++)
	{
		float s0, t0, s1, t1;
		ShipTexture(tiles[i], s0, t0, s1, t1);
		if(u >= s0 && u <= s1 && v >= t0 && v <= t1)
		{
			half = tiles[i];
			return true;
		}
	}
	return false;
}

int BuildDoorStates(const Converter& c, AuScDoor& door, const DoorData& dd)
{
	QVector<Tri> tris = dd.outside;
	tris += dd.inside;
	int count = 0;
	for(int state = AuScDoor::Closed; state < AuScDoor::STATES_Count; state++)
	{
		int picture;
		if(state == AuScDoor::Closed || state == AuScDoor::StuckClosed || state == AuScDoor::LockedClosed
				|| state <= AuScDoor::Open30)
			picture = -1;
		else if(state >= AuScDoor::Open40 && state <= AuScDoor::Open70)
			picture = 0;
		else
			picture = 1;
		AuScFaceList faces;
		c.DoorPicture(faces, tris, picture);
		if(faces.isEmpty())
			return 0;
		if(state != AuScDoor::Closed)
			door.AddState((quint8)state);
		door.AddFaces(faces);
		count += faces.size();
	}
	door.SetState(AuScDoor::Closed);
	door.SetDoorProperties(Qt::Unchecked, Qt::Unchecked, Qt::Unchecked, Qt::Unchecked, Qt::Unchecked);
	return count;
}

void Converter::DoorPicture(AuScFaceList& faces, const QVector<Tri>& tris, int picture) const
{
	for(int i = 0; i < tris.size(); i++)
	{
		ShipTex half;
		if(DoorTile(tris[i], half))
			faces.append(Face(tris[i], half, (ShipTex)(half + picture)));
		else
			faces.append(Face(tris[i]));
	}
}

double Converter::HullOpeningReach(int roomType) const
{
	double reach = 0;
	std::vector<Vec3> profile;
	std::vector<int> runs;
	WallProfile(0x1d, m_Ship.armor, profile, runs);
	for(size_t k = 0; k < profile.size(); k++)
		reach = MAX(profile[k].x, reach);
	WallProfile(roomType, m_Ship.armor, profile, runs);
	for(size_t k = 0; k < profile.size(); k++)
		reach = MAX(profile[k].x, reach);
	return reach;
}

static double HullPast(const P2& n)
{
	return fabs(n.x) > 0.1 && fabs(n.y) > 0.1 ? 4.5 : 3.0;
}

static QString DoorName(int type)
{
	switch(type)
	{
	case DETAILTYPE_LargeHullDoor: return QObject::tr("large hull door");
	case DETAILTYPE_Door: return QObject::tr("door");
	case DETAILTYPE_CrewDoor: return QObject::tr("crew door");
	case DETAILTYPE_HullDoor: return QObject::tr("hull door");
	case DETAILTYPE_LargeDoor: return QObject::tr("large door");
	}
	return QObject::tr("large crew door");
}

static void CrossingEnds(const P2& m, const P2& n, double inside, double outside, P2& planA, P2& planB, bool& slant)
{
	slant = fabs(n.x) > 0.1 && fabs(n.y) > 0.1;
	planA = m - n * inside;
	planB = m + n * outside;
}

void Converter::BuildDoors()
{
	for(int di = 0; di < m_Doors.size(); di++)
	{
		const DoorData& dd = m_Doors[di];
		const Detail& d = m_Ship.details[dd.detail];
		if(DetailType::IsAnyHatch(d.type))
			continue;
		QString typeName = DoorName(d.type);
		if(dd.outside.isEmpty() && dd.inside.isEmpty())
		{
			Skip(QObject::tr("The %1 %2 does not fit its wall. No door made.").arg(typeName).arg(Where(d)));
			continue;
		}

		const Vec3 loc = d.Loc();
		P2 m(loc.x, loc.y);
		double floorZ = d.deck * DeckHeight;
		QVector<Tri> tris = dd.outside;
		tris += dd.inside;
		double lowest = 1e30;
		for(int i = 0; i < tris.size(); i++)
			for(int k = 0; k < 3; k++)
				lowest = MIN(lowest, tris[i].v[k].pos.z);
		QVector<P2> foot;
		for(int i = 0; i < tris.size(); i++)
			for(int k = 0; k < 3; k++)
				if(tris[i].v[k].pos.z <= lowest + 0.01)
					foot.append(P2(tris[i].v[k].pos.x, tris[i].v[k].pos.y));
		P2 a = foot[0], b = foot[0];
		for(int i = 0; i < foot.size(); i++)
			for(int k = i + 1; k < foot.size(); k++)
				if((foot[i] - foot[k]).Length() > (a - b).Length())
				{
					a = foot[i];
					b = foot[k];
				}
		if((a - b).Length() < 1.0)
		{
			Skip(QObject::tr("The %1 %2 has no width. No door made.").arg(typeName).arg(Where(d)));
			continue;
		}
		const P2 u = (b - a).Unit();
		P2 n = u.Left();
		double half = (b - a).Length() / 2;
		double offCenter = ((a + b) * 0.5 - m).Dot(u);
		if((d.type == DETAILTYPE_LargeHullDoor || d.type == DETAILTYPE_LargeDoor || d.type == DETAILTYPE_LargeCrewDoor)
				&& fabs(offCenter) > 0.05)
			m = m + u * offCenter;
		int roomA = RoomAt(d.deck, m - n), roomB = RoomAt(d.deck, m + n);
		if(roomA < 0 && roomB >= 0)
		{
			n = n * -1.0;
			qSwap(roomA, roomB);
		}
		if(roomA < 0)
		{
			Skip(QObject::tr("The %1 %2 has no room on either side. No door made.").arg(typeName).arg(Where(d)));
			continue;
		}
		bool hull = roomB < 0;
		double reach = 0;
		for(int i = 0; i < tris.size(); i++)
			for(int k = 0; k < 3; k++)
				reach = MAX((P2(tris[i].v[k].pos.x, tris[i].v[k].pos.y) - m).Dot(n), reach);

		bool opening = DoorsAreOpenings();
		quint16 id = 0;
		if(!opening)
		{
			AuScDoor door;
			int faces = BuildDoorStates(*this, door, dd);
			door.SetHullDoor(hull);
			double outer = hull ? reach + 0.4 : 0.4;
			door.SetDoorOpLocs(At(m - n * 0.4, floorZ + SwitchHeight), At(m + n * outer, floorZ + SwitchHeight));
			door.SetGroupName(m_Rooms[roomA].name);
			id = Add(door, QString("%1 %2").arg(typeName).arg(Where(d)));
			if(!id)
				continue;
			m_Info.doorTriangles += faces;
		}
		m_DoorMade[di] = true;
		m_DoorPart[di] = id;

		ConvertInfo::DoorInfo info;
		if(opening)
			info.kind = hull ? ConvertInfo::DoorInfo::HullOpening : ConvertInfo::DoorInfo::Opening;
		else
			info.kind = hull ? ConvertInfo::DoorInfo::HullDoor : ConvertInfo::DoorInfo::Door;
		info.detailType = d.type;
		info.detailId = d.id;
		info.part = id;
		info.roomA = RoomName(roomA);
		info.roomB = RoomName(roomB);
		info.ladder = 0;
		info.mid = At(m + n * (hull ? reach / 2 : 0.0), floorZ + 1.0);

		double way = half > 2.6 ? half - 0.75 : MIN(DoorwayHalfWidth, half - 0.4);
		double z0 = floorZ + VoidFloor - DoorwayDip, z1 = floorZ + DoorwayHeight;
		double into = VoidInset + VoidOverlap;
		bool wayA = Walkable(roomA), wayB = Walkable(roomB);
		if(!wayA || (!hull && !wayB))
			Log(QObject::tr("The %1 %2 leads into %3, which cannot be entered.").arg(typeName).arg(Where(d))
					.arg(RoomName(wayA ? roomB : roomA)));
		if(opening && !hull)
		{
			AuScFaceList boxA, boxB;
			AddWallBox(boxA, m, u, n, wayA ? -into : -0.1, 0.15, way, z0, z1);
			AddRoomVoid(boxA, roomA, 0, QString("doorway void of the %1 %2").arg(typeName).arg(Where(d)));
			AddWallBox(boxB, m, u, n, -0.15, wayB ? into : 0.1, way, z0, z1);
			AddRoomVoid(boxB, roomB, 0, QString("doorway void of the %1 %2").arg(typeName).arg(Where(d)));
		}
		else
		{
			AuScFaceList box;
			AddWallBox(box, m, u, n, wayA ? -into : -0.1, hull ? DoorwayReach(reach) : (wayB ? into : 0.1), way, z0, z1);
			AddRoomVoid(box, roomA, id, QString("doorway void of the %1 %2").arg(typeName).arg(Where(d)));
		}
		if(opening)
		{
			Span span = { d.deck, m, u, way };
			m_OpenSpans.append(span);
		}
		double outside = 2.0;
		if(hull)
		{
			if(!opening)
			{
				HullDoorSpan span = { d.deck, m, u, n, way, id };
				m_HullDoorSpans.append(span);
			}
			AuScFaceList through, beyond;
			double from = HullVoidFrom(reach);
			AddWallBox(through, m, u, n, from, MAX(from + 0.3, reach + 0.3), way, z0, z1);
			AddHullVoid(through, id, QString("hull void in the %1 %2").arg(typeName).arg(Where(d)));
			AddWallBox(beyond, m, u, n, MAX(from, reach + 0.1), reach + HullMargin + HullPast(n), way + 1.0, z0, z1);
			outside = reach + HullMargin + HullPast(n) - 0.5;
			AddHullVoid(beyond, id, QString("hull void outside the %1 %2").arg(typeName).arg(Where(d)));
			HullWay hw = { d.deck, m, u, n, way + 1.0, reach + HullMargin + HullPast(n), id,
					QString("%1 %2").arg(typeName).arg(Where(d)) };
			m_HullWays.append(hw);
			if(HullVoidDrop(d.deck) > 0)
			{
				AuScFaceList pit;
				AddGroundPit(pit, d.deck, m, u, n, from, reach + HullMargin + HullPast(n), way, z0 - HullVoidDrop(d.deck),
						z0 + 0.1);
				if(!pit.isEmpty())
					AddHullVoid(pit, id, QString("hull void in the ground outside the %1 %2").arg(typeName).arg(Where(d)));
			}
		}

		double inside = PathReach(roomA, m, n * -1.0);
		if(!hull)
			outside = PathReach(roomB, m, n);
		P2 planA, planB;
		bool slant = false;
		CrossingEnds(m, n, inside, outside, planA, planB, slant);
		AuPoint endA = At(planA, floorZ + PathHeight), endB = At(planB, floorZ + PathHeight);
		info.sideA = At(planA, floorZ + 1.0);
		info.sideB = At(planB, floorZ + 1.0);
		if(wayA && (hull || wayB))
		{
			if(slant)
			{
				AddWalkPath(endA, At(m, floorZ + PathHeight), id);
				AddWalkPath(At(m, floorZ + PathHeight), endB, id);
			}
			else
				AddWalkPath(endA, endB, id);
			DoorSide sa = { roomA, endA, planA };
			m_DoorSides.append(sa);
			if(!hull)
			{
				DoorSide sb = { roomB, endB, planB };
				m_DoorSides.append(sb);
			}
		}
		m_Info.doors.append(info);
	}
}

void Converter::AddGroundPit(AuScFaceList& pit, int deck, const P2& m, const P2& u, const P2& n, double from, double to,
		double half, double zLow, double zHigh)
{
	int strips = MAX((int)ceil(2 * half / 1.0), 1), steps = MAX((int)ceil((to - from) / 0.5), 1);
	double width = 2 * half / strips, step = (to - from) / steps;
	QVector<bool> closeBy(strips * steps, false);
	int cut = 0;
	for(int s = 0; s < strips; s++)
		for(int i = 0; i < steps; i++)
		{
			const P2 middle = m + u * (-half + (s + 0.5) * width) + n * (from + (i + 0.5) * step);
			const P2 at[5] = { middle, middle - u * (width / 2) - n * (step / 2), middle + u * (width / 2) - n * (step / 2),
					middle + u * (width / 2) + n * (step / 2), middle - u * (width / 2) + n * (step / 2) };
			bool close = false;
			for(int r = 0; r < m_Rooms.size() && !close; r++)
			{
				if(m_Rooms[r].deck != deck - 1 || m_Rooms[r].inner.isEmpty())
					continue;
				for(int k = 0; k < 5 && !close; k++)
					close = DistanceTo(m_Rooms[r].inner, at[k]) < 1.02;
			}
			closeBy[s * steps + i] = close;
			if(close)
				cut++;
		}
	if(!cut)
	{
		AddWallBox(pit, m, u, n, from, to, half, zLow, zHigh);
		return;
	}
	for(int s = 0; s < strips; s++)
	{
		const P2 middle = m + u * (-half + (s + 0.5) * width);
		for(int i = 0; i < steps; )
		{
			if(closeBy[s * steps + i])
			{
				i++;
				continue;
			}
			int j = i;
			while(j < steps && !closeBy[s * steps + j])
				j++;
			AddWallBox(pit, middle, u, n, from + i * step, from + j * step, width / 2, zLow, zHigh);
			i = j;
		}
	}
}

void Converter::BuildOpenings()
{
	int made = 0;
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		const Detail& d = m_Ship.details[i];
		if(d.type != DETAILTYPE_WallOpening && d.type != DETAILTYPE_HullOpening)
			continue;
		QString typeName = d.type == DETAILTYPE_WallOpening ? QString("wall opening") : QString("hull opening");
		const Vec3 loc = d.Loc();
		const P2 m(loc.x, loc.y);
		double floorZ = d.deck * DeckHeight;
		bool found = false;
		P2 u;
		for(int r = 0; r < m_Rooms.size() && !found; r++)
		{
			const RoomData& rd = m_Rooms[r];
			if(rd.deck != d.deck)
				continue;
			for(int k = 0; k < rd.poly.size() && !found; k++)
			{
				const P2& a = rd.poly[k];
				const P2& b = rd.poly[(k + 1) % rd.poly.size()];
				const P2 e = (b - a).Unit();
				double along = (m - a).Dot(e);
				if(fabs((m - a).Cross(e)) < .001 && along > .001 && along < (b - a).Length() - .001)
				{
					u = e;
					found = true;
				}
			}
		}
		if(!found)
		{
			Skip(QObject::tr("The %1 %2 is not on a wall. Left out.").arg(typeName).arg(Where(d)));
			continue;
		}
		P2 n = u.Left();
		int roomA = RoomAt(d.deck, m - n), roomB = RoomAt(d.deck, m + n);
		if(roomA < 0 && roomB >= 0)
		{
			n = n * -1.0;
			qSwap(roomA, roomB);
		}
		bool hull = roomB < 0;
		if(roomA < 0 || !Walkable(roomA) || (!hull && !Walkable(roomB)) || (hull != (d.type == DETAILTYPE_HullOpening)))
		{
			Skip(QObject::tr("The %1 %2 does not join two enterable rooms%3. No way through made.").arg(typeName).arg(Where(d))
					.arg(d.type == DETAILTYPE_HullOpening ? QObject::tr(" or a room and the outside") : QString()));
			continue;
		}
		double back, ahead;
		WallStretch(d.deck, m, u, n, back, ahead);
		const P2 mid = m + u * ((ahead - back) / 2);
		bool twice = false;
		for(int o = 0; o < m_OpenSpans.size(); o++)
			twice = twice || (m_OpenSpans[o].deck == d.deck && (m_OpenSpans[o].mid - mid).Length() < 0.1);
		if(twice)
		{
			Skip(QObject::tr("The %1 %2 is in a wall another opening already opens. Left out.").arg(typeName).arg(Where(d)));
			continue;
		}
		double half = (ahead + back) / 2 - (hull ? 1.0 : 0.0) - (VoidInset + 0.1);
		if(half < 0.75)
		{
			Skip(QObject::tr("The %1 %2 is too narrow to walk through.").arg(typeName).arg(Where(d)));
			continue;
		}
		double z0 = floorZ + VoidFloor - DoorwayDip, z1 = floorZ + DoorwayHeight;
		double into = VoidInset + VoidOverlap;

		ConvertInfo::DoorInfo info;
		info.kind = hull ? ConvertInfo::DoorInfo::HullOpening : ConvertInfo::DoorInfo::Opening;
		info.detailType = d.type;
		info.detailId = d.id;
		info.part = 0;
		info.ladder = 0;
		info.roomA = RoomName(roomA);
		info.roomB = RoomName(roomB);
		double outside = 2.0;
		if(!hull)
		{
			AuScFaceList boxA, boxB;
			AddWallBox(boxA, mid, u, n, -into, 0.15, half, z0, z1);
			AddRoomVoid(boxA, roomA, 0, QString("void of the %1 %2").arg(typeName).arg(Where(d)));
			AddWallBox(boxB, mid, u, n, -0.15, into, half, z0 - DoorwayDip, z1);
			AddRoomVoid(boxB, roomB, 0, QString("void of the %1 %2").arg(typeName).arg(Where(d)));
			info.mid = At(mid, floorZ + 1.0);
		}
		else
		{
			double reach = HullOpeningReach(m_Rooms[roomA].type);
			AuScFaceList box, through, beyond;
			AddWallBox(box, mid, u, n, -into, DoorwayReach(reach), half, z0, z1);
			AddRoomVoid(box, roomA, 0, QString("void of the %1 %2").arg(typeName).arg(Where(d)));
			double from = HullVoidFrom(reach);
			AddWallBox(through, mid, u, n, from, MAX(from + 0.3, reach + 0.3), half, z0, z1);
			AddHullVoid(through, 0, QString("hull void in the %1 %2").arg(typeName).arg(Where(d)));
			AddWallBox(beyond, mid, u, n, MAX(from, reach + 0.1), reach + HullMargin + HullPast(n), half, z0, z1);
			outside = reach + HullMargin + HullPast(n) - 0.5;
			AddHullVoid(beyond, 0, QString("hull void outside the %1 %2").arg(typeName).arg(Where(d)));
			HullWay hw = { d.deck, mid, u, n, half, reach + HullMargin + HullPast(n), 0,
					QString("%1 %2").arg(typeName).arg(Where(d)) };
			m_HullWays.append(hw);
			if(HullVoidDrop(d.deck) > 0)
			{
				AuScFaceList pit;
				AddGroundPit(pit, d.deck, mid, u, n, from, reach + HullMargin + HullPast(n), half, z0 - HullVoidDrop(d.deck),
						z0 + 0.1);
				if(!pit.isEmpty())
					AddHullVoid(pit, 0, QString("hull void in the ground outside the %1 %2").arg(typeName).arg(Where(d)));
			}
			info.mid = At(mid + n * (reach / 2), floorZ + 1.0);
		}
		double inside = PathReach(roomA, mid, n * -1.0);
		if(!hull)
			outside = PathReach(roomB, mid, n);
		P2 planA, planB;
		bool slant = false;
		CrossingEnds(mid, n, inside, outside, planA, planB, slant);
		AuPoint endA = At(planA, floorZ + PathHeight), endB = At(planB, floorZ + PathHeight);
		info.sideA = At(planA, floorZ + 1.0);
		info.sideB = At(planB, floorZ + 1.0);
		bool overlook = !hull && ((m_Rooms[roomA].openBelow && m_Rooms[roomA].type != ROOMTYPE_GravityWell)
				|| (m_Rooms[roomB].openBelow && m_Rooms[roomB].type != ROOMTYPE_GravityWell));
		if(overlook)
			Note(QObject::tr("The %1 %2 opens onto %3, which has no floor on this deck. No way through made.").arg(typeName)
					.arg(Where(d)).arg(m_Rooms[m_Rooms[roomA].openBelow ? roomA : roomB].name));
		else
		{
			if(slant)
			{
				AddWalkPath(endA, At(mid, floorZ + PathHeight), 0);
				AddWalkPath(At(mid, floorZ + PathHeight), endB, 0);
			}
			else
				AddWalkPath(endA, endB, 0);
			DoorSide sa = { roomA, endA, planA };
			m_DoorSides.append(sa);
			if(!hull)
			{
				DoorSide sb = { roomB, endB, planB };
				m_DoorSides.append(sb);
			}
		}
		Span span = { d.deck, mid, u, (ahead + back) / 2 };
		m_OpenSpans.append(span);
		m_Info.doors.append(info);
		made++;
	}
	if(made)
		Log(Counted(made, QObject::tr("1 opening without a door, always open."), QObject::tr("%1 openings without a door, always open.")));
}

static qint64 LatticeKey(int i, int j)
{
	return ((qint64)i << 32) ^ (qint64)(quint32)j;
}

static int LatticeI(qint64 key)
{
	return (int)(key >> 32);
}

static int LatticeJ(qint64 key)
{
	return (int)(qint32)(quint32)(key & 0xffffffff);
}

static bool SegmentInside(const Polygon& poly, const P2& a, const P2& b)
{
	int steps = MAX((int)ceil((b - a).Length() / 0.5), 2);
	for(int k = 0; k <= steps; k++)
		if(!Contains(poly, a + (b - a) * ((double)k / steps)))
			return false;
	return true;
}

bool Converter::ClearToWalk(int deck, const P2& a, const P2& b) const
{
	int steps = MAX((int)((b - a).Length() / 0.4), 1);
	for(int f = 0; f < m_KeepClear.size(); f++)
	{
		if(m_KeepClear[f].deck != deck)
			continue;
		for(int s = 0; s <= steps; s++)
			if(Contains(m_KeepClear[f].inner, a + (b - a) * ((double)s / steps)))
				return false;
	}
	return true;
}

void Converter::BuildRoomLattice(int room, bool fine, RoomLattice& lattice) const
{
	lattice.nodes.clear();
	const RoomData& rd = m_Rooms[room];
	if(rd.inner.size() < 3 || rd.poly.isEmpty())
		return;
	double cell = fine ? GridUnit : 2 * GridUnit;
	double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30;
	for(int k = 0; k < rd.inner.size(); k++)
	{
		x0 = MIN(x0, rd.inner[k].x); x1 = MAX(rd.inner[k].x, x1);
		y0 = MIN(y0, rd.inner[k].y); y1 = MAX(rd.inner[k].y, y1);
	}
	for(int ox = 0; ox < 2; ox++)
		for(int oy = 0; oy < 2; oy++)
		{
			const P2 origin(rd.poly[0].x + (1 + ox) * cell / 2, rd.poly[0].y + (1 + oy) * cell / 2);
			QHash<qint64, P2> nodes;
			int i0 = (int)floor((x0 - origin.x) / cell), i1 = (int)ceil((x1 - origin.x) / cell);
			int j0 = (int)floor((y0 - origin.y) / cell), j1 = (int)ceil((y1 - origin.y) / cell);
			for(int i = i0; i <= i1; i++)
				for(int j = j0; j <= j1; j++)
				{
					const P2 p(origin.x + i * cell, origin.y + j * cell);
					if(Contains(rd.inner, p) && ClearToWalk(rd.deck, p, p))
						nodes.insert(LatticeKey(i, j), p);
				}
			if(nodes.size() > lattice.nodes.size())
			{
				lattice.origin = origin;
				lattice.nodes = nodes;
			}
		}
}

bool Converter::LatticeHub(const RoomLattice& lattice, const P2& toward, qint64& hub) const
{
	double best = -1;
	for(QHash<qint64, P2>::const_iterator ni = lattice.nodes.cbegin(); ni != lattice.nodes.cend(); ni++)
	{
		double d = (*ni - toward).Length();
		if(best < 0 || d < best)
		{
			best = d;
			hub = ni.key();
		}
	}
	return best >= 0;
}

static qint64 LinkedNode(const Converter& c, Converter::RoomLattice& lattice, const RoomData& rd, const int dirs[4][2], qint64 a,
		int d)
{
	qint64 b = LatticeKey(LatticeI(a) + dirs[d][0], LatticeJ(a) + dirs[d][1]);
	QHash<qint64, P2>::const_iterator bi = lattice.nodes.find(b);
	if(bi == lattice.nodes.cend() || !SegmentInside(rd.inner, lattice.nodes[a], *bi)
			|| !c.ClearToWalk(rd.deck, lattice.nodes[a], *bi))
		return -1;
	return b;
}

static AuPoint LatticePoint(const Converter& c, QHash<qint64, AuPoint>& placed, Converter::RoomLattice& lattice, double z,
		qint64 key)
{
	return placed.contains(key) ? placed[key] : c.At(lattice.nodes[key], z);
}

void Converter::RoomPaths(int room, double z, const QVector<PathEnd>& ends, const P2* hubAt, bool fine)
{
	const RoomData& rd = m_Rooms[room];
	RoomLattice lattice;
	BuildRoomLattice(room, fine, lattice);
	qint64 hub = 0;
	if(!LatticeHub(lattice, hubAt ? *hubAt : rd.center, hub))
	{
		if(!fine)
		{
			RoomPaths(room, z, ends, hubAt, true);
			return;
		}
		for(int e = 0; e < ends.size(); e++)
			AddWalkPath(At(rd.center, z), ends[e].at, 0);
		return;
	}

	const int dirs[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
	QHash<qint64, qint64> parent;
	QList<qint64> queue;
	parent.insert(hub, hub);
	queue.append(hub);
	while(!queue.isEmpty())
	{
		qint64 a = queue.takeFirst();
		for(int d = 0; d < 4; d++)
		{
			qint64 b = LinkedNode(*this, lattice, rd, dirs, a, d);
			if(b != -1 && !parent.contains(b))
			{
				parent.insert(b, a);
				queue.append(b);
			}
		}
	}

	QHash<qint64, AuPoint> placed;
	QSet<qint64> keyNodes;
	keyNodes.insert(hub);
	QSet<QPair<qint64, qint64> > used;
	QVector<QPair<AuPoint, AuPoint> > stubs;
	for(int e = 0; e < ends.size(); e++)
	{
		const P2& t = ends[e].plan;
		qint64 bestNode = -1;
		P2 bestCorner;
		bool bestHasCorner = false;
		double bestCost = -1;
		for(QHash<qint64, qint64>::const_iterator pi = parent.cbegin(); pi != parent.cend(); pi++)
		{
			const P2& n = lattice.nodes[pi.key()];
			double cost = -1;
			P2 corner;
			bool hasCorner = false;
			if((fabs(t.x - n.x) < 0.05 || fabs(t.y - n.y) < 0.05) && SegmentInside(rd.inner, t, n) && ClearToWalk(rd.deck, t, n))
				cost = (n - t).Length();
			else
			{
				const P2 c1(n.x, t.y), c2(t.x, n.y);
				if(SegmentInside(rd.inner, t, c1) && SegmentInside(rd.inner, c1, n) && ClearToWalk(rd.deck, t, c1)
						&& ClearToWalk(rd.deck, c1, n))
				{
					cost = fabs(n.x - t.x) + fabs(n.y - t.y) + 0.01;
					corner = c1;
					hasCorner = true;
				}
				else if(SegmentInside(rd.inner, t, c2) && SegmentInside(rd.inner, c2, n) && ClearToWalk(rd.deck, t, c2)
						&& ClearToWalk(rd.deck, c2, n))
				{
					cost = fabs(n.x - t.x) + fabs(n.y - t.y) + 0.01;
					corner = c2;
					hasCorner = true;
				}
			}
			if(cost >= 0 && (bestCost < 0 || cost < bestCost))
			{
				bestCost = cost;
				bestNode = pi.key();
				bestCorner = corner;
				bestHasCorner = hasCorner;
			}
		}
		if(bestNode == -1 && !fine)
		{
			RoomPaths(room, z, ends, hubAt, true);
			return;
		}
		if(bestNode == -1)
		{
			double best = -1;
			for(QHash<qint64, qint64>::const_iterator pi = parent.cbegin(); pi != parent.cend(); pi++)
			{
				double d = (lattice.nodes[pi.key()] - t).Length();
				bool clear = SegmentInside(rd.inner, t, lattice.nodes[pi.key()]);
				double cost = clear ? d : d + 1000;
				if(best < 0 || cost < best)
				{
					best = cost;
					bestNode = pi.key();
				}
			}
			bestHasCorner = false;
		}
		if(bestNode == -1)
			continue;

		keyNodes.insert(bestNode);
		const P2& n = lattice.nodes[bestNode];
		if(!bestHasCorner && (n - t).Length() < 0.05)
			placed.insert(bestNode, ends[e].at);
		else if(bestHasCorner)
		{
			stubs.append(qMakePair(ends[e].at, At(bestCorner, z)));
			stubs.append(qMakePair(At(bestCorner, z), At(n, z)));
		}
		else
			stubs.append(qMakePair(ends[e].at, At(n, z)));

		for(qint64 a = bestNode; a != hub; )
		{
			qint64 b = parent[a];
			used.insert(qMakePair(MIN(a, b), MAX(b, a)));
			a = b;
		}
	}

	for(int s = 0; s < stubs.size(); s++)
		AddWalkPath(stubs[s].first, stubs[s].second, 0);

	QHash<qint64, QList<int> > links;
	for(QSet<QPair<qint64, qint64> >::const_iterator ui = used.cbegin(); ui != used.cend(); ui++)
		for(int d = 0; d < 4; d++)
		{
			if(LatticeKey(LatticeI(ui->first) + dirs[d][0], LatticeJ(ui->first) + dirs[d][1]) == ui->second)
				links[ui->first].append(d);
			if(LatticeKey(LatticeI(ui->second) + dirs[d][0], LatticeJ(ui->second) + dirs[d][1]) == ui->first)
				links[ui->second].append(d);
		}
	for(QHash<qint64, QList<int> >::const_iterator li = links.cbegin(); li != links.cend(); li++)
		if(li->size() != 2 || (*li)[0] / 2 != (*li)[1] / 2)
			keyNodes.insert(li.key());

	QSet<QPair<qint64, qint64> > walked;
	for(QSet<qint64>::const_iterator ki = keyNodes.cbegin(); ki != keyNodes.cend(); ki++)
	{
		const QList<int> outs = links.value(*ki);
		for(int o = 0; o < outs.size(); o++)
		{
			int d = outs[o];
			qint64 a = *ki;
			qint64 b = LatticeKey(LatticeI(a) + dirs[d][0], LatticeJ(a) + dirs[d][1]);
			if(walked.contains(qMakePair(MIN(a, b), MAX(b, a))))
				continue;
			walked.insert(qMakePair(MIN(a, b), MAX(b, a)));
			while(!keyNodes.contains(b))
			{
				a = b;
				b = LatticeKey(LatticeI(a) + dirs[d][0], LatticeJ(a) + dirs[d][1]);
				walked.insert(qMakePair(MIN(a, b), MAX(b, a)));
			}
			AddWalkPath(LatticePoint(*this, placed, lattice, z, *ki), LatticePoint(*this, placed, lattice, z, b),
					0);
		}
	}
}

void Converter::BuildPaths()
{
	QMap<int, QVector<PathEnd> > ends;
	QMap<int, P2> hubs;
	for(int r = 0; r < m_Rooms.size(); r++)
	{
		const RoomData& rd = m_Rooms[r];
		if(rd.type != ROOMTYPE_GravityWell || !rd.openBelow || !Walkable(r))
			continue;
		RoomLattice lattice;
		BuildRoomLattice(r, false, lattice);
		if(lattice.nodes.isEmpty())
			BuildRoomLattice(r, true, lattice);
		qint64 hub = 0;
		if(!LatticeHub(lattice, rd.center, hub))
			continue;
		const P2 c = lattice.nodes[hub];
		AuScPathLadder ladder;
		ladder.MakePath(At(c, rd.floorZ - DeckHeight + PathHeight), At(c, rd.floorZ + PathHeight));
		ladder.SetFacing(AuPoint(0, 1, 0));
		if(!Add(ladder, QString("path up the %1 (deck %2)").arg(rd.name).arg(rd.deck)))
			continue;
		hubs.insert(r, c);
		ends[r];
		int under = RoomAt(rd.deck - 1, c);
		if(Walkable(under))
		{
			PathEnd e = { c, At(c, rd.floorZ - DeckHeight + PathHeight) };
			ends[under].append(e);
		}
		else
			Note(QObject::tr("The %1 (deck %2) has no room below its center.").arg(rd.name).arg(rd.deck));
	}
	for(int i = 0; i < m_DoorSides.size(); i++)
	{
		const DoorSide& s = m_DoorSides[i];
		if(!Walkable(s.room) || !Contains(m_Rooms[s.room].inner, s.plan))
			continue;
		const RoomData& rd = m_Rooms[s.room];
		if(rd.openBelow && rd.type != ROOMTYPE_GravityWell)
			continue;
		PathEnd e = { s.plan, s.at };
		ends[s.room].append(e);
	}
	for(QMap<int, QVector<PathEnd> >::const_iterator ei = ends.cbegin(); ei != ends.cend(); ei++)
	{
		const RoomData& rd = m_Rooms[ei.key()];
		QMap<int, P2>::const_iterator hi = hubs.find(ei.key());
		RoomPaths(ei.key(), rd.floorZ + PathHeight, *ei, hi != hubs.cend() ? &*hi : 0, false);
	}
}

void Converter::ClearHullWays()
{
	if(m_HullWays.isEmpty())
		return;
	std::unique_ptr<AuDesign> preview(m_Design.Clone());
	preview->FinalizePreview();
	const AuScParts& parts = preview->Parts();
	double Step = 0.5, Clear = 3.0, Longest = 500.0;
	for(int i = 0; i < m_HullWays.size(); i++)
	{
		const HullWay& w = m_HullWays[i];
		double floorZ = w.deck * DeckHeight;
		double z0 = floorZ + VoidFloor - DoorwayDip, z1 = MIN(floorZ + DoorwayHeight, floorZ + DeckHeight - KeelDepth - 0.5);
		double d = w.from, open = -1;
		for(; d < Longest; d += Step)
		{
			bool solid = false;
			for(int a = -1; a <= 1 && !solid; a++)
				for(int h = 0; h < 3 && !solid; h++)
				{
					const P2 p = w.mid + w.n * d + w.u * (a * (w.half - 0.1));
					double z = h == 0 ? z0 + 0.3 : (h == 1 ? (z0 + z1) / 2 : z1 - 0.3);
					solid = parts.IsInsideObstructionModel(At(p, z));
				}
			if(solid)
				open = -1;
			else if(open < 0)
				open = d;
			if(open >= 0 && d - open >= Clear)
				break;
		}
		if(open < 0 || d >= Longest)
		{
			Note(QObject::tr("The %1 cannot be reached from outside. It is more than %2 ft under the hull.").arg(w.what)
					.arg(Longest, 0, 'f', 0));
			continue;
		}
		if(open <= w.from)
			continue;
		double to = open + Clear;
		int crossed = -1;
		for(double s = w.from; s <= to && crossed < 0; s += Step)
			for(int a = -1; a <= 1 && crossed < 0; a++)
				crossed = RoomAt(w.deck, w.mid + w.n * s + w.u * (a * (w.half - 0.1)), 0.0);
		if(crossed >= 0)
		{
			Note(QObject::tr("The %1 leads out toward %2. The wall of that room blocks its exit.").arg(w.what)
					.arg(m_Rooms[crossed].name));
			continue;
		}
		AuScFaceList beyond;
		AddWallBox(beyond, w.mid, w.u, w.n, w.from - 0.5, to, w.half, z0, z1);
		AddHullVoid(beyond, w.part, QString("hull void out to open air from the %1").arg(w.what));
	}
}

}
