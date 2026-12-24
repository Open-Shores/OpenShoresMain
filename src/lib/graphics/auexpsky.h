// Copyright (c) 2026 OpenShores

#ifndef AuExpSky_H
#define AuExpSky_H

#include "auexpprogram.h"
#include "aumatrix4x4.h"
#include <QElapsedTimer>
#include <functional>
#include <QVector>
#include <QVector3D>

class AuGLEffects;

struct AuExpSkyInput
{
	std::function<void(int, int, QVector<float>&)>	galaxyChunk;
	int									galaxyCount;
	std::function<void(int, int, QVector<float>&)>	nebulaChunk;
	int									nebulaCount;
	QVector<float>						uniStars;
	QVector<float>						nebula;
	QVector3D							trans;
	QVector3D							sector;
	double								coreRadPc;
	double								galaxyRadPc;
	quint32								seed;
	int									pane;
	GLuint								smokeTex;
	GLuint								nebulaTex;
	bool								hasNebula;
	int									nebulaColor;
	bool								nebulaReverse;
	int									nebulaType;
	int									nebulaMode;
	int									nebulaQuality;
};

class AUGL_DLL AuExpSky
{
public:
	enum LIMITS
	{
		GalaxyStride = 9,
		NearStride = 5,
		PrepBatch = 4000,
		BudgetMs = 4
	};

	AuExpSky(AuGLEffects& re);
	~AuExpSky();

	void Start(const AuExpSkyInput& input);
	void Continue();
	void Release(AuOpenGLFunctions& gl);

	inline bool Ready() const
	{
		return m_Stage == StageReady;
	}

	inline bool Idle() const
	{
		return m_Stage == StageIdle;
	}

	float Fade() const;
	void Draw(const AuMatrix4x4& projection, const AuMatrix4x4& model, float opacity);
	void DrawNear(const AuMatrix4x4& projection, const AuMatrix4x4& model, float opacity, const QVector<float>& stars);

	static float NearFlux(double radiusFeet, int tempK, bool known);
	static float TempCoordinate(float tempK);
	static GLuint CurrentCube(float& maxLod);
	static void EyeRotation(float* rows);
	static int BrightStars(float* out, int maxCount);

private:
	enum STAGE
	{
		StageIdle,
		StagePrep,
		StageClusters,
		StageRank,
		StageHaze,
		StageField,
		StageStars,
		StageDensity,
		StageNebula,
		StageUpload,
		StageShells,
		StageFaces,
		StageFinish,
		StageReady,
		StageFailed
	};

	struct Cand
	{
		float							flux;
		QVector3D						pos;
		float							temp;
	};

	static bool Shared(AuGLEffects& re);
	void Touch();
	void MakeLook();
	void March();
	void Fail(const QString& why);
	void PrepChunk();
	void ClusterChunk();
	void Rank();
	void HazeChunk();
	void Field();
	void StarChunk();
	void DensityChunk();
	void NebulaChunk();
	bool Upload();
	void UploadShell();
	void Step();
	void Face();
	void Finish();
	void FreeBake();
	GLuint NewTexture2D(int w, int h, GLenum format, bool mips);
	GLuint UploadBuffer(const QVector<float>& data);
	void DrawQuads(GLuint vbo, int count, int stride, int sizeA, int sizeB);
	void SetInstanceVao(GLuint& vao, GLuint vbo, int first);
	void SkyUniforms(AuExpProgram& p, int adaptUnit);

	AuGLEffects&						m_RE;
	STAGE								m_Stage;
	AuExpSkyInput						m_In;
	unsigned int						m_Rand;
	int									m_PrepNext;
	unsigned int						m_ClusterRand;
	unsigned int						m_HazeRand;
	unsigned int						m_FieldRand;
	int									m_FieldMoved;
	double								m_FieldAcc;
	int									m_LiveGal;
	QVector<float>						m_Chunk;
	QVector<float>						m_Cloud[3];
	QVector<float>						m_Hii[3];
	QVector<float>						m_Glow[3];
	QVector<float>						m_Dust[3];
	QVector<Cand>						m_Uni;
	QVector<Cand>						m_Gal;
	QVector<Cand>						m_All;
	QVector<float>						m_Live;
	QVector<float>						m_Spikes;
	QVector3D							m_CoreDir;
	float								m_FieldDen;
	float								m_StarSeed;
	float								m_GlMin;
	int									m_Pane;
	int									m_StarPane;
	int									m_StarLevel;
	int									m_Face;
	int									m_Step;
	GLuint								m_Cube;
	GLuint								m_StarCube;
	GLuint								m_ETex[3];
	GLuint								m_TTex[3];
	GLuint								m_PTex;
	GLuint								m_NTex;
	bool								m_Vol;
	int									m_NebRes;
	int									m_NebSteps;
	int									m_NebDetail;
	int									m_Neb2;
	int									m_NebRow;
	int									m_LookShape;
	QVector3D							m_LookOuter;
	QVector3D							m_LookCore;
	QVector3D							m_LookScatter;
	QVector3D							m_LookThird;
	QVector3D							m_LookAxis;
	QVector3D							m_LookSeed;
	float								m_LookEmit;
	float								m_LookScat;
	float								m_LookThreshold;
	float								m_LookStars[16];
	GLuint								m_STmp;
	GLuint								m_Fbo;
	GLuint								m_BlitFbo[2];
	GLuint								m_ShellVbo[3][4];
	int									m_ShellCount[3][4];
	GLuint								m_NebVbo;
	int									m_NebCount;
	GLuint								m_BakeVao;
	GLuint								m_StarVao;
	GLuint								m_StarVbo;
	int									m_StarCount;
	GLuint								m_SpikeVao;
	GLuint								m_SpikeVbo;
	int									m_SpikeCount;
	GLuint								m_NearVao;
	GLuint								m_NearVbo;
	GLuint								m_SkyVao;
	GLuint								m_SkyVbo;
	QElapsedTimer						m_ReadyAt;
	QElapsedTimer						m_Started;
	QVector<float>						m_Pts;
	QVector<float>						m_Bright;
};

#endif
