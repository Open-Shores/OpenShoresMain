// Copyright (c) 2026 OpenShores

#ifndef AUVOLCLOUDS_H
#define AUVOLCLOUDS_H

#include "auglsl.h"
#include "aumatrix4x4.h"
#include "aupoint.h"
#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QString>

class AuGLEffects;

enum
{
	VOL_BODIES = 32
};

struct AuVolCloudWorld
{
	GLuint								texLogWx;
	GLuint								texWind;
	float								offSP;
	float								offVP;
	float								cells[2];
	float								layerRadius;
	float								surfRadius;
	float								liftFeet;
	float								profA[4];
	float								profB[4];
	float								dustColor[3];
	float								cloudColor[3];
	float								cloudScale;
	float								logRh;
	float								windLo;
	float								windHi;
	int									stormCount;
	float								stormC[32];
	float								stormP[32];
	int									flashCount;
	float								flash[32];
	AuPoint								sunPos;
	float								sunColor[3];
	float								sunAtten;
	float								sunRadius;
	float								airBeta[3];
	float								airTint[3];
	float								airGlow;
	float								airGain;
	float								airPeak;
	float								airMie;
	float								airH;
	float								airTop;
	float								airStrength;
	int									lightCount;
	float								lightPos[12];
	float								lightCol[12];
	float								lightAir[4];
	float								ambientDay;
	float								ambientDark;
	float								ambientSun[3];
	float								airLift;
	bool								ring;
	float								ringR;
	float								ringAngle;
	float								ringBandY;
	float								ringNoiseLen;
	float								ringLayerAlt;
	float								ringLift;
	float								ringPanelAngle;
	float								ringPanelCount;
	float								ringPanelX[3];
	float								ringPanelY[3];
	float								eyeAlt;

	quint32								ringId;
	float								ringInner;
	float								ringOuter;
	float								ringSeed;

	AuVolCloudWorld();
};

class AuGLSLVolCloud : public AuGLSLProgram
{
private:
	QString								m_VertexName;
	QString								m_FragmentName;
	QHash<QByteArray, GLint>			m_Locations;
	bool								m_Linked;

public:
	AuGLSLVolCloud(const QString& vertexName, const QString& fragmentName);

	virtual void Build(AuOpenGLFunctions& GLf, const AuGLSLProgramOpt& opt);

	virtual QString Name() const
	{
		return m_FragmentName;
	}

	inline bool Linked() const
	{
		return m_Linked;
	}

	GLint Location(const char* name);
	void Use();
	void Set1i(const char* name, int v);
	void Set1f(const char* name, float v);
	void Set2f(const char* name, float a, float b);
	void Set3f(const char* name, float a, float b, float c);
	void Set3p(const char* name, const AuPoint& p);
	void Set4f(const char* name, float a, float b, float c, float d);
	void SetMatrix(const char* name, const AuMatrix4x4& m);
};

struct AuVolSea
{
	GLuint								texSea;
	GLuint								texBump;
	GLuint								texWx;
	float								tint[4];
	float								texOff[2];
	float								fog[4];
	float								air[3];
	float								ambient;
	float								skyLevel;
	float								offWx[2];
	float								minWx[2];
	float								maxWx[2];
	float								cloudRadius;
	float								windE;
	float								windN;
	float								storm;
	float								seaRadius;
	float								ringR;
	float								gravity;
	float								rain;
	bool								thick;
	bool								lava;
	const AuSeaPatches*					patches;

	AuVolSea() : patches(0)
	{
	}
};

struct AuVolNebFog
{
	float								color[3];
	float								density;
	float								seed;
	float								reach;
	float								fade;
};

struct AuVolWormhole
{
	int									shape;
	float								glow;
	float								swirl;
	float								arms;
	float								twist;
	float								arcs;
	float								spin;
	float								inflow;
	float								hot[3];
	float								arc[3];
	float								spark[3];
	float								scale[3];
};

