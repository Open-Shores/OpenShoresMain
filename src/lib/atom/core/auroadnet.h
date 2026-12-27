// Copyright (c) 2026 OpenShores

#ifndef AuRoadNet_H
#define AuRoadNet_H

#include <QColor>
#include <QVector>
#include "aupoint.h"
#include "auglobell.h"

class AuScTriRenderList;

class AuRoadNetWorld
{
public:
	virtual ~AuRoadNetWorld() {}
	virtual AuPoint LocOfLL(const AuGlobeLLF& ll, double msl) const = 0;
	virtual AuPoint LocOfLL(const AuGlobeLL& ll, double msl) const = 0;
	virtual bool LLOfLoc(AuGlobeLLF& ll, const AuPoint& loc) const = 0;
	virtual AuPoint GravityDir(const AuPoint& loc) const = 0;
	virtual void ElevateLocMSL(AuPoint& loc, double msl) const = 0;
	virtual double NaturalMSL(const AuGlobeLLF& ll) const = 0;
};

class AuRoadNet
{
public:
	struct Frame
	{
		AuPoint							o;
		AuPoint							e1;
		AuPoint							e2;
		AuPoint							up;
		double							msl;

		Frame() : msl(0) {}
	};

	struct MeshTri
	{
		AuPoint							p[3];
		AuPoint							n[3];
		float							u[3];
		float							v[3];
		quint8							tex;
		QColor							paint;

		MeshTri() : tex(0) {}
	};

	struct Component
	{
		Frame							frame;
		AuGlobeLLF						ll;
		QVector<MeshTri>				tris;
	};

	struct SurfTri
	{
		double							x[3];
		double							y[3];
		float							h[3];
	};

	struct Piece
	{
		Frame							frame;
		AuPoint							center;
		AuPoint							center0;
		double							radius;
		quint8							mat;
		quint8							structure;
		QVector<SurfTri>				tris;
		double							gridX;
		double							gridY;
		double							gridCell;
		int								gridN;
		QVector<int>					gridStart;
		QVector<int>					gridTris;

		Piece() : radius(0), mat(0), structure(0), gridX(0), gridY(0), gridCell(0), gridN(0) {}
	};

	struct Tube
	{
		AuPoint							o0;
		AuPoint							dir;
		AuPoint							lat;
		double							len;
		double							half;
		double							slab0;
		double							slab1;
		double							in0;
		double							in1;
		bool							portal0;
		bool							portal1;

		Tube() : len(0), half(0), slab0(0), slab1(0), in0(0), in1(0), portal0(false), portal1(false) {}
	};

	struct Node
	{
		AuGlobeLLF						ll;
		double							msl;
		AuPoint							loc0;
		double							w;
		int								kind;
		int								junction;
		double							reach;

		Node() : msl(0), w(0), kind(0), junction(-1), reach(0) {}
	};

	struct Edge
	{
		int								a;
		int								b;
		double							w;
		quint8							mat;
		quint8							structure;
		bool							internal;

		Edge() : a(0), b(0), w(0), mat(0), structure(0), internal(false) {}
	};

	struct RoadIn
	{
		AuGlobeLLF						a;
		AuGlobeLLF						b;
		double							ha;
		double							hb;
		double							w;
		quint8							mat;
		quint8							structure;

		RoadIn() : ha(0), hb(0), w(0), mat(0), structure(0) {}
	};

	enum { KindDead = 0, KindMitre = 1, KindJunction = 2, KindArc = 3 };
	enum { MaxComponentTris = 500000, MaxPieceTris = 500000, MaxJunctionGrid = 16, GridSide = 64,
			GridMinTris = 48 };

	enum { AsphaltType = 20, ConcreteType = 21, AsphaltBridgeType = 22, ConcreteBridgeType = 23, AsphaltTunnelType = 24,
			ConcreteTunnelType = 25 };
	enum { StructGround = 0, StructBridge = 1, StructTunnel = 2 };

	static const double					VergeFeet;
	static const double					VisualLiftFeet;
	static const double					BridgeGapFeet;
	static const double					TunnelCoverFeet;
	static const double					HeadroomFeet;
	static const double					JoinHeightFeet;
	static const double					GroundSinkFeet;

public:
	AuRoadNet();

