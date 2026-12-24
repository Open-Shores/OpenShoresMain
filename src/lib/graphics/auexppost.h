// Copyright (c) 2026 OpenShores

#ifndef AuExpPost_H
#define AuExpPost_H

#include "auglsl.h"
#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>

class AuGLEffects;

class AUGL_DLL AuExpPost
{
public:
	enum LIMITS
	{
		ProgramCount = 12,
		MinSize = 64
	};

	AuExpPost(AuGLEffects& re);
	~AuExpPost();

	static void SetSettings(int bloomPercent, int autoExposure, int grain, int toneMap, int flare);
	static float SunDiscGain(double radius, double distance, double projectionY, int tempK);
	static GLuint AdaptTexture();
	static float EvMin();
	static float EvMax();
	static bool FrameActive();
	static int FrameNo();
	static void SetHold(bool hold);
	static bool Held();
	static void SetSun(const AuMatrix4x4& projection, const AuMatrix4x4& model, int tempK);
	static void SetNebula();
	static void SetLitExposure(float exposure);
	static float LitExposure();
	static void SetItemGlow(float k);
	static float ItemGlow();
	static void SetOccluders(const AuMatrix4x4& projection, const float* bodies, int count);

	bool Begin();
	void End();
	void DimSky();

	inline bool Active() const
	{
		return m_Active;
	}

private:
	struct Rect
	{
		int								x;
		int								y;
		int								w;
		int								h;

		inline int Right() const
		{
			return x + w - 1;
		}

		inline int Bottom() const
		{
			return y + h - 1;
		}
	};

	struct Program
	{
		GLuint							id;
		QHash<QByteArray, GLint>		loc;
	};

	bool Ready();
	bool Size(int w, int h);
	void FreeTargets();
	void Fail(const QString& why);
	GLuint CompileShader(GLenum type, const char* name);
	bool BuildProgram(Program& prog, const char* vertexName, const char* fragmentName);
	GLuint NewTexture(int w, int h, GLenum internalFormat, GLenum filter);
	GLuint NewFramebuffer(GLuint texture);
	void SetupUniforms();
	void Draw();

	GLint Loc(Program& prog, const char* name);
	void Use(Program& prog);
	void U1i(Program& prog, const char* name, int v);
	void U2i(Program& prog, const char* name, int a, int b);
	void U1f(Program& prog, const char* name, float v);
	void U2f(Program& prog, const char* name, float a, float b);
	void U4f(Program& prog, const char* name, float a, float b, float c, float d);
	void U4r(Program& prog, const char* name, const Rect& r);
	void U1fv(Program& prog, const char* name, int count, const float* v);
	void U4fv(Program& prog, const char* name, int count, const float* v);

	static int							s_BloomPercent;
	static int							s_AutoExposure;
	static int							s_Grain;
	static int							s_ToneMap;
	static int							s_Flare;
	static bool							s_SunActive;
	static float						s_ViewH;
	static GLuint						s_AdaptTex;
	static int							s_FrameNo;
	static bool							s_Hold;
	static int							s_SunCount;
	static float						s_Sun[8];
	static bool							s_Nebula;
	static float						s_LitExposure;
	static float						s_ItemGlow;
	static int							s_OccCount;
	static float						s_Occ[16];
	static bool							s_OccNoted;

	AuGLEffects&						m_RE;
	bool								m_Built;
	bool								m_Failed;
	bool								m_Active;
	bool								m_AdaptValid;
	bool								m_BlitChecked;
	bool								m_BlitFailed;
	Program								m_Down;
	Program								m_PsfA;
	Program								m_PsfB;
	Program								m_Gather;
	Program								m_Up;
	Program								m_Hist;
	Program								m_HistCand;
	Program								m_HistAdapt;
	Program								m_Tone;
	Program								m_Flare;
	Program								m_SkyDim;
	Program								m_Shafts;
	GLuint								m_EmptyVAO;
	int									m_W;
	int									m_H;
	GLuint								m_SceneFBO;
	GLuint								m_SceneTex;
	GLuint								m_SceneDepth;
	GLuint								m_BloomFBO;
	GLuint								m_BloomTex;
	int									m_BloomW;
	int									m_BloomH;
	GLuint								m_AtlasFBO[2];
	GLuint								m_AtlasTex[2];
	int									m_AtlasW;
	int									m_AtlasH;
	GLuint								m_GatherFBO;
	GLuint								m_GatherTex;
	GLuint								m_FlareFBO;
	GLuint								m_FlareTex;
	GLuint								m_ShaftFBO;
	GLuint								m_ShaftTex;
	int									m_ShaftW;
	int									m_ShaftH;
	GLuint								m_HistFBO;
	GLuint								m_HistTex;
	GLuint								m_CandFBO;
	GLuint								m_CandTex;
	GLuint								m_AdaptFBO[2];
	GLuint								m_AdaptTex[2];
	int									m_AdaptCur;
	int									m_PsfCount;
	float								m_PsfW[8];
	float								m_PsfSum;
	float								m_PsfVeil;
	Rect								m_ARect[6];
	Rect								m_BRect[5];
	GLint								m_DestFBO;
	GLint								m_Viewport[4];
	unsigned int						m_Frame;
	QElapsedTimer						m_Clock;
};

#endif