struct AuVolRing
{
	quint32								id;
	bool								beltOnly;
	GLuint								rockTex;
	float								inner;
	float								outer;
	float								thickness;
	float								planetRadius;
	float								seed;
	int									kind;
	int									event;
	float								air[3];
	float								ambient;
	float								airDensity;

	AuVolRing()
	{
		airDensity = 0;
	}
};

struct AuExpAtmWorld;

struct AuExpSurf
{
	quint32								key;
	int									size;
	float								domain[4];
	quint32								seed;
	int									style;
	float								gain;
	float								sea[3];
	bool								water;
	float								reliefK;
	bool								airless;
	bool								frigid;
	float								seedC;
};

struct AuVolAtm
{
	float								seaRadius;
	float								atmRadius;
	float								density;
	float								air[3];
	float								groundFog;

	AuVolAtm() : groundFog(0)
	{
	}
};

struct AuVolRingAtm
{
	float								orbitRadius;
	float								thickness;
	float								halfWidth;
	float								density;
	float								panelCount;
	float								panelAngle;
	float								air[3];
};

struct AuVolGiant
{
	int									family;
	float								seaRadius;
	float								topHeight;
	quint32								ringId;
	float								ringInner;
	float								ringOuter;
	float								ringSeed;
	GLuint								tex;
	float								tile[2];
	bool								flip;
	float								seed;
	float								air[3];
	float								ambient;
	int									meshLon;
	int									meshLat;
	bool								expBody;
	quint32								key;
	const AuExpAtmWorld*				expAir;
};

struct AuVolWx
{
	enum
	{
		FunnelMax = 6,
		PlumeMax = 4,
	};
	float								groundDensity;
	float								groundColor[3];
	float								groundTop;
	float								groundEyeH;
	float								groundReach;
	float								groundWind[3];
	float								groundGlow[3];
	float								groundGrain;
	float								groundForward;
	float								shaftAmount;
	int									funnelCount;
	float								funnelA[FunnelMax*4];
	float								funnelU[FunnelMax*4];
	float								funnelB[FunnelMax*4];
	float								funnelC[FunnelMax*4];
	int									plumeCount;
	float								plumeA[PlumeMax*4];
	float								plumeU[PlumeMax*4];
	float								plumeW[PlumeMax*4];
	float								plumeC[PlumeMax*4];

	AuVolWx()
	{
		groundDensity = 0;
		groundColor[0] = groundColor[1] = groundColor[2] = 1;
		groundTop = 300;
		groundEyeH = 0;
		groundReach = 0;
		groundWind[0] = groundWind[1] = groundWind[2] = 0;
		groundGlow[0] = groundGlow[1] = groundGlow[2] = 0;
		groundGrain = 1;
		groundForward = .5f;
		shaftAmount = 0;
		funnelCount = 0;
		plumeCount = 0;
	}

	inline bool Empty() const
	{
		return groundDensity <= 0 && shaftAmount <= 0 && funnelCount == 0 && plumeCount == 0;
	}
};