	static bool IsNetType(quint8 type)
	{
		return type >= AsphaltType && type <= ConcreteTunnelType;
	}

	static quint8 MatOf(quint8 type)
	{
		return (quint8)((type - AsphaltType) % 2);
	}

	static quint8 StructOf(quint8 type)
	{
		return (quint8)((type - AsphaltType) / 2);
	}

	static quint8 TypeOf(quint8 mat, quint8 structure)
	{
		return (quint8)(AsphaltType + structure * 2 + mat);
	}

	static bool SnapEnd(const AuRoadNetWorld& world, const QVector<RoadIn>& roads, AuGlobeLLF& ll, double& msl, double width,
			quint8 structure = 0);

	void Build(const AuRoadNetWorld& world, const QVector<RoadIn>& roads, quint64 signature);

	bool SurfaceAt(const AuRoadNetWorld& world, const AuGlobeLL& ll, float& alt, quint8& mat, bool& onSurface,
			quint8* structure = 0, double below = 1e30) const;

	bool TerrainClamp(const AuRoadNetWorld& world, const AuGlobeLL& ll, double& lo, double& hi) const;

	bool TubeFloorAt(const AuRoadNetWorld& world, const AuGlobeLL& ll, double& floor) const;

	bool HidesTerrainTri(const AuRoadNetWorld& world, const AuGlobeLL& ll0, const AuGlobeLL& ll1, const AuGlobeLL& ll2,
			double alt0, double alt1, double alt2) const;

	const QVector<Tube>& Tubes() const
	{
		return m_Tubes;
	}

	const QVector<Component>& Components() const
	{
		return m_Components;
	}

	const QVector<Node>& Nodes() const
	{
		return m_Nodes;
	}

	const QVector<Edge>& Edges() const
	{
		return m_Edges;
	}

	quint64 SignatureValue() const
	{
		return m_Signature;
	}

	void SetVisual(bool on)
	{
		m_Visual = on;
	}

	void RenderList(int component, AuScTriRenderList& tris) const;

	void SurfaceLL(const AuRoadNetWorld& world, QVector<AuGlobeLLF>& lls, QVector<float>& alts) const;

	double EndReach(const AuRoadNetWorld& world, const AuGlobeLLF& end, double width) const;

private:
	int NodeFor(const AuRoadNetWorld& world, const AuGlobeLLF& ll, double msl, double width);
	void AddMesh(const AuRoadNetWorld& world, int ci, const AuPoint& A, const AuPoint& B, const AuPoint& C, quint8 tex,
			const QColor& paint, const AuPoint& facing, double extraLift, const AuPoint* uDir = 0);
	static void BuildGrid(Piece& piece);
	int NewPiece(const AuRoadNetWorld& world, const AuPoint& centerPlane, double msl, quint8 mat, quint8 structure);
	void AddTop(const AuRoadNetWorld& world, int pi, int ci, const AuPoint& A, double hA, const AuPoint& B, double hB,
			const AuPoint& C, double hC, quint8 tex, const QColor& paint);
	void AddWall(const AuRoadNetWorld& world, int ci, const AuPoint& A, double hA, const AuPoint& B, double hB,
			const AuPoint& outward, quint8 tex);
	void AddQuad(const AuRoadNetWorld& world, int ci, const AuPoint& A, double hA, const AuPoint& B, double hB, const AuPoint& C,
			double hC, const AuPoint& D, double hD, const AuPoint& facing, const AuPoint* uDir);
	void AddSideWall(const AuRoadNetWorld& world, int ci, const AuPoint& A, const AuPoint& B, double hA0, double hA1,
			double hB0, double hB1, const AuPoint& out);

	quint64								m_Signature;
	QVector<Node>						m_Nodes;
	QVector<Edge>						m_Edges;
	QVector<Piece>						m_Pieces;
	QVector<Component>					m_Components;
	QVector<Tube>						m_Tubes;
	bool								m_Visual;
};

#endif