class AUGL_DLL AuVolClouds
{
private:
	static int							s_WaterMode;
	static int							s_GiantMode;
	static int							s_AtmMode;
	static int							s_BeltMode;
	static int							s_NebulaMode;
	static int							s_NebulaQuality;
	static int							s_WormholeMode;
	static int							s_WormholeQuality;
	static bool							s_Classic;
	static bool							s_WormholeViewerInside;
	static float						s_LandPeak;
	AuGLSLVolCloud*						m_Sea;
	AuGLSLVolCloud*						m_Glare;
	AuGLSLVolCloud*						m_Lava;
	AuGLSLVolCloud*						m_Giant;
	AuGLSLVolCloud*						m_GiantHalo;
	AuGLSLVolCloud*						m_NebFog;
	bool								m_NebFogTried;
	AuGLSLVolCloud*						m_WormVol;
	AuGLSLVolCloud*						m_WormLens;
	AuGLSLVolCloud*						m_WormSpark;
	bool								m_WormTried;
	AuGLSLVolCloud*						m_GiantSky;
	AuGLSLVolCloud*						m_GiantSkyUp;
	AuGLSLVolCloud*						m_Atm;
	AuGLSLVolCloud*						m_RingAtm;
	AuGLSLVolCloud*						m_FarFade;
	AuGLSLVolCloud*						m_Ring;
	AuGLSLVolCloud*						m_Rock;
	AuGLSLVolCloud*						m_Dust;
	GLuint								m_RockVAO;
	GLuint								m_RockVBO;
	GLuint								m_RockIds;
	bool								m_RockDivisor;
	int									m_RockFirst[4];
	int									m_RockCount[4];
	QHash<quint32, GLuint>				m_RingProfiles;
	AuPoint								m_WaveWind;
	AuPoint								m_WaveOrigin;
	AuPoint								m_SeaFlow;
	float								m_WindLevel;
	qint64								m_SeaClock;
	AuGLEffects&						m_RE;
	AuGLSLVolCloud*						m_March;
	AuGLSLVolCloud*						m_Blur;
	AuGLSLVolCloud*						m_Up;
	AuGLSLVolCloud*						m_Haze;
	AuGLSLVolCloud*						m_Globe;
	AuGLSLVolCloud*						m_Shadow;
	AuGLSLVolCloud*						m_Scatter;
	AuGLSLVolCloud*						m_RingMarch;
	AuGLSLVolCloud*						m_RingShadow;
	AuGLSLVolCloud*						m_RingScatter;
	AuGLSLVolCloud*						m_AO;
	AuGLSLVolCloud*						m_AOBlur;
	GLuint								m_AOFBO[2];
	GLuint								m_TexAO[2];
	int									m_AOW;
	int									m_AOH;
	GLuint								m_CopyFBO;
	GLuint								m_TexCopy;
	int									m_CopyW;
	int									m_CopyH;
	bool								m_ScatterFailed;
	int									m_BodyCount;
	AuPoint								m_BodyEye[VOL_BODIES];
	double								m_BodyRadius[VOL_BODIES];
	quint32								m_BodyId[VOL_BODIES];
	GLuint								m_TexNoise;
	GLuint								m_TexBlue;
	GLuint								m_EmptyVAO;
	GLuint								m_DepthFBO;
	GLuint								m_TexDepth;
	GLuint								m_MarchFBO;
	GLuint								m_BlurFBO;
	GLuint								m_TexColor;
	GLuint								m_TexDist;
	GLuint								m_TexBlur;
	int									m_DepthW;
	int									m_DepthH;
	GLenum								m_DepthFormat;
	int									m_LowW;
	int									m_LowH;
	int									m_ViewX;
	int									m_ViewY;
	int									m_ViewW;
	int									m_ViewH;
	bool								m_Failed;
	bool								m_Built;
	AuPoint								m_Eye;
	AuPoint								m_CamF;
	AuPoint								m_CamR;
	AuPoint								m_CamU;
	float								m_TanHalf[2];
	float								m_DepthP[2];

	AuGLSLVolCloud*						m_Temporal;
	GLuint								m_BlurHFBO;
	GLuint								m_TexBlurH;
	GLuint								m_QuarterFBO;
	GLuint								m_TexQColor;
	GLuint								m_TexQDist;
	GLuint								m_HistFBO[2];
	GLuint								m_TexHist[2];
	GLuint								m_TexHistDist[2];
	int									m_HistW;
	int									m_HistH;
	bool								m_HistOk;
	int									m_HistIdx;
	bool								m_HistValid;
	qint64								m_HistMs;
	quint32								m_VolFrame;
	AuPoint								m_HistEye;
	AuPoint								m_HistF;
	AuPoint								m_HistR;
	AuPoint								m_HistU;
	float								m_HistTan[2];
	float								m_HistLayer;
	float								m_HistSurf;
	quint32								m_CaptureSerial;
	bool								m_CaptureFull;
	bool								m_HoldDepth;
	bool								m_ReuseWindow;
	bool								m_ReuseValid;
	int									m_ReuseFBO;
	int									m_ReuseView[4];
	AuGLSLVolCloud*						m_AirLut;
	AuGLSLVolCloud*						m_ScatterLut;
	GLuint								m_LutFBO;
	GLuint								m_TexLut;
	GLuint								m_TexLutCarry;
	int									m_LutDim[3];
	bool								m_LutOk;
	bool								m_LutFailed;
	AuPoint								m_LutUp;
	AuPoint								m_LutE;
	AuPoint								m_LutN;
	float								m_LutHorizon;
	AuGLSLVolCloud*						m_RingAirLut;
	AuGLSLVolCloud*						m_RingScatterLut;
	bool								m_RingLutOk;
	static AuPoint						s_LightEye;
	static bool							s_LightEyeOn;
	AuPoint								m_LightAt;
	bool								m_Overhead;

	AuPoint LightEyeHere() const;
	bool BuildAirLut(const AuVolCloudWorld& w);
	void SetLut(AuGLSLVolCloud& p);

	bool CreateHistTargets(int width, int height);
	int AtmosphereRect(double radius, const GLint* viewport, int* rect) const;
	void CreateBlueNoise();
	void CreateCloudNoise();
	void CreateLowTargets(int width, int height);
	void SetCommon(AuGLSLVolCloud& p, const AuVolCloudWorld& w);
	void SetCamera(AuGLSLVolCloud& p);
	void SetAir(AuGLSLVolCloud& p, const AuVolCloudWorld& w);
	void SetRing(AuGLSLVolCloud& p, const AuVolCloudWorld& w);
	void Composite(int lowW, int lowH, float fade, GLint framebuffer, GLuint color, GLuint dist);
	void BindTexture(AuGLSLVolCloud& p, const char* name, int unit, GLenum target, GLuint tex);
	bool CopyScene(GLint framebuffer, const int* rect=0);
	void DrawGlare(const AuVolCloudWorld& w);
	void CreateRock();
	void SetRingShadow(AuGLSLVolCloud& p, const AuVolCloudWorld& w);
	int ExpShellStep(const AuVolCloudWorld& w, quint32 worldKey, int shellSize, double dist);
	int ExpSurfStep(const AuExpSurf& sf, GLuint farTex, double dist);
	bool ExpRingBake(quint32 id, float seed, int kind, GLuint profile);
	bool ExpRingSheet(const AuVolRing& r, const AuMatrix4x4& projection, const AuMatrix4x4& model, GLuint profile,
			float ringTime);
	bool ExpGiantBody(const AuVolGiant& g, AuGLVAO& sphere, const AuMatrix4x4& projection, const AuMatrix4x4& model);
	GLuint RingProfile(quint32 id, float seed);

public:
	AuVolClouds(AuGLEffects& re);
	~AuVolClouds();

	bool Ready();

	static int WaterMode();
	static int GiantMode();
	static void SetGiantMode(int mode);
	static int AtmMode();
	static void SetAtmMode(int mode);
	static int BeltMode();
	static void SetBeltMode(int mode);
	static float LandPeak();
	static void SetLandPeak(float feet);
	static void SetWaterMode(int mode);
	static void SetLightEye(const AuPoint& eyeSpace, bool on);
	static bool LightEyeOn();
	static const AuPoint& LightEye();
	inline void SetOverhead(bool on)
	{
		m_Overhead = on;
	}

	bool DrawRing(const AuVolRing& r, const AuMatrix4x4& projection, const AuMatrix4x4& model);
	static int NebulaMode();
	static void SetNebulaMode(int mode);
	static int NebulaQuality();
	static void SetNebulaQuality(int quality);
	bool DrawNebulaFog(const AuVolNebFog& f, const AuMatrix4x4& projection, const AuMatrix4x4& model);
	bool DrawWeather(const AuVolCloudWorld& w, const AuVolWx& fx, float ambient, int scalePercent);
	static int WormholeMode();
	static void SetWormholeMode(int mode);
	static int WormholeQuality();
	static void SetWormholeQuality(int quality);
	static void SetClassic(bool on);
	static bool Classic();
	static void SetWormholeViewerInside(bool inside);
	bool DrawWormhole(const AuVolWormhole& w, GLuint art, const AuMatrix4x4& projection, const AuMatrix4x4& model);
	bool DrawFarFade(GLuint texPlanet, const AuVolAtm& a, float airAmount, float ambient, float fade,
			const AuMatrix4x4& projection, const AuMatrix4x4& model);
	bool DrawFarTint(const AuVolAtm& a, float amount, float ambient, const AuMatrix4x4& projection, const AuMatrix4x4& model);
	bool DrawRingAtmosphere(const AuVolRingAtm& a, const AuMatrix4x4& projection, const AuMatrix4x4& model);
	bool DrawAtmosphere(const AuVolAtm& a, const AuMatrix4x4& projection, const AuMatrix4x4& model);
	bool DrawExpAtmosphere(const AuVolAtm& a, const AuExpAtmWorld& w, const AuMatrix4x4& projection,
			const AuMatrix4x4& model, bool half);
	void WarmExpShell(const AuVolCloudWorld& w, quint32 worldKey, int shellSize, double dist, GLuint farTex);
	static void SetExpSurface(const AuExpSurf* sf);
	static void ReleaseExpSurfaces(AuGLEffects& re);
	bool DrawExpGlobe(const AuVolCloudWorld& w, AuGLVAO& sphere, const AuMatrix4x4& projection, const AuMatrix4x4& model,
			quint32 worldKey, int shellSize, int equatorDivisions, GLuint planetTexture, float atmR, float atmG, float atmB,
			float atmA, float ambient, bool lava, float fade, bool overlay, const AuExpAtmWorld* air);
	bool DrawGiantSky(const AuVolGiant& g, const AuMatrix4x4& projection, const AuMatrix4x4& model, float light);
	bool DrawGiant(const AuVolGiant& g, AuGLVAO& sphere, const AuMatrix4x4& projection, const AuMatrix4x4& model);
	bool DrawSea(const AuVolSea& s, AuGLVAO& sea, const AuMatrix4x4& projection, const AuMatrix4x4& model);

	bool Capture(const AuMatrix4x4& projection, const AuMatrix4x4& model, const int* rect = 0);

	inline quint32 CaptureSerial() const
	{
		return m_CaptureSerial;
	}

	inline void HoldDepth(bool hold)
	{
		m_HoldDepth = hold;
	}

	inline void DepthReuseWindow(bool open)
	{
		m_ReuseWindow = open;
		m_ReuseValid = false;
	}

	void SetView(const AuMatrix4x4& projection, const AuMatrix4x4& model);

	void ClearBodies();
	void AddBody(const AuPoint& eyeCenter, double radius, quint32 id);
	void FillAir(AuVolCloudWorld& w, const QColor& air, float density, float fog, double eyeAlt, float top, bool scatter);
	void FillLights(AuVolCloudWorld& w, const AuMatrix4x4& model, quint32 selfId, double surfRadius, float starLight);

	inline bool ScatterFailed() const
	{
		return m_ScatterFailed;
	}

	void DrawOcclusion();
	void DrawScatter(const AuVolCloudWorld& w);
	void DrawRingShadow(const AuVolCloudWorld& w, float strength);
	void DrawRingVolume(const AuVolCloudWorld& w, float fade, int scalePercent);
	void DrawShadow(const AuVolCloudWorld& w, float strength);
	void DrawHaze(const AuVolCloudWorld& w, AuGLVAO& sphere, const AuMatrix4x4& pmv, float ambient);
	void DrawVolume(const AuVolCloudWorld& w, float ambient, int scalePercent);
	void DrawGlobe(const AuVolCloudWorld& w, AuGLVAO& sphere, const AuMatrix4x4& pmv, GLuint planetTexture, float atmR,
			float atmG, float atmB,
			float atmA, float ambient, bool lava, float fade, bool overlay);
};

#endif
