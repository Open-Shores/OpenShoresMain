//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: auNebula.cpp,v 1.74 2022/03/14 15:35:58 daveh Exp $
// Copyright (c) 2022 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#include "auNebula.h"
//
#include "auatomrenderinfo.h"
#include "auexpsky.h"
#include "auglobal.h"
#include "aunoise.h"
#include "auvolclouds.h"
#include "dagalaxy.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QOpenGLContext>
#include <QOpenGLBuffer>
#include <QOpenGLExtraFunctions>
#include <QPointer>
#include <memory>
#include <QSaveFile>
#include <QStorageInfo>
#include <algorithm>
#include <thread>
#define FARPOINT 2.5980762113533159402911695122588	//.3*sqrt(75);	// Farthest point possible away from nebula to be visible

#define NEB_BAKE_VERSION "perf4-1"
#define NEB_BAKE_MAGIC "SOHCUBE1"
#define NEB_BAKE_FILES 32
#define NEB_BAKE_DISK_PANE 2048
#define NEB_BAKE_FADE_MS 1000.
#define NEB_BAKE_SAVE_DELAY_MS 2000
#define NEB_BAKE_CPU_MS 6
#define NEB_BAKE_SLOW_MS 40
#define NEB_BAKE_FAST_MS 22
#define NEB_BAKE_SHRINK_MS 15000

struct ExpNebPack
{
	ExpNebPack() : buffer(QOpenGLBuffer::PixelPackBuffer), context(QOpenGLContext::currentContext()), fence(0), offset(0)
	{
	}

	~ExpNebPack()
	{
		if(fence && context && context == QOpenGLContext::currentContext())
			context->extraFunctions()->glDeleteSync(fence);
	}

	QOpenGLBuffer						buffer;
	QPointer<QOpenGLContext>			context;
	GLsync								fence;
	int									offset;
};

struct auNebulaBake
{
	auNebulaBake() : m_Fbo(0), m_PaneSize(0), m_MipMap(false), m_Distance(0), m_GlowTexture(0), m_SunGlowTexture(0), m_NebulaTexture(0), m_Face(0), m_Phase(0), m_Next(0), m_GalaxyMade(false), m_GalaxyBudget(4096), m_NebulaBudget(32768), m_Prev(0), m_MinPeriod(-1), m_Done(false), m_SaveFace(-1)
	{
	}

	GLuint								m_Fbo;
	unsigned int						m_PaneSize;
	bool								m_MipMap;
	AuPoint								m_Pos;
	AuPoint								m_Trans;
	double								m_Distance;
	GLuint								m_GlowTexture;
	GLuint								m_SunGlowTexture;
	GLuint								m_NebulaTexture;
	int									m_Face;
	int									m_Phase;
	int									m_Next;
	AuGLVAO								m_GalaxyVAO;
	bool								m_GalaxyMade;
	int									m_GalaxyBudget;
	int									m_NebulaBudget;
	QElapsedTimer						m_Started;
	QElapsedTimer						m_SinceLast;
	GLuint								m_Prev;
	qint64								m_MinPeriod;
	bool								m_Done;
	QElapsedTimer						m_DoneAt;
	QString								m_File;
	int									m_SaveFace;
	std::unique_ptr<ExpNebPack>				m_Pack;
	QByteArray							m_Raw;
};

static QHash<const auNebula*, auNebulaBake*>& NebBakes()
{
	static QHash<const auNebula*, auNebulaBake*> s_Bakes;
	return s_Bakes;
}

static void NebLog(const QString& line)
{
	AuGlobal::Log(g_Au.CacheApp() + "/soh.txt", QString("backdrop: ") + line);
}

struct auNebulaCube
{
	auNebulaCube() : m_Borrows(0), m_Orphan(false), m_Context(0)
	{
	}

	int									m_Borrows;
	bool								m_Orphan;
	QOpenGLContext*						m_Context;
};

static QHash<GLuint, auNebulaCube>& NebCubes()
{
	static QHash<GLuint, auNebulaCube> s_Cubes;
	return s_Cubes;
}

static GLuint s_NebShown = 0;

static bool NebCubeValid(GLuint tex)
{
	if(!tex)
		return false;
	QHash<GLuint, auNebulaCube>::const_iterator ci = NebCubes().constFind(tex);
	return ci != NebCubes().cend() && (*ci).m_Context == QOpenGLContext::currentContext();
}

static void NebBorrow(GLuint tex)
{
	if(!tex)
		return;
	auNebulaCube& c = NebCubes()[tex];
	if(c.m_Context != QOpenGLContext::currentContext())
	{
		c = auNebulaCube();
		c.m_Context = QOpenGLContext::currentContext();
	}
	c.m_Borrows++;
}

static void NebRelease(GLuint tex, AuOpenGLFunctions* GLf)
{
	QHash<GLuint, auNebulaCube>::iterator ci = NebCubes().find(tex);
	if(!tex || ci == NebCubes().end())
		return;
	if(--(*ci).m_Borrows > 0)
		return;
	if((*ci).m_Orphan && GLf && (*ci).m_Context == QOpenGLContext::currentContext())
		GLf->glDeleteTextures(1, &tex);
	NebCubes().erase(ci);
}

static void NebDropCube(GLuint tex, AuOpenGLFunctions* GLf)
{
	if(!tex)
		return;
	QHash<GLuint, auNebulaCube>::iterator ci = NebCubes().find(tex);
	if(ci != NebCubes().end())
	{
		if((*ci).m_Borrows > 0 && (*ci).m_Context == QOpenGLContext::currentContext())
		{
			(*ci).m_Orphan = true;
			return;
		}
		NebCubes().erase(ci);
	}
	if(GLf)
		GLf->glDeleteTextures(1, &tex);
}

static void NebSetShown(GLuint tex, AuOpenGLFunctions* GLf)
{
	if(tex == s_NebShown)
		return;
	NebBorrow(tex);
	const GLuint old = s_NebShown;
	s_NebShown = tex;
	NebRelease(old, GLf);
}

static void NebForget(const auNebula* nebula, AuOpenGLFunctions* GLf)
{
	QHash<const auNebula*, auNebulaBake*>::iterator bi = NebBakes().find(nebula);
	if(bi == NebBakes().end())
		return;
	auNebulaBake* b = *bi;
	NebBakes().erase(bi);
	if(GLf)
	{
		if(b->m_Fbo)
			GLf->glDeleteFramebuffers(1, &b->m_Fbo);
		if(b->m_GalaxyMade)
			b->m_GalaxyVAO.DeleteGL();
	}
	NebRelease(b->m_Prev, GLf);
	delete b;
}

static GLuint NebMakeFbo(AuGLEffects& re, GLuint img)
{
	GLuint fbo = 0;
	GLint oldFbo = 0;
	re.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldFbo);
	re.glGenFramebuffers(1, &fbo);
	re.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
	for(int i=0; i<6; i++)
		re.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, img, 0);
	bool complete = fbo && re.glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	re.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, oldFbo);
	if(!complete && fbo)
	{
		re.glDeleteFramebuffers(1, &fbo);
		fbo = 0;
	}
	return fbo;
}

static void NebPauseOthers(const auNebula* keep, AuGLEffects& re)
{
	for(QHash<const auNebula*, auNebulaBake*>::iterator bi = NebBakes().begin(); bi != NebBakes().end(); bi++)
	{
		if(bi.key() == keep)
			continue;
		auNebulaBake* b = *bi;
		if(b->m_Done)
		{
			b->m_Pack.reset();
			if(b->m_Prev)
			{
				NebSetShown(bi.key()->m_img, &re);
				NebRelease(b->m_Prev, &re);
				b->m_Prev = 0;
			}
			continue;
		}
		if(!b->m_Fbo)
			continue;
		re.glDeleteFramebuffers(1, &b->m_Fbo);
		b->m_Fbo = 0;
		if(b->m_GalaxyMade)
		{
			b->m_GalaxyVAO.DeleteGL();
			b->m_GalaxyMade = false;
		}
		NebRelease(b->m_Prev, &re);
		b->m_Prev = 0;
		b->m_Face = 0;
		b->m_Phase = 0;
		b->m_Next = 0;
	}
}

static AuMatrix4x4 NebFaceModel(int i)
{
	AuMatrix4x4 model;
	if(i == 0)			// POS_X
	{
		model.RotateAxis( -180*DEG2RAD, 0, 0, 1);
		model.RotateAxis( 90*DEG2RAD, 0, 1, 0);
	}
	else if(i == 1)		// NEG_X
	{
		model.RotateAxis( -180*DEG2RAD, 0, 0, 1);
		model.RotateAxis(  -90*DEG2RAD, 0, 1, 0);
	}
	else if(i == 2)		// POS_Y
	{
		model.RotateAxis(  -90*DEG2RAD, 1, 0, 0);
	}
	else if(i == 3)		// NEG_Y
	{
		model.RotateAxis( 90*DEG2RAD, 1, 0, 0);
	}
	else if(i == 4)		// POS_Z
	{
		model.RotateAxis( -180*DEG2RAD, 1, 0, 0);
	}
	else if(i == 5)		// NEG_Z
	{
		model.RotateAxis( -180*DEG2RAD, 0, 0, 1);
	}
	return model;
}

static GLuint NebNewCube(AuGLEffects& re, unsigned int paneSize, bool mipMap, const char* faces)
{
	GLint oldTex = 0, oldUnpackBuffer = 0, oldAlign = 4, oldRowLength = 0;
	re.glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &oldTex);
	GLuint tex = 0;
	re.glGenTextures(1, &tex);
	re.glBindTexture(GL_TEXTURE_CUBE_MAP, tex);
	re.glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	re.glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	re.glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
	re.glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	if(mipMap)
		re.glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	else
		re.glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	if(faces)
	{
		re.glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &oldUnpackBuffer);
		re.glGetIntegerv(GL_UNPACK_ALIGNMENT, &oldAlign);
		re.glGetIntegerv(GL_UNPACK_ROW_LENGTH, &oldRowLength);
		re.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
		re.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		re.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	}
	size_t pane = (size_t)paneSize * paneSize * 4;
	for(int i=0; i<6; i++)
		re.glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGBA8, paneSize, paneSize, 0, GL_RGBA,
				faces ? GL_UNSIGNED_BYTE : GL_FLOAT, faces ? faces + i*pane : NULL);
	if(faces)
	{
		re.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, oldUnpackBuffer);
		re.glPixelStorei(GL_UNPACK_ALIGNMENT, oldAlign);
		re.glPixelStorei(GL_UNPACK_ROW_LENGTH, oldRowLength);
		if(mipMap)
			re.glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
	}
	re.glBindTexture(GL_TEXTURE_CUBE_MAP, oldTex);
	return tex;
}

static bool NebReadCube(const QString& file, unsigned int paneSize, QByteArray& raw)
{
	QFile f(file);
	if(!f.open(QIODevice::ReadOnly))
		return false;
	QByteArray data = f.readAll();
	const QByteArray magic(NEB_BAKE_MAGIC);
	if(data.size() < magic.size() + 4 || !data.startsWith(magic))
		return false;
	QByteArray head = data.mid(magic.size(), 4);
	QDataStream ds(head);
	quint32 filePane = 0;
	ds >> filePane;
	if(filePane != paneSize)
		return false;
	raw = qUncompress(data.mid(magic.size() + 4));
	return (qint64)raw.size() == (qint64)6 * paneSize * paneSize * 4;
}

static void NebWriteCube(QString file, unsigned int paneSize, QByteArray raw)
{
	try
	{
		QByteArray out(NEB_BAKE_MAGIC);
		QByteArray head;
		{
			QDataStream ds(&head, QIODevice::WriteOnly);
			ds << (quint32)paneSize;
		}
		out += head;
		out += qCompress(raw, 6);
		const QFileInfo fi(file);
		QDir().mkpath(fi.absolutePath());
		QSaveFile f(file);
		if(f.open(QIODevice::WriteOnly) && f.write(out) == out.size())
			f.commit();
		const QFileInfoList all = QDir(fi.absolutePath()).entryInfoList(QStringList() << "*.cube", QDir::Files, QDir::Time);
		for(int i=NEB_BAKE_FILES; i<all.size(); i++)
			QFile::remove(all.at(i).absoluteFilePath());
	}
	catch(...)
	{
	}
}

static void NebWriteCubeLater(const QString& file, unsigned int paneSize, const QByteArray& raw)
{
	const QFileInfo target(file);
	QDir().mkpath(target.absolutePath());
	const QStorageInfo drive(target.absolutePath());
	if(drive.isValid() && drive.bytesAvailable() >= 0 && drive.bytesAvailable() < 1024LL*1024*1024)
		return;
	try
	{
		std::thread(NebWriteCube, file, paneSize, raw).detach();
	}
	catch(...)
	{
	}
}

static void NebFinish(AuGLEffects& re, auNebulaBake& b, GLuint img)
{
	GLint oldFbo = 0;
	re.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldFbo);
	re.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, b.m_Fbo);
	for(int i=0; i<6; i++)
		re.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, 0);
	re.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, oldFbo);
	re.glDeleteFramebuffers(1, &b.m_Fbo);
	b.m_Fbo = 0;
	if(b.m_MipMap)
	{
		GLint oldTex = 0;
		re.glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &oldTex);
		re.glBindTexture(GL_TEXTURE_CUBE_MAP, img);
		re.glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
		re.glBindTexture(GL_TEXTURE_CUBE_MAP, oldTex);
	}
	if(b.m_GalaxyMade)
	{
		b.m_GalaxyVAO.DeleteGL();
		b.m_GalaxyMade = false;
	}
	b.m_Done = true;
	b.m_DoneAt.start();
	if(!b.m_File.isEmpty())
		b.m_SaveFace = 0;
}

static bool ExpNebSave(AuGLEffects& re, auNebulaBake& b, GLuint img, int pane)
{
	if(!b.m_Pack)
		b.m_Pack.reset(new ExpNebPack);
	ExpNebPack& p = *b.m_Pack;
	if(p.context != QOpenGLContext::currentContext())
		return false;
	if(p.fence)
	{
		GLenum status = re.glClientWaitSync(p.fence, 0, 0);
		if(status == GL_TIMEOUT_EXPIRED)
			return true;
		if(status == GL_WAIT_FAILED)
			return false;
		re.glDeleteSync(p.fence);
		p.fence = 0;
		p.offset = 0;
	}
	GLint oldPack = 0;
	re.glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &oldPack);
	if(!p.buffer.isCreated())
	{
		p.buffer.setUsagePattern(QOpenGLBuffer::StreamRead);
		if(!p.buffer.create() || !p.buffer.bind())
			return false;
		p.buffer.allocate(pane);
		p.offset = pane;
		bool allocated = p.buffer.size() == pane;
		re.glBindBuffer(GL_PIXEL_PACK_BUFFER, oldPack);
		if(!allocated)
			return false;
	}
	if(!p.buffer.bind())
		return false;
	if(p.offset == pane)
	{
		GLint cube = 0, align = 0, row = 0, skipX = 0, skipY = 0;
		re.glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &cube);
		re.glGetIntegerv(GL_PACK_ALIGNMENT, &align);
		re.glGetIntegerv(GL_PACK_ROW_LENGTH, &row);
		re.glGetIntegerv(GL_PACK_SKIP_PIXELS, &skipX);
		re.glGetIntegerv(GL_PACK_SKIP_ROWS, &skipY);
		re.glPixelStorei(GL_PACK_ALIGNMENT, 4);
		re.glPixelStorei(GL_PACK_ROW_LENGTH, 0);
		re.glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
		re.glPixelStorei(GL_PACK_SKIP_ROWS, 0);
		re.glBindTexture(GL_TEXTURE_CUBE_MAP, img);
		re.glGetTexImage(GL_TEXTURE_CUBE_MAP_POSITIVE_X + b.m_SaveFace, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
		p.fence = re.glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
		re.glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
		re.glPixelStorei(GL_PACK_ALIGNMENT, align);
		re.glPixelStorei(GL_PACK_ROW_LENGTH, row);
		re.glPixelStorei(GL_PACK_SKIP_PIXELS, skipX);
		re.glPixelStorei(GL_PACK_SKIP_ROWS, skipY);
		re.glBindBuffer(GL_PIXEL_PACK_BUFFER, oldPack);
		return p.fence && re.glGetError() == GL_NO_ERROR;
	}
	int n = MIN(pane - p.offset, 1024*1024);
	bool ok = p.buffer.read(p.offset, b.m_Raw.data() + b.m_SaveFace*pane + p.offset, n);
	re.glBindBuffer(GL_PIXEL_PACK_BUFFER, oldPack);
	if(!ok)
		return false;
	p.offset += n;
	if(p.offset == pane && ++b.m_SaveFace == 6)
	{
		NebWriteCubeLater(b.m_File, b.m_PaneSize, b.m_Raw);
		b.m_Raw = QByteArray();
	}
	return true;
}

static void NebSaveStep(AuGLEffects& re, auNebulaBake& b, GLuint img)
{
	if(b.m_SaveFace < 0 || b.m_SaveFace >= 6 || !img || b.m_DoneAt.elapsed() < NEB_BAKE_SAVE_DELAY_MS)
		return;
	int pane = (int)(b.m_PaneSize * b.m_PaneSize * 4);
	if(b.m_Raw.size() != 6 * pane)
		b.m_Raw.resize(6 * pane);
	if(AuGLSLShader::ExpGraphics())
	{
		if(!ExpNebSave(re, b, img, pane))
		{
			b.m_SaveFace = -1;
			b.m_Raw = QByteArray();
		}
		return;
	}
	GLint oldTex = 0, oldPackBuffer = 0, oldAlign = 4, oldRowLength = 0;
	re.glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &oldTex);
	re.glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &oldPackBuffer);
	re.glGetIntegerv(GL_PACK_ALIGNMENT, &oldAlign);
	re.glGetIntegerv(GL_PACK_ROW_LENGTH, &oldRowLength);
	re.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	re.glPixelStorei(GL_PACK_ALIGNMENT, 4);
	re.glPixelStorei(GL_PACK_ROW_LENGTH, 0);
	re.glBindTexture(GL_TEXTURE_CUBE_MAP, img);
	re.glGetTexImage(GL_TEXTURE_CUBE_MAP_POSITIVE_X + b.m_SaveFace, 0, GL_RGBA, GL_UNSIGNED_BYTE,
			b.m_Raw.data() + b.m_SaveFace * pane);
	re.glBindTexture(GL_TEXTURE_CUBE_MAP, oldTex);
	re.glBindBuffer(GL_PIXEL_PACK_BUFFER, oldPackBuffer);
	re.glPixelStorei(GL_PACK_ALIGNMENT, oldAlign);
	re.glPixelStorei(GL_PACK_ROW_LENGTH, oldRowLength);
	if(++b.m_SaveFace == 6)
	{
		NebWriteCubeLater(b.m_File, b.m_PaneSize, b.m_Raw);
		b.m_Raw = QByteArray();
	}
}

auNebula::auNebula()
{
	m_CloudDensity = 0;
	m_CloudTexture = 0;
	m_CoreRadPc = DaGalaxy::CoreRadius(ShoresOfHazeron);	// Radius of the galaxy core in pc.
	m_GalaxyRadPc = DaGalaxy::Radius(ShoresOfHazeron);	// Radius of the galaxy in pc.
	m_iParticles = 1048576;
	m_iStars = m_iParticles/40;			// 1/40 the number of particles for the nebula
	m_fA = -2.9924924f;
	m_fB = 0.38151205f;
	m_fC = -1.8401746f;
	m_fD = -1.8524430f;
	m_fParticleSize = 25;
	m_iColor = 0;
	m_bReverseColor = false;
	m_Center = AuPoint(0,0,0);			// This is sector coordinates
	m_Seed = 0;
	m_Type = 0;
	m_fTotalMax = (float)0xffffffff;
	m_img = 0;
}

auNebula::auNebula(int iParticles, int iStars, float fA, float fB, float fC, float fD,
				   float fParticleSize, int iColor, bool bReverse, AuPoint center, int seed, int type, const QColor& galaxyColor)
{
	m_CloudDensity = 0;
	m_CloudTexture = 0;
	m_CoreRadPc = DaGalaxy::CoreRadius(ShoresOfHazeron);	// Radius of the galaxy core in pc.
	m_GalaxyRadPc = DaGalaxy::Radius(ShoresOfHazeron);	// Radius of the galaxy in pc.
	m_iParticles = iParticles;
	m_iStars = iStars;
	m_fA = fA;
	m_fB = fB;
	m_fC = fC;
	m_fD = fD;
	m_fParticleSize = fParticleSize;
	m_GalaxyColor = galaxyColor;
	m_iColor = iColor;
	m_bReverseColor = bReverse;
	m_Center = center;
	m_Seed = seed;
	m_Type = type;
	m_fTotalMax = (float)0xffffffff;
	m_img = 0;
}

auNebula::auNebula(const auNebula &rhs) : m_vNebula(rhs.m_vNebula), m_vStars(rhs.m_vStars)
{
	m_CloudColor = rhs.m_CloudColor;
	m_CloudDensity = rhs.m_CloudDensity;
	m_CloudTexture = rhs.m_CloudTexture;
	m_CoreRadPc = rhs.m_CoreRadPc;
	m_GalaxyRadPc = rhs.m_GalaxyRadPc;
	m_iParticles = rhs.m_iParticles;
	m_iStars = rhs.m_iStars;
	m_fA = rhs.m_fA;
	m_fB = rhs.m_fB;
	m_fC = rhs.m_fC;
	m_fD = rhs.m_fD;
	m_fParticleSize = rhs.m_fParticleSize;
	m_GalaxyColor = rhs.m_GalaxyColor;
	m_iColor = rhs.m_iColor;
	m_bReverseColor = rhs.m_bReverseColor;
	m_Center = rhs.m_Center;
	m_Seed = rhs.m_Seed;
	m_img = 0;

	m_fMaxAngle = rhs.m_fMaxAngle;
	m_fMaxSpeed = rhs.m_fMaxSpeed;
	m_Dimensions = rhs.m_Dimensions;
	m_Dice = rhs.m_Dice;
	m_fTotalMax = rhs.m_fTotalMax;
	m_Type = rhs.m_Type;
}

auNebula::~auNebula()
{
	NebForget(this, 0);
	NebDropCube(m_img, 0);
	delete m_ExpSky;
}

void AuGLSLHoldSource(bool hold);

int auNebula::s_NebulaMode = 1;
int auNebula::s_NebulaQuality = 1;

void auNebula::SetSkySettings(int nebulaMode, int nebulaQuality)
{
	s_NebulaMode = nebulaMode == 1 ? 1 : 0;
	s_NebulaQuality = MAX(MIN(2, nebulaQuality), 0);
}

int auNebula::NebulaMode()
{
	return s_NebulaMode;
}

int auNebula::NebulaQuality()
{
	return s_NebulaQuality;
}

static int NebVolSize(int quality)
{
	return quality <= 0 ? 64 : quality == 1 ? 96 : 128;
}

static int NebVolSteps(int quality)
{
	return quality <= 0 ? 96 : quality == 1 ? 144 : 192;
}

static void NebVolBlurAxis(QVector<float>& g, int n, int axis)
{
	int stride = axis == 0 ? 4 : axis == 1 ? 4*n : 4*n*n;
	QVector<float> line(n*4);
	for(int a=0; a<n; a++)
	{
		for(int b=0; b<n; b++)
		{
			int base;
			if(axis == 0)
				base = (a*n + b)*n*4;
			else if(axis == 1)
				base = (a*n*n + b)*4;
			else
				base = (a*n + b)*4;
			for(int i=0; i<n; i++)
				for(int c=0; c<4; c++)
					line[i*4 + c] = g[base + i*stride + c];
			for(int i=0; i<n; i++)
			{
				int l = MAX(i - 1, 0), r = MIN(n - 1, i + 1);
				for(int c=0; c<4; c++)
					g[base + i*stride + c] = .25f*line[l*4 + c] + .5f*line[i*4 + c] + .25f*line[r*4 + c];
			}
		}
	}
}

static const float* NebTextureMean()
{
	static float s_Mean[3] = { -1.f, -1.f, -1.f };
	if(s_Mean[0] < 0)
	{
		s_Mean[0] = s_Mean[1] = s_Mean[2] = .25f;
		QImage img(":data/txAsteroids.png");
		if(!img.isNull())
		{
			img = img.convertToFormat(QImage::Format_ARGB32);
			double sum[3] = { 0, 0, 0 };
			for(int y=0; y<img.height(); y++)
			{
				const QRgb* row = (const QRgb*)img.constScanLine(y);
				for(int x=0; x<img.width(); x++)
				{
					double a = qAlpha(row[x])/255.;
					sum[0] += qRed(row[x])/255.*a;
					sum[1] += qGreen(row[x])/255.*a;
					sum[2] += qBlue(row[x])/255.*a;
				}
			}
			double px = (double)img.width()*img.height();
			for(int c=0; c<3; c++)
				s_Mean[c] = (float)(sum[c]/px);
		}
	}
	return s_Mean;
}

bool auNebula::BuildNebulaVolume(AuGLEffects& re)
{
	m_NebVolumeBuilt = true;
	if(m_vNebula.isEmpty())
		return false;
	int n = NebVolSize(m_BakedNebulaQuality);
	double lo[3] = { m_vNebula[0].pos.x, m_vNebula[0].pos.y, m_vNebula[0].pos.z };
	double hi[3] = { lo[0], lo[1], lo[2] };
	for(int i=1; i<m_vNebula.count(); i++)
	{
		const AuPoint& p = m_vNebula[i].pos;
		const double v[3] = { p.x, p.y, p.z };
		for(int a=0; a<3; a++)
		{
			lo[a] = MIN(lo[a], v[a]);
			hi[a] = MAX(v[a], hi[a]);
		}
	}
	double cell[3];
	for(int a=0; a<3; a++)
	{
		cell[a] = MAX(.01, hi[a] - lo[a])/(n - 6);
		lo[a] -= cell[a]*3;
		hi[a] += cell[a]*3;
	}
	QVector<float> grid(n*n*n*4, 0.f);
	for(int i=0; i<m_vNebula.count(); i++)
	{
		const nebParticle& p = m_vNebula[i];
		const double f[3] = { (p.pos.x - lo[0])/cell[0] - .5, (p.pos.y - lo[1])/cell[1] - .5, (p.pos.z - lo[2])/cell[2] - .5 };
		int ix = (int)floor(f[0]), iy = (int)floor(f[1]), iz = (int)floor(f[2]);
		float ax = (float)(f[0] - ix), ay = (float)(f[1] - iy), az = (float)(f[2] - iz);
		for(int c=0; c<8; c++)
		{
			int x = ix + (c & 1), y = iy + ((c >> 1) & 1), z = iz + ((c >> 2) & 1);
			if(x < 0 || y < 0 || z < 0 || x >= n || y >= n || z >= n)
				continue;
			float w = ((c & 1) ? ax : 1.f - ax)*(((c >> 1) & 1) ? ay : 1.f - ay)*(((c >> 2) & 1) ? az : 1.f - az);
			float* g = grid.data() + ((z*n + y)*n + x)*4;
			g[0] += w*p.r;
			g[1] += w*p.g;
			g[2] += w*p.b;
			g[3] += w;
		}
	}
	for(int axis=0; axis<3; axis++)
		NebVolBlurAxis(grid, n, axis);

	QVector<float> counts;
	counts.reserve(n*n*n/8);
	for(int i=3; i<grid.count(); i+=4)
		if(grid[i] > .01f)
			counts << grid[i];
	if(counts.isEmpty())
		return false;
	int p99 = (int)(counts.count()*.99);
	std::nth_element(counts.begin(), counts.begin() + p99, counts.end());
	float c99 = MAX(.001f, counts[p99]);
	double thick = MIN(hi[0] - lo[0], MIN(hi[1] - lo[1], hi[2] - lo[2]))*.08;
	m_NebVolAbsorb = (float)(1.5/(c99*MAX(.001, thick)));

	GLint saved = 0;
	re.glGetIntegerv(GL_TEXTURE_BINDING_3D, &saved);
	re.glGenTextures(1, &m_NebVolumeTex);
	re.glBindTexture(GL_TEXTURE_3D, m_NebVolumeTex);
	re.glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA16F, n, n, n, 0, GL_RGBA, GL_FLOAT, grid.constData());
	re.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	re.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	re.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	re.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	re.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
	re.glBindTexture(GL_TEXTURE_3D, saved);
	m_NebVolMin = AuPoint(lo[0], lo[1], lo[2]);
	m_NebVolMax = AuPoint(hi[0], hi[1], hi[2]);
	m_NebVolCellVolume = (float)(cell[0]*cell[1]*cell[2]);
	return true;
}

void auNebula::RenderNebulaVolume(AuGLEffects& re, const AuMatrix4x4& model, const AuPoint& trans, int firstRow, int rows,
		int paneSize)
{
	if(!m_NebVolProgram)
	{
		m_NebVolProgram = new AuGLSLVolCloud("VolCloudQuad.v", "NebulaVolume.f");
		const AuGLSLProgramOpt opt(re.MaxLights(), &re.GLSL());
		AuGLSLHoldSource(true);
		m_NebVolProgram->Build(re, opt);
		AuGLSLHoldSource(false);
	}
	if(!m_NebVolProgram->Linked() || !m_NebVolumeTex)
		return;
	if(!m_NebVolVAO)
		re.glGenVertexArrays(1, &m_NebVolVAO);
	GLint vao = 0, tex3 = 0, activeTex = 0, program = 0;
	re.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
	re.glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
	re.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	re.glActiveTexture(GL_TEXTURE0);
	re.glGetIntegerv(GL_TEXTURE_BINDING_3D, &tex3);

	re.glEnable(GL_SCISSOR_TEST);
	re.glScissor(0, firstRow, paneSize, rows);
	re.glBlendFunc(GL_ONE, GL_SRC_ALPHA);
	m_NebVolProgram->Use();
	re.glBindTexture(GL_TEXTURE_3D, m_NebVolumeTex);
	m_NebVolProgram->Set1i("texVolume", 0);
	m_NebVolProgram->SetMatrix("faceModel", model);
	m_NebVolProgram->Set3f("boxMin", (float)(m_NebVolMin.x + trans.x), (float)(m_NebVolMin.y + trans.y),
			(float)(m_NebVolMin.z + trans.z));
	m_NebVolProgram->Set3f("boxMax", (float)(m_NebVolMax.x + trans.x), (float)(m_NebVolMax.y + trans.y),
			(float)(m_NebVolMax.z + trans.z));
	const float* mean = NebTextureMean();
	float quadArea = 4.f*(4.f/300.f)*(4.f/300.f);
	float gain = quadArea/MAX(.000000001f, m_NebVolCellVolume);
	m_NebVolProgram->Set3f("emitGain", mean[0]*gain, mean[1]*gain, mean[2]*gain);
	m_NebVolProgram->Set1f("absorbGain", m_NebVolAbsorb*.25f);
	m_NebVolProgram->Set1i("volSteps", NebVolSteps(m_BakedNebulaQuality));
	re.glBindVertexArray(m_NebVolVAO);
	re.glDrawArrays(GL_TRIANGLES, 0, 3);

	re.glBindVertexArray(vao);
	re.glBindTexture(GL_TEXTURE_3D, tex3);
	re.glActiveTexture(activeTex);
	re.glUseProgram(program);
	re.glBlendFunc(GL_SRC_ALPHA, GL_ONE);
	re.glDisable(GL_SCISSOR_TEST);
}

void auNebula::DeleteDeviceObjects(AuOpenGLFunctions& GLf)
{
	if(m_NebVolumeTex)
		GLf.glDeleteTextures(1, &m_NebVolumeTex);
	m_NebVolumeTex = 0;
	m_NebVolumeBuilt = false;
	if(m_NebVolVAO)
		GLf.glDeleteVertexArrays(1, &m_NebVolVAO);
	m_NebVolVAO = 0;
	if(m_NebVolProgram)
	{
		m_NebVolProgram->DeleteProgram();
		delete m_NebVolProgram;
		m_NebVolProgram = 0;
	}
	NebForget(this, &GLf);
	if(m_img)
	{
		NebDropCube(m_img, &GLf);
		m_img = 0;
	}
	if(m_SkyBoxVAO.VAO())
		m_SkyBoxVAO.DeleteGL();
	if(m_ExpSky)
	{
		m_ExpSky->Release(GLf);
		delete m_ExpSky;
		m_ExpSky = 0;
	}
}

void auNebula::CreateSkyBox(AuAtomRenderInfo& ari, const AuPoint& pos, unsigned int paneSize, bool mipMap)
{
	m_BakedNebulaMode = s_NebulaMode;
	m_BakedNebulaQuality = s_NebulaQuality;
	if(StagedBake())
	{
		CreateSkyBoxStaged(ari, pos, paneSize, mipMap);
		return;
	}
	//qDebug() << "auNebula::CreateSkyBox pos" << pos << "size" << paneSize << "mip" << mipMap;
	CreateNebula();
	//qDebug() << "auNebula::CreateSkyBox nebula created";

	GLuint glowTexture = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "StarGlow", ":data/smoketransparent.png",
			GL_LINEAR, GL_LINEAR, false, 2);
	GLuint sunGlowTexture = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "StarSpriteDot", ":data/StarSpriteDot.png",
			GL_LINEAR, GL_LINEAR, false, 2);

	// Get current fbo binding. If it is not restored properly, things in the scene blink.
	GLint oldfbo;
	ari.re->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &oldfbo);

	// Setup our FBO
	GLuint fbo;
	ari.re->glGenFramebuffers(1, &fbo);
	ari.re->glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
	if(!fbo)
		return;

	// Now setup the environment map texture
	ari.re->glGenTextures(1, &m_img);
	ari.re->glBindTexture(GL_TEXTURE_CUBE_MAP, m_img);
	ari.re->glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	ari.re->glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	ari.re->glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
	ari.re->glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	if(mipMap)
		ari.re->glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	else
		ari.re->glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	ari.re->glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_Z, 0, GL_RGBA8, paneSize, paneSize, 0, GL_RGBA, GL_FLOAT, NULL);
	ari.re->glTexImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, 0, GL_RGBA8, paneSize, paneSize, 0, GL_RGBA, GL_FLOAT, NULL);
	ari.re->glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_Y, 0, GL_RGBA8, paneSize, paneSize, 0, GL_RGBA, GL_FLOAT, NULL);
	ari.re->glTexImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_Y, 0, GL_RGBA8, paneSize, paneSize, 0, GL_RGBA, GL_FLOAT, NULL);
	ari.re->glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X, 0, GL_RGBA8, paneSize, paneSize, 0, GL_RGBA, GL_FLOAT, NULL);
	ari.re->glTexImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_X, 0, GL_RGBA8, paneSize, paneSize, 0, GL_RGBA, GL_FLOAT, NULL);

	// Attach it to the FBO so we can render to it
	ari.re->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X+0, m_img, 0);
	ari.re->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_CUBE_MAP_POSITIVE_X+1, m_img, 0);
	ari.re->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_CUBE_MAP_POSITIVE_X+2, m_img, 0);
	ari.re->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT3, GL_TEXTURE_CUBE_MAP_POSITIVE_X+3, m_img, 0);
	ari.re->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT4, GL_TEXTURE_CUBE_MAP_POSITIVE_X+4, m_img, 0);
	ari.re->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT5, GL_TEXTURE_CUBE_MAP_POSITIVE_X+5, m_img, 0);

	GLenum status = ari.re->glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
	if(status != GL_FRAMEBUFFER_COMPLETE)
		return;

	// Determine max total returned fudge factor.  This creates different types of nebula.
	// Ones that are more swirly to ones that are more dispersed making them look more cloudy.
	switch(m_Type)
	{
	case 0:
		m_fTotalMax = (float)0xcfffffff;	// More swirly
		break;
	case 1:
		m_fTotalMax = (float)0xafffffff;
		break;
	case 2:
		m_fTotalMax = (float)0x8fffffff;
		break;
	case 4:
		m_fTotalMax = (float)0x6fffffff;
		break;
	case 5:
		m_fTotalMax = (float)0x4fffffff;
		break;
	case 6:
		m_fTotalMax = (float)0x2fffffff;	// More cloudy
		break;
	default:
		break;
	}

	// Enable some blending and other attributes before drawing
	ari.re->glDepthMask(GL_FALSE);
	ari.re->glEnable(GL_BLEND);
	ari.re->glBlendFunc(GL_SRC_ALPHA, GL_ONE);

	// Calculate position to translate nebula based on its center and player's position
	// Nebula is in Sector coordinates and player's position is Sector Coordinates
	AuPoint trans = m_Center-pos;
	double distance = pos.Distance(m_Center);

	GLuint colorAttachments[6] = 
	{
		GL_COLOR_ATTACHMENT0,
		GL_COLOR_ATTACHMENT1,
		GL_COLOR_ATTACHMENT2,
		GL_COLOR_ATTACHMENT3,
		GL_COLOR_ATTACHMENT4,
		GL_COLOR_ATTACHMENT5,
	};

	// Set up perspective projection.
	AuMatrix4x4 projection;
	projection.Perspective(90*DEG2RAD, 1, .1, 100000);

	ari.re->glViewport(0,0, paneSize,paneSize);
	for(int i=0; i<6; i++)
	{
		// Then render as normal
		ari.re->glDrawBuffer(colorAttachments[i]);
		ari.re->glClearColor(0,0,0,1);
		ari.re->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);	// Clear Screen And Depth Buffer

		// Set up the mapping of 3-space to screen space.
		AuMatrix4x4 model;
		// Order is POS_X, NEG_X, POS_Y, NEG_Y, POS_Z, NEG_Z
		if(i == 0)			// POS_X
		{
			model.RotateAxis( -180*DEG2RAD, 0, 0, 1);
			model.RotateAxis( 90*DEG2RAD, 0, 1, 0);
		}
		else if(i == 1)		// NEG_X
		{
			model.RotateAxis( -180*DEG2RAD, 0, 0, 1);
			model.RotateAxis(  -90*DEG2RAD, 0, 1, 0);
		}
		else if(i == 2)		// POS_Y
		{
			model.RotateAxis(  -90*DEG2RAD, 1, 0, 0);
		}
		else if(i == 3)		// NEG_Y
		{
			model.RotateAxis( 90*DEG2RAD, 1, 0, 0);
		}
		else if(i == 4)		// POS_Z
		{
			model.RotateAxis( -180*DEG2RAD, 1, 0, 0);
		}
		else if(i == 5)		// NEG_Z
		{
			model.RotateAxis( -180*DEG2RAD, 0, 0, 1);
		}

		// Always draw stars. Since the stars are tiny they can be rendered as point sprites.
		// Unfortunately when the location of point sprites is off the screen
		// they get clipped on ATI cards.  On NVIDIA cards the point size is
		// taken into account before clipping.  So that means our larger point sprites
		// must be drawn as quads to support ATI cards.
		float starDotSize = paneSize / 2048.f;	// This is used more as a scaling factor than a size.
		RenderStars(starDotSize, *ari.re, projection, model, sunGlowTexture, pos);

		// Now draw galaxy cloud as quads
		if(!m_vStars.isEmpty())
		{
			ari.re->GLSL().GalaxyCloudShader().Select();
			ari.re->GLSL().GalaxyCloudShader().SetProjection(projection);
			ari.re->GLSL().GalaxyCloudShader().SetModelView(model);
			ari.re->GLSL().GalaxyCloudShader().SetTexture(glowTexture);
			ari.re->GLSL().GalaxyCloudShader().SetColor(m_GalaxyColor);

			AuPoint vRight(model[0], model[4], model[8]);
			AuPoint vUp(model[1], model[5], model[9]);
			AuPoint vPoint0;
			AuPoint vPoint1;
			AuPoint vPoint2;
			AuPoint vPoint3;
			const double fAdjustedSize = 1;

			// Create vertex locations, 6 vertices per star position because the quad is made with two triangles.
			int vertices = m_vStars.count()*6;
			GLfloat* starPos = new GLfloat[vertices*3];
			GLfloat* texCoord = new GLfloat[vertices*2];
			int starPosIdx = 0;
			int texCoordIdx = 0;
			for(QVector<galParticle>::const_iterator si = m_vStars.constBegin(); si != m_vStars.constEnd(); si++)
			{
				// Calculate vRight and vUp vectors that are consistent between panes of the sky box.
				AuPoint vN(-(*si).pos);
				vN.Unit();
				vN.ArbitraryAxis(vRight);
				vUp = vN.Cross(vRight);
				vUp.Unit();

				//-------------------------------------------------------------
				//
				// vPoint3                vPoint2
				//         +------------+
				//         |            |
				//         |     +      |
				//         |    *si     |
				//         |            |
				//         +------------+
				// vPoint0                vPoint1
				//
				// Now, build a quad around the center point (*si) based on the vRight and vUp vectors.
				// This will guarantee that the quad will be orthogonal to the view.
				//
				//-------------------------------------------------------------
				//const double fAdjustedSize = .5 + (*si).Length() / 250;
				vPoint0 = (*si).pos + ((-vRight - vUp) * fAdjustedSize);
				vPoint1 = (*si).pos + (( vRight - vUp) * fAdjustedSize);
				vPoint2 = (*si).pos + (( vRight + vUp) * fAdjustedSize);
				vPoint3 = (*si).pos + ((-vRight + vUp) * fAdjustedSize);

				// Triangle 1
				starPos[starPosIdx++] = vPoint0.x;
				starPos[starPosIdx++] = vPoint0.y;
				starPos[starPosIdx++] = vPoint0.z;
				texCoord[texCoordIdx++] = 0;
				texCoord[texCoordIdx++] = 0;

				starPos[starPosIdx++] = vPoint3.x;
				starPos[starPosIdx++] = vPoint3.y;
				starPos[starPosIdx++] = vPoint3.z;
				texCoord[texCoordIdx++] = 0;
				texCoord[texCoordIdx++] = 1;

				starPos[starPosIdx++] = vPoint2.x;
				starPos[starPosIdx++] = vPoint2.y;
				starPos[starPosIdx++] = vPoint2.z;
				texCoord[texCoordIdx++] = 1;
				texCoord[texCoordIdx++] = 1;

				// Triangle 2
				starPos[starPosIdx++] = vPoint2.x;
				starPos[starPosIdx++] = vPoint2.y;
				starPos[starPosIdx++] = vPoint2.z;
				texCoord[texCoordIdx++] = 1;
				texCoord[texCoordIdx++] = 1;

				starPos[starPosIdx++] = vPoint1.x;
				starPos[starPosIdx++] = vPoint1.y;
				starPos[starPosIdx++] = vPoint1.z;
				texCoord[texCoordIdx++] = 1;
				texCoord[texCoordIdx++] = 0;

				starPos[starPosIdx++] = vPoint0.x;
				starPos[starPosIdx++] = vPoint0.y;
				starPos[starPosIdx++] = vPoint0.z;
				texCoord[texCoordIdx++] = 0;
				texCoord[texCoordIdx++] = 0;
			}

			AuGLVAO vao;
			vao.CreateGL(*ari.re, vertices, 2);

			vao.SelectGL();

			// bind buffer for vertices and copy data into buffer.
			ari.re->glBindBuffer(GL_ARRAY_BUFFER, vao.Buffer(0));
			ari.re->glBufferData(GL_ARRAY_BUFFER, vertices*3*sizeof(GLfloat), starPos, GL_STREAM_DRAW);
			ari.re->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);	// Describe the data in the buffer.

			// bind buffer for tex coords and copy data into buffer.
			ari.re->glBindBuffer(GL_ARRAY_BUFFER, vao.Buffer(1));
			ari.re->glBufferData(GL_ARRAY_BUFFER, vertices*2*sizeof(GLfloat), texCoord, GL_STREAM_DRAW);
			ari.re->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);	// Describe the data in the buffer.

			ari.re->glBindBuffer(GL_ARRAY_BUFFER, 0);

			vao.DrawGL(GL_TRIANGLES);
			vao.DeselectGL();

			// Delete the vertex array object. It is no longer needed because the display list has captured what it wants.
			vao.DeleteGL();

			delete [] starPos;
			delete [] texCoord;

			ari.re->GLSL().GalaxyCloudShader().Deselect();
		}

		// Draw the nebula.
		if(m_iParticles > 0)
		{
			GLuint nebTex = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "Ring", ":data/txAsteroids.png");

			model.Translate(trans);
			RenderNebula(distance, *ari.re, projection, model, nebTex);
		}
	}

	ari.ResetViewport();

	// Disable blending and other attributes now that drawing is done
	ari.re->glDisable(GL_BLEND);
	ari.re->glDepthMask(GL_TRUE);

	if(mipMap)
		ari.re->glGenerateMipmap(GL_TEXTURE_CUBE_MAP);

	// Cleanup frame buffer.
	ari.re->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X+0, 0, 0);
	ari.re->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_CUBE_MAP_POSITIVE_X+1, 0, 0);
	ari.re->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_CUBE_MAP_POSITIVE_X+2, 0, 0);
	ari.re->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT3, GL_TEXTURE_CUBE_MAP_POSITIVE_X+3, 0, 0);
	ari.re->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT4, GL_TEXTURE_CUBE_MAP_POSITIVE_X+4, 0, 0);
	ari.re->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT5, GL_TEXTURE_CUBE_MAP_POSITIVE_X+5, 0, 0);

	ari.re->glBindFramebuffer(GL_DRAW_FRAMEBUFFER, oldfbo);	// Unbind frame buffer

	ari.re->glDeleteFramebuffers(1, &fbo);
	//qDebug() << "auNebula::CreateSkyBox done";
}

void auNebula::RenderSkyBox(AuGLEffects& re, const AuMatrix4x4& projection, const AuMatrix4x4& model, float opacity)
{
	Q_UNUSED(projection);
	GLuint layerTex[2] = { m_img, 0 };
	float layerOpacity[2] = { opacity, 0.f };
	int layers = 1;
	const auNebulaBake* b = NebBakes().isEmpty() ? 0 : NebBakes().value(this, 0);
	if(b)
	{
		const GLuint prev = NebCubeValid(b->m_Prev) ? b->m_Prev : 0;
		float fade = b->m_Done ? (float)MIN(1., b->m_DoneAt.elapsed() / NEB_BAKE_FADE_MS) : 0.f;
		if(!prev)
		{
			if(!b->m_Done)
				return;
			layerOpacity[0] = opacity * fade;
		}
		else if(fade <= 0.f)
			layerTex[0] = prev;
		else if(fade < 1.f)
		{
			layerTex[0] = prev;
			layerOpacity[0] = opacity * (1.f - fade);
			layerTex[1] = m_img;
			layerOpacity[1] = opacity * fade;
			layers = 2;
		}
	}
	else if(StagedBake())
		NebSetShown(m_img, &re);
	else if(s_NebShown)
		NebSetShown(0, &re);
	if(!m_SkyBoxVAO.VAO())
	{
		// The skybox shader calculates texture coordinates from the position values of the vertices.
		AuGlobeLLTriList tris;
		tris.CreateGlobeTriangles(8);

		// Store count of triangles in the vertex array object.
		int vertices = tris.count()*3;

		// Copy surface triangles into gl array buffers.
		GLfloat* position = new GLfloat[vertices*3];	// 'in vec3 position' variable in the vertex shader.

		double radius = FeetPerParsec();
		unsigned int pidx = 0;
		for(AuGlobeLLTriList::const_iterator ti = tris.constBegin(); ti != tris.constEnd(); ti++)
		{
			// Calculate triangle vertex coordinates.
			AuPoint terCoord0 = (*ti).m_LL0.GlobeLocation(radius);
			AuPoint terCoord1 = (*ti).m_LL1.GlobeLocation(radius);
			AuPoint terCoord2 = (*ti).m_LL2.GlobeLocation(radius);

			// Vertex 0
			position[pidx++] = (float)terCoord0.x;
			position[pidx++] = (float)terCoord0.y;
			position[pidx++] = (float)terCoord0.z;

			// Vertex 1
			position[pidx++] = (float)terCoord2.x;
			position[pidx++] = (float)terCoord2.y;
			position[pidx++] = (float)terCoord2.z;

			// Vertex 2
			position[pidx++] = (float)terCoord1.x;
			position[pidx++] = (float)terCoord1.y;
			position[pidx++] = (float)terCoord1.z;
		}

		// Generate vertex array object with a buffer for each array.
		m_SkyBoxVAO.CreateGL(re, vertices, 1);

		m_SkyBoxVAO.SelectGL();

		// bind buffer for positions and copy data into buffer.
		re.glBindBuffer(GL_ARRAY_BUFFER, m_SkyBoxVAO.Buffer(0));
		re.glBufferData(GL_ARRAY_BUFFER, pidx*sizeof(GLfloat), position, GL_STATIC_DRAW);
		re.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

		re.glBindBuffer(GL_ARRAY_BUFFER, 0);

		m_SkyBoxVAO.DeselectGL();

		// OpenGL has the data now. I can discard my local buffers.
		delete [] position;
	}

	// Modulate the color of the skybox with the opacity value. This is a lot less work than blending since nothing is already
	// on the screen that we care to blend with.
	re.GLSL().SkyBoxShader().Select(projection);
	re.GLSL().SkyBoxShader().SetModelView(model);

	//re.glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
	re.glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
	GLboolean blend = GL_FALSE;
	GLint blendSrcRgb = GL_ONE, blendDstRgb = GL_ZERO, blendSrcA = GL_ONE, blendDstA = GL_ZERO;
	if(layers > 1)
	{
		blend = re.glIsEnabled(GL_BLEND);
		re.glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrcRgb);
		re.glGetIntegerv(GL_BLEND_DST_RGB, &blendDstRgb);
		re.glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendSrcA);
		re.glGetIntegerv(GL_BLEND_DST_ALPHA, &blendDstA);
	}
	for(int layer=0; layer<layers; layer++)
	{
		if(layer == 1)
		{
			re.glEnable(GL_BLEND);
			re.glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
		}
		re.GLSL().SkyBoxShader().SetOpacity(layerOpacity[layer]);
		re.GLSL().SkyBoxShader().SetTexture(layerTex[layer]);
		m_SkyBoxVAO.SelectGL();
		m_SkyBoxVAO.DrawGL(GL_TRIANGLES);
		m_SkyBoxVAO.DeselectGL();
	}
	if(layers > 1)
	{
		if(!blend)
			re.glDisable(GL_BLEND);
		re.glBlendFuncSeparate(blendSrcRgb, blendDstRgb, blendSrcA, blendDstA);
	}
	//re.glDisable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
	//re.glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

	re.GLSL().SkyBoxShader().Deselect();
}

void auNebula::Swap(float num1, float num2)
{
	float fStore = num1;
	num1 = num2;
	num2 = fStore;
}

// 
void auNebula::ChooseOrder()
{
	// There are 24 different combinations we can make with the 4 numbers
	// Right now we are only doing 6 of those combinations.
	int iCombo = m_Dice.Roll(1, 6);
	switch(iCombo)
	{
		case 2:
			if(fabs(m_fC) > 1.125)
				Swap(m_fC, m_fD);
			break;
		case 3:
			Swap(m_fB, m_fC);
			break;
		case 4:
			if(m_fB > 0)
			{
				Swap(m_fB, m_fC);
				Swap(m_fB, m_fD);
			}
			break;
		case 5:
			Swap(m_fB, m_fD);
			Swap(m_fB, m_fC);
			break;
		case 6:
			Swap(m_fB, m_fD);
			break;
		default:
			break;
	}
}

// Create the Nebula model.
// Remember that the model will be viewed from six different angles,
// Front, Back, Top, Bottom, Left, and Right.  This will create the six textures
// to use for the sky box in the scene.  You can have all 4 values be randomly
// generated rather than use the method below.  Beware though, because most of the time
// the values converge and you end up with congested points rather than a cloudy
// like substance.  This current method tries to eliminate the possibility of that
// type of occurrence by generating 1 random number and perturbing that value
// for the other values in the algorithm.  This method has given the best
// results in terms of nebula that do not converge to congested points.
void auNebula::CreateNebula()
{
	AuPoint oldPos;
	AuPoint nuPos;
	// Note we generate random FLOATS because
	// a .1 difference between any of the numbers changes
	// the overall result.
	m_Dice.Seed(m_Seed);
	m_fB = m_Dice.RandomMinMax(-3, 3, m_fTotalMax);
	if(m_fB < 0 && m_fB > -0.5)
		m_fB = m_fB-m_Dice.RandomMinMax(.5, .875, m_fTotalMax);
	if(m_fB > 0 && m_fB < 0.5)
		m_fB = m_fB+m_Dice.RandomMinMax(.5, .875, m_fTotalMax);
	m_fA = fabs(m_fB)+1.5;
	if(m_fA > 3)
		m_fA = 3;
	float fRand = m_Dice.RandomMinMax(0, 2, m_fTotalMax);
	if(fRand <= 1)
		m_fA = -m_fA;
	if(fRand < .25)
	{
		m_fD = -m_fA;
		m_fC = -m_fB;
	}
	else if(fRand < .5)
	{
		m_fD = m_fA;
		m_fC = -m_fB;
	}
	else if(fRand < .75)
	{
		m_fD = -m_fA;
		m_fC = m_fB;
	}
	else
	{
		m_fD = m_fA;
		m_fC = m_fB;
	}

	// Now randomly order them, sometimes there is no change
	ChooseOrder();

	m_fMaxSpeed = 0;
	m_fMaxAngle = 0;
	for(int i=0; i<m_iParticles; i++)
	{
		nuPos.x = sin(m_fA * oldPos.y) - oldPos.z * cos(m_fB * oldPos.x);
		nuPos.y = oldPos.z * sin(m_fC * oldPos.x) - cos(m_fD * oldPos.y);
		nuPos.z = sin(oldPos.x);
		float speed = nuPos.Distance(oldPos);	// Distance between the current and last point
		float angle = 0;
		if(i != 0 && i != m_iParticles-2)
		{
			// Law of cosines
			// b^2 = a^2 + c^2 - 2ac * cos(B)
			float c = oldPos.Distance(nuPos);
			AuPoint nextPos;
			nextPos.x = sin(m_fA * nuPos.y) - nuPos.z * cos(m_fB * nuPos.x);
			nextPos.y = nuPos.z * sin(m_fC * nuPos.x) - cos(m_fD * nuPos.y);
			nextPos.z = sin(nuPos.x);
			float a = nuPos.Distance(nextPos);
			float b = oldPos.Distance(nextPos);
			float acosNum = ( b*b - a*a - c*c ) / (-2*a*c);
			angle = acos(acosNum);
		}
		nebParticle nuParticle;
		nuParticle.r = 1;
		nuParticle.g = 1;
		nuParticle.b = 1;
		nuParticle.pos = nuPos;
		nuParticle.speed = speed;
		nuParticle.angle = angle;
		if(m_fMaxSpeed < speed)
			m_fMaxSpeed = speed;
		if(m_fMaxAngle < angle)
			m_fMaxAngle = angle;
		m_Dimensions = m_Dimensions.Max(nuPos);
		m_vNebula.append(nuParticle);	// Add Particle to list
		oldPos = nuPos;				// Keep last position for next pass
	}

	// Create starry background for nebula
	if(m_iStars == 0)
	{
		// We are not drawing any background stars in our galaxy
		// Instead draw the gackground stars in the Universe
		// This number of stars is always the same
		for(int i=0; i<10000; i++)
		{
			// getRandomVector returns a number between -1 and 1
			AuPoint vect = GetRandomVector();
			m_vUniStars.append(vect);
		}
	}
	else
	{
		for (int i=0; i<m_iStars; i++)
		{
			// getRandomVector returns a number between -1 and 1
			galParticle nuParticle;
			nuParticle.pos = GetRandomVector();
			m_vStars.append(nuParticle);
		}
	}

	// Calculate Color
	CalculateColor();
}

void auNebula::CalculateColor()
{
	if(m_vNebula.isEmpty())
	{
		m_CloudColor = QColor(0,0,0);
		return;
	}

	// Calculate Base Color
	double r = 0;
	double g = 0;
	double b = 0;
	float fDiv = .01f;
	float fMod = .005f;
	float fFact = .25f;
	if(m_iColor == 0)			// Green and Blue
	{
		// skybox blue and light green, nebula teal.
		r = fFact*fDiv;
		g = fDiv;
		b = fMod;
	}
	else if(m_iColor == 1)		// Light Green and Light Blue
	{
		// skybox green and light blue, nebula teal.
		r = fFact*fDiv;
		g = fMod;
		b = fDiv;
	}
	else if(m_iColor == 2)		// Light Pink, Light Purple, and Blue
	{
		// skybox blue and purple, nebula magenta
		r = fDiv;
		g = fFact*fDiv;
		b = fMod;
	}
	else if(m_iColor == 3)		// Dark Pink, Dark Purple, and Red
	{
		// skybox red and purple, nebula magenta
		r = fMod;
		g = fFact*fDiv;
		b = fDiv;
	}
	else if(m_iColor == 4)		// Yellow-Green and Yellow-Orange
	{
		// skybox green and yellow, nebula yellow
		r = fDiv;
		g = fMod;
		b = fFact*fDiv;
	}
	else if(m_iColor == 5)		// Yellow-Green and Red-Orange
	{
		// skybox red and yellow, nebula yellow
		r = fMod;
		g = fDiv;
		b = fFact*fDiv;
	}

	float Rd = 0;
	float Gd = 0;
	float Bd = 0;
	//int Ad = 0;
	const float kR = 1.f;
	const float kG = 1.f;
	const float kB = 1.f;
	const float kA = 1.f;

	for(QVector<nebParticle>::iterator it = m_vNebula.begin(); it != m_vNebula.end(); it++)
	{
		float angleCol = (*it).angle/m_fMaxAngle;
		float speedCol = (*it).speed/m_fMaxSpeed;
		if(m_bReverseColor)
		{
			angleCol = 1-angleCol;
			speedCol = 1-speedCol;
		}

		if(m_iColor == 0)			// Green and Blue
		{
			(*it).r = angleCol*r;
			(*it).g = speedCol*g;
			(*it).b = b;
		}
		else if(m_iColor == 1)		// Light Green and Light Blue
		{
			(*it).r = angleCol*r;
			(*it).g = g;
			(*it).b = speedCol*b;
		}
		else if(m_iColor == 2)		// Light Pink, Light Purple, and Blue
		{
			(*it).r = speedCol*r;
			(*it).g = angleCol*g;
			(*it).b = b;
		}
		else if(m_iColor == 3)		// Dark Pink, Dark Purple, and Red
		{
			(*it).r = r;
			(*it).g = angleCol*g;
			(*it).b = speedCol*b;
		}
		else if(m_iColor == 4)		// Yellow-Green and Yellow-Orange
		{
			(*it).r = speedCol*r;
			(*it).g = g;
			(*it).b = angleCol*b;
		}
		else if(m_iColor == 5)		// Yellow-Green and Red-Orange
		{
			(*it).r = r;
			(*it).g = speedCol*g;
			(*it).b = angleCol*b;
		}

		if(Rd >= kR || Gd >= kG || Bd >= kB)
			continue;

		// Calculate source color.
		// Mimic glBlend with glBlendFunc(GL_SRC_ALPHA, GL_ONE)
		float Rs = (*it).r;
		float Gs = (*it).g;
		float Bs = (*it).b;
		float As = .01f;

		// GL_SRC_ALPHA source scaling factors.
		float sR = As/kA;
		float sG = As/kA;
		float sB = As/kA;

		Rd = Rs*sR + Rd;
		if(Rd > kR)
			Rd = kR;

		Gd = Gs*sG + Gd;
		if(Gd > kG)
			Gd = kG;

		Bd = Bs*sB + Bd;
		if(Bd > kB)
			Bd = kB;
	}

	//qDebug() << "cloudColor" << Rd << Gd << Bd;
	m_CloudColor.setRgbF(Rd, Gd, Bd);
}

void auNebula::RenderNebula(double distance, AuGLEffects& re, const AuMatrix4x4& projection, const AuMatrix4x4& model,
		GLuint texture)
{
	if(m_vNebula.isEmpty())
		return;

	// Draw Nebula
	float fAdjustedSize = m_fParticleSize - m_fParticleSize*(distance/FARPOINT);

	re.GLSL().NebulaShader().Select();
	re.GLSL().NebulaShader().SetProjectionModelView(projection * model);
	re.GLSL().NebulaShader().SetTexture(texture);

	// Draw Nebula
	AuPoint vRight(model[0], model[4], model[8]);
	AuPoint vUp(model[1], model[5], model[9]);
	AuPoint vPoint0;
	AuPoint vPoint1;
	AuPoint vPoint2;
	AuPoint vPoint3;
	AuPoint vCenter;
	fAdjustedSize = 4.0f/300.0f;

	// Construct vertex, tex coord, and color data.
	const int vertices = m_vNebula.count() * 6;					// Number of vertices we will be creating for quads (2 tris each).
	GLfloat* nebPos = new GLfloat[vertices*3];					// vertices
	int nebPosIdx = 0;
	GLfloat* nebCol = new GLfloat[vertices*3];					// colors
	int nebColIdx = 0;
	GLfloat* nebTex = new GLfloat[vertices*2];					// texture coords
	int nebTexIdx = 0;
	for(QVector<nebParticle>::const_iterator ni = m_vNebula.constBegin(); ni != m_vNebula.constEnd(); ni++)
	{
		//-------------------------------------------------------------
		//
		// vPoint3                vPoint2
		//         +------------+
		//         |            |
		//         |     +      |
		//         |    *ni     |
		//         |            |
		//         +------------+
		// vPoint0                vPoint1
		//
		// Now, build a quad around the center point based on the vRight 
		// and vUp vectors. This will guarantee that the quad will be 
		// orthogonal to the view.
		//
		//-------------------------------------------------------------
		vPoint0 = (*ni).pos + ((-vRight - vUp) * fAdjustedSize );
		vPoint1 = (*ni).pos + (( vRight - vUp) * fAdjustedSize );
		vPoint2 = (*ni).pos + (( vRight + vUp) * fAdjustedSize );
		vPoint3 = (*ni).pos + ((-vRight + vUp) * fAdjustedSize );

		// Vertex
		nebPos[nebPosIdx++] = vPoint0.x;
		nebPos[nebPosIdx++] = vPoint0.y;
		nebPos[nebPosIdx++] = vPoint0.z;

		nebCol[nebColIdx++] = (*ni).r;
		nebCol[nebColIdx++] = (*ni).g;
		nebCol[nebColIdx++] = (*ni).b;

		nebTex[nebTexIdx++] = 0;
		nebTex[nebTexIdx++] = 0;

		// Vertex
		nebPos[nebPosIdx++] = vPoint3.x;
		nebPos[nebPosIdx++] = vPoint3.y;
		nebPos[nebPosIdx++] = vPoint3.z;

		nebCol[nebColIdx++] = (*ni).r;
		nebCol[nebColIdx++] = (*ni).g;
		nebCol[nebColIdx++] = (*ni).b;

		nebTex[nebTexIdx++] = 0;
		nebTex[nebTexIdx++] = 1;

		// Vertex
		nebPos[nebPosIdx++] = vPoint2.x;
		nebPos[nebPosIdx++] = vPoint2.y;
		nebPos[nebPosIdx++] = vPoint2.z;

		nebCol[nebColIdx++] = (*ni).r;
		nebCol[nebColIdx++] = (*ni).g;
		nebCol[nebColIdx++] = (*ni).b;

		nebTex[nebTexIdx++] = 1;
		nebTex[nebTexIdx++] = 1;

		// Vertex
		nebPos[nebPosIdx++] = vPoint2.x;
		nebPos[nebPosIdx++] = vPoint2.y;
		nebPos[nebPosIdx++] = vPoint2.z;

		nebCol[nebColIdx++] = (*ni).r;
		nebCol[nebColIdx++] = (*ni).g;
		nebCol[nebColIdx++] = (*ni).b;

		nebTex[nebTexIdx++] = 1;
		nebTex[nebTexIdx++] = 1;

		// Vertex
		nebPos[nebPosIdx++] = vPoint1.x;
		nebPos[nebPosIdx++] = vPoint1.y;
		nebPos[nebPosIdx++] = vPoint1.z;

		nebCol[nebColIdx++] = (*ni).r;
		nebCol[nebColIdx++] = (*ni).g;
		nebCol[nebColIdx++] = (*ni).b;

		nebTex[nebTexIdx++] = 1;
		nebTex[nebTexIdx++] = 0;

		// Vertex
		nebPos[nebPosIdx++] = vPoint0.x;
		nebPos[nebPosIdx++] = vPoint0.y;
		nebPos[nebPosIdx++] = vPoint0.z;

		nebCol[nebColIdx++] = (*ni).r;
		nebCol[nebColIdx++] = (*ni).g;
		nebCol[nebColIdx++] = (*ni).b;

		nebTex[nebTexIdx++] = 0;
		nebTex[nebTexIdx++] = 0;
	}

	// Generate vertex array(s) for this object. We only need one.
	AuGLVAO vao;
	vao.CreateGL(re, vertices, 3);

	vao.SelectGL();

	// bind buffer for vertices and copy data into buffer.
	re.glBindBuffer(GL_ARRAY_BUFFER, vao.Buffer(0));
	re.glBufferData(GL_ARRAY_BUFFER, vertices*3*sizeof(GLfloat), nebPos, GL_STREAM_DRAW);
	re.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

	// bind buffer for tex coords and copy data into buffer.
	re.glBindBuffer(GL_ARRAY_BUFFER, vao.Buffer(1));
	re.glBufferData(GL_ARRAY_BUFFER, vertices*2*sizeof(GLfloat), nebTex, GL_STREAM_DRAW);
	re.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

	// bind buffer for tex coords and copy data into buffer.
	re.glBindBuffer(GL_ARRAY_BUFFER, vao.Buffer(2));
	re.glBufferData(GL_ARRAY_BUFFER, vertices*3*sizeof(GLfloat), nebCol, GL_STREAM_DRAW);
	re.glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

	re.glBindBuffer(GL_ARRAY_BUFFER, 0);

	vao.DrawGL(GL_TRIANGLES);
	vao.DeselectGL();

	// Delete the vertex array object. It is no longer needed because the display list has captured what it wants.
	vao.DeleteGL();

	delete [] nebPos;
	delete [] nebTex;
	delete [] nebCol;

	re.GLSL().NebulaShader().Deselect();
}

void auNebula::RenderStars(float starDotSize, AuGLEffects& re, const AuMatrix4x4& projection, const AuMatrix4x4& model,
		GLuint texture, const AuPoint& pos)
{
	float sds2 = starDotSize * starDotSize;
	re.glEnable(GL_PROGRAM_POINT_SIZE); 

	// Draw Universe Stars
	if(!m_vUniStars.isEmpty())
	{
		re.GLSL().FarStarShader().Select();
		re.GLSL().FarStarShader().SetProjectionModelView(projection * model);
		re.GLSL().FarStarShader().SetSize(sds2 * 1.5);
		re.GLSL().FarStarShader().SetTexture(texture);

		// Create vertex locations.
		int vertices = m_vUniStars.count();
		GLfloat* uniStarPos = new GLfloat[vertices*3];
		int uniStarPosIdx = 0;
		for(QVector<AuPoint>::const_iterator si = m_vUniStars.constBegin(); si != m_vUniStars.constEnd(); si++)
		{
			uniStarPos[uniStarPosIdx++] = (*si).x;
			uniStarPos[uniStarPosIdx++] = (*si).y;
			uniStarPos[uniStarPosIdx++] = (*si).z;
		}

		AuGLVAO vao;
		vao.CreateGL(re, vertices, 1);

		vao.SelectGL();

		// bind buffer for vertices and copy data into buffer.
		re.glBindBuffer(GL_ARRAY_BUFFER, vao.Buffer(0));
		re.glBufferData(GL_ARRAY_BUFFER, vertices*3*sizeof(GLfloat), uniStarPos, GL_STREAM_DRAW);
		re.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);	// Describe the data in the buffer.

		re.glBindBuffer(GL_ARRAY_BUFFER, 0);

		vao.DrawGL(GL_POINTS);
		vao.DeselectGL();

		// Delete the vertex array object. It is no longer needed because the display list has captured what it wants.
		vao.DeleteGL();

		delete [] uniStarPos;

		re.GLSL().FarStarShader().Deselect();
	}

	// Draw Galaxy Stars
	if(!m_vStars.isEmpty())
	{
		re.GLSL().GalaxyStarShader().Select();
		re.GLSL().GalaxyStarShader().SetProjection(projection);
		re.GLSL().GalaxyStarShader().SetModelView(model);
		re.GLSL().GalaxyStarShader().SetSize(starDotSize * 4);
		re.GLSL().GalaxyStarShader().SetTexture(texture);

		// Calculate distance at which intensity reaches the minimum.
		double gd = pos.Length();		// Distance to the galactic core, in sectors.
		double c = cos(pos.PolarIncline());
		double i = AuNoise::Cosine_Interpolate(m_CoreRadPc/10, m_GalaxyRadPc/10, c);
		//qDebug() << "gd dist to core in sectors" << gd << "c" << c << "i" << i;
		re.GLSL().GalaxyStarShader().SetIntensityDistance(gd + i, gd - i);		// Near and far distances for intensity ranges.
		float iMin = .05f;
		float iMax = .4f*sds2;
		float tMin = .25f;
		float tMax = .5f/sds2;
		re.GLSL().GalaxyStarShader().SetIntensityRanges(iMin,iMax, tMin,tMax);	// Ranges of intensity and transparency.

		// Create vertex locations.
		int vertices = m_vStars.count();
		GLfloat* galaxyStarPos = new GLfloat[vertices*3];
		int galaxyStarPosIdx = 0;
		for(QVector<galParticle>::const_iterator si = m_vStars.constBegin(); si != m_vStars.constEnd(); si++)
		{
			galaxyStarPos[galaxyStarPosIdx++] = (*si).pos.x;
			galaxyStarPos[galaxyStarPosIdx++] = (*si).pos.y;
			galaxyStarPos[galaxyStarPosIdx++] = (*si).pos.z;
		}

		AuGLVAO vao;
		vao.CreateGL(re, vertices, 1);

		vao.SelectGL();

		// bind buffer for vertices and copy data into buffer.
		re.glBindBuffer(GL_ARRAY_BUFFER, vao.Buffer(0));
		re.glBufferData(GL_ARRAY_BUFFER, m_vStars.size()*3*sizeof(GLfloat), galaxyStarPos, GL_STREAM_DRAW);
		re.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);	// Describe the data in the buffer.

		re.glBindBuffer(GL_ARRAY_BUFFER, 0);

		vao.DrawGL(GL_POINTS);
		vao.DeselectGL();

		// Delete the vertex array object. It is no longer needed because the display list has captured what it wants.
		vao.DeleteGL();

		delete [] galaxyStarPos;

		re.GLSL().GalaxyStarShader().Deselect();
	}

	re.glDisable(GL_PROGRAM_POINT_SIZE); 
}

AuPoint auNebula::GetRandomVector()
{
	AuPoint vVector;

	// Pick a random Z between -1.0f and 1.0f.
	vVector.z = m_Dice.RandomMinMax( -1.0f, 1.0f );

	// Get radius of this circle
	float radius = (float)sqrt(1 - vVector.z * vVector.z);

	// Pick a random point on a circle.
	float t = m_Dice.RandomMinMax( -PIf, PIf );

	// Compute matching X and Y for our Z.
	vVector.x = (float)cosf(t) * radius;
	vVector.y = (float)sinf(t) * radius;

	return vVector;
}

bool auNebula::StagedBake()
{
	static AuTimedSetting s_SettingTimed("/Settings/BackdropBake", 1);
	return s_SettingTimed.Value() != 0;
}

GLuint auNebula::SkyBoxTextureShown() const
{
	const auNebulaBake* b = NebBakes().isEmpty() ? 0 : NebBakes().value(this, 0);
	if(b && !b->m_Done && NebCubeValid(b->m_Prev))
		return b->m_Prev;
	return m_img;
}

QByteArray auNebula::BakeKey(const AuPoint& pos, unsigned int paneSize, bool mipMap) const
{
	QByteArray head;
	{
		QDataStream ds(&head, QIODevice::WriteOnly);
		ds << QString(NEB_BAKE_VERSION) << pos.x << pos.y << pos.z << (quint32)paneSize << mipMap << (qint32)m_iParticles
				<< (qint32)m_iStars << (qint32)m_Seed << (qint32)m_iColor << m_bReverseColor << (qint32)m_Type
				<< m_Center.x << m_Center.y << m_Center.z << (quint32)m_GalaxyColor.rgba() << m_fParticleSize
				<< m_CoreRadPc << m_GalaxyRadPc << (qint32)m_vStars.count() << (qint32)m_vUniStars.count()
				<< (qint32)m_vNebula.count() << (qint32)m_BakedNebulaMode << (qint32)m_BakedNebulaQuality;
	}
	QCryptographicHash hash(QCryptographicHash::Md5);
	hash.addData(head);
	QVector<double> xyz;
	xyz.reserve((m_vStars.count() + m_vUniStars.count()) * 3);
	for(QVector<galParticle>::const_iterator si = m_vStars.constBegin(); si != m_vStars.constEnd(); si++)
		xyz << (*si).pos.x << (*si).pos.y << (*si).pos.z;
	for(QVector<AuPoint>::const_iterator ui = m_vUniStars.constBegin(); ui != m_vUniStars.constEnd(); ui++)
		xyz << (*ui).x << (*ui).y << (*ui).z;
	hash.addData((const char*)xyz.constData(), xyz.size() * (int)sizeof(double));
	return hash.result().toHex();
}

void auNebula::CreateSkyBoxStaged(AuAtomRenderInfo& ari, const AuPoint& pos, unsigned int paneSize, bool mipMap)
{
	AuGLEffects& re = *ari.re;
	CreateNebula();

	switch(m_Type)
	{
	case 0:
		m_fTotalMax = (float)0xcfffffff;	// More swirly
		break;
	case 1:
		m_fTotalMax = (float)0xafffffff;
		break;
	case 2:
		m_fTotalMax = (float)0x8fffffff;
		break;
	case 4:
		m_fTotalMax = (float)0x6fffffff;
		break;
	case 5:
		m_fTotalMax = (float)0x4fffffff;
		break;
	case 6:
		m_fTotalMax = (float)0x2fffffff;	// More cloudy
		break;
	default:
		break;
	}

	NebForget(this, &re);
	if(m_img)
	{
		NebDropCube(m_img, &re);
		m_img = 0;
	}

	QString file;
	if(paneSize <= NEB_BAKE_DISK_PANE)
		file = g_Au.CacheApp() + "/backdrop/" + QString::fromLatin1(BakeKey(pos, paneSize, mipMap)) + ".cube";
	QByteArray raw;
	if(!file.isEmpty() && NebReadCube(file, paneSize, raw))
	{
		m_img = NebNewCube(re, paneSize, mipMap, raw.constData());
		return;
	}

	auNebulaBake* b = new auNebulaBake;
	b->m_PaneSize = paneSize;
	b->m_MipMap = mipMap;
	b->m_Pos = pos;
	b->m_Trans = m_Center - pos;
	b->m_Distance = pos.Distance(m_Center);
	b->m_File = file;
	b->m_GlowTexture = re.CreateTextureFromBitmap(STATIC_TEXTURE_ID, "StarGlow", ":data/smoketransparent.png",
			GL_LINEAR, GL_LINEAR, false, 2);
	b->m_SunGlowTexture = re.CreateTextureFromBitmap(STATIC_TEXTURE_ID, "StarSpriteDot", ":data/StarSpriteDot.png",
			GL_LINEAR, GL_LINEAR, false, 2);
	if(m_iParticles > 0)
		b->m_NebulaTexture = re.CreateTextureFromBitmap(STATIC_TEXTURE_ID, "Ring", ":data/txAsteroids.png");

	m_img = NebNewCube(re, paneSize, mipMap, 0);
	b->m_Fbo = NebMakeFbo(re, m_img);
	if(!b->m_Fbo)
	{
		delete b;
		NebLog("sky box framebuffer incomplete");
		return;
	}
	NebPauseOthers(this, re);
	if(NebCubeValid(s_NebShown) && s_NebShown != m_img)
	{
		b->m_Prev = s_NebShown;
		NebBorrow(b->m_Prev);
	}
	b->m_Started.start();
	NebBakes().insert(this, b);
}

void auNebula::ContinueSkyBox(AuAtomRenderInfo& ari)
{
	QHash<const auNebula*, auNebulaBake*>::iterator bi = NebBakes().find(this);
	if(bi == NebBakes().end())
		return;
	auNebulaBake* b = *bi;
	AuGLEffects& re = *ari.re;
	if(b->m_Done)
	{
		if(b->m_DoneAt.elapsed() >= NEB_BAKE_FADE_MS)
		{
			NebSetShown(m_img, &re);
			NebRelease(b->m_Prev, &re);
			b->m_Prev = 0;
		}
		NebSaveStep(re, *b, m_img);
		if(b->m_DoneAt.elapsed() >= NEB_BAKE_FADE_MS && (b->m_SaveFace < 0 || b->m_SaveFace >= 6))
		{
			NebBakes().erase(bi);
			delete b;
		}
		return;
	}

	if(b->m_SinceLast.isValid())
	{
		qint64 period = b->m_SinceLast.elapsed();
		if(b->m_MinPeriod < 0 || period < b->m_MinPeriod)
			b->m_MinPeriod = period;
		if(period > MAX((qint64)(2 * b->m_MinPeriod), (qint64)NEB_BAKE_SLOW_MS) && b->m_Started.elapsed() < NEB_BAKE_SHRINK_MS)
		{
			b->m_GalaxyBudget = MAX(b->m_GalaxyBudget / 2, 256);
			b->m_NebulaBudget = MAX(b->m_NebulaBudget / 2, 2048);
		}
		else if(period < MAX((qint64)(b->m_MinPeriod + b->m_MinPeriod / 2), (qint64)NEB_BAKE_FAST_MS))
		{
			b->m_GalaxyBudget = MIN(1 << 16, b->m_GalaxyBudget + b->m_GalaxyBudget / 4);
			b->m_NebulaBudget = MIN(1 << 16, b->m_NebulaBudget + b->m_NebulaBudget / 4);
		}
	}
	b->m_SinceLast.start();
	QElapsedTimer cpu;
	cpu.start();

	if(!b->m_Fbo)
	{
		b->m_Fbo = NebMakeFbo(re, m_img);
		if(!b->m_Fbo)
		{
			NebLog("sky box framebuffer incomplete");
			NebForget(this, &re);
			return;
		}
		NebPauseOthers(this, re);
		b->m_Face = 0;
		b->m_Phase = 0;
		b->m_Next = 0;
		if(!b->m_Prev && NebCubeValid(s_NebShown) && s_NebShown != m_img)
		{
			b->m_Prev = s_NebShown;
			NebBorrow(b->m_Prev);
		}
	}

	GLint oldFbo = 0, viewport[4] = { 0, 0, 0, 0 }, blendSrcRgb = GL_ONE, blendDstRgb = GL_ZERO, blendSrcA = GL_ONE,
			blendDstA = GL_ZERO;
	GLboolean depthMask = GL_TRUE;
	GLfloat clearColor[4] = { 0, 0, 0, 0 };
	re.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldFbo);
	re.glGetIntegerv(GL_VIEWPORT, viewport);
	re.glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrcRgb);
	re.glGetIntegerv(GL_BLEND_DST_RGB, &blendDstRgb);
	re.glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendSrcA);
	re.glGetIntegerv(GL_BLEND_DST_ALPHA, &blendDstA);
	re.glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
	re.glGetFloatv(GL_COLOR_CLEAR_VALUE, clearColor);
	const GLboolean blend = re.glIsEnabled(GL_BLEND);
	const GLboolean scissor = re.glIsEnabled(GL_SCISSOR_TEST);

	re.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, b->m_Fbo);
	re.glViewport(0, 0, b->m_PaneSize, b->m_PaneSize);
	re.glDisable(GL_SCISSOR_TEST);
	re.glDepthMask(GL_FALSE);
	re.glEnable(GL_BLEND);
	re.glBlendFunc(GL_SRC_ALPHA, GL_ONE);

	AuMatrix4x4 projection;
	projection.Perspective(90*DEG2RAD, 1, .1, 100000);
	int galaxyLeft = b->m_GalaxyBudget;
	int nebulaLeft = b->m_NebulaBudget;
	while(b->m_Face < 6 && cpu.elapsed() < NEB_BAKE_CPU_MS)
	{
		re.glDrawBuffer(GL_COLOR_ATTACHMENT0 + b->m_Face);
		const AuMatrix4x4 model = NebFaceModel(b->m_Face);
		if(b->m_Phase == 0)
		{
			re.glClearColor(0,0,0,1);
			re.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
			RenderStars(b->m_PaneSize / 2048.f, re, projection, model, b->m_SunGlowTexture, b->m_Pos);
			b->m_Phase = 1;
			b->m_Next = 0;
		}
		else if(b->m_Phase == 1)
		{
			int quads = m_vStars.count();
			if(quads && !b->m_GalaxyMade)
			{
				MakeGalaxyCloudVAO(re, b->m_GalaxyVAO);
				b->m_GalaxyMade = true;
				continue;
			}
			if(b->m_Next < quads)
			{
				if(galaxyLeft <= 0)
					break;
				int n = MIN(galaxyLeft, quads - b->m_Next);
				re.GLSL().GalaxyCloudShader().Select();
				re.GLSL().GalaxyCloudShader().SetProjection(projection);
				re.GLSL().GalaxyCloudShader().SetModelView(model);
				re.GLSL().GalaxyCloudShader().SetTexture(b->m_GlowTexture);
				re.GLSL().GalaxyCloudShader().SetColor(m_GalaxyColor);
				const GLint first = b->m_Next * 6;
				const GLsizei count = n * 6;
				b->m_GalaxyVAO.SelectGL();
				b->m_GalaxyVAO.DrawGLRanges(&first, &count, 1);
				b->m_GalaxyVAO.DeselectGL();
				re.GLSL().GalaxyCloudShader().Deselect();
				galaxyLeft -= n;
				b->m_Next += n;
			}
			if(b->m_Next >= quads)
			{
				b->m_Phase = 2;
				b->m_Next = 0;
			}
		}
		else if(b->m_Phase == 4)
		{
			if(!m_NebVolumeBuilt)
				BuildNebulaVolume(re);
			if(!m_NebVolumeTex)
				b->m_Phase = 3;
			else
			{
				if(nebulaLeft <= 0)
					break;
				int pane = (int)b->m_PaneSize;
				int n = MIN(MAX(pane/8, 16), pane - b->m_Next);
				RenderNebulaVolume(re, model, b->m_Trans, b->m_Next, n, pane);
				nebulaLeft = 0;
				b->m_Next += n;
				if(b->m_Next >= pane)
					b->m_Phase = 3;
			}
		}
		else if(b->m_Phase == 2)
		{
			int quads = m_iParticles > 0 ? m_vNebula.count() : 0;
			if(b->m_Next < quads)
			{
				if(nebulaLeft <= 0)
					break;
				int n = MIN(nebulaLeft, quads - b->m_Next);
				AuMatrix4x4 nebulaModel(model);
				nebulaModel.Translate(b->m_Trans);
				RenderNebulaRange(b->m_Distance, re, projection, nebulaModel, b->m_NebulaTexture, b->m_Next, n);
				nebulaLeft -= n;
				b->m_Next += n;
			}
			if(b->m_Next >= quads)
			{
				b->m_Phase = m_BakedNebulaMode == 1 && quads > 0 ? 4 : 3;
				b->m_Next = 0;
			}
		}
		else
		{
			b->m_Face++;
			b->m_Phase = 0;
			b->m_Next = 0;
		}
	}

	re.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, oldFbo);
	re.glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
	if(scissor)
		re.glEnable(GL_SCISSOR_TEST);
	if(!blend)
		re.glDisable(GL_BLEND);
	re.glBlendFuncSeparate(blendSrcRgb, blendDstRgb, blendSrcA, blendDstA);
	re.glDepthMask(depthMask);
	re.glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
	if(b->m_Face >= 6)
		NebFinish(re, *b, m_img);
}

void auNebula::MakeGalaxyCloudVAO(AuGLEffects& re, AuGLVAO& vao) const
{
	AuPoint vRight;
	AuPoint vUp;
	AuPoint vPoint0;
	AuPoint vPoint1;
	AuPoint vPoint2;
	AuPoint vPoint3;
	double fAdjustedSize = 1;

	int vertices = m_vStars.count()*6;
	QVector<GLfloat> starPos(vertices*3);
	QVector<GLfloat> texCoord(vertices*2);
	int starPosIdx = 0;
	int texCoordIdx = 0;
	for(QVector<galParticle>::const_iterator si = m_vStars.constBegin(); si != m_vStars.constEnd(); si++)
	{
		AuPoint vN(-(*si).pos);
		vN.Unit();
		vN.ArbitraryAxis(vRight);
		vUp = vN.Cross(vRight);
		vUp.Unit();

		vPoint0 = (*si).pos + ((-vRight - vUp) * fAdjustedSize);
		vPoint1 = (*si).pos + (( vRight - vUp) * fAdjustedSize);
		vPoint2 = (*si).pos + (( vRight + vUp) * fAdjustedSize);
		vPoint3 = (*si).pos + ((-vRight + vUp) * fAdjustedSize);

		const AuPoint* corners[6] = { &vPoint0, &vPoint3, &vPoint2, &vPoint2, &vPoint1, &vPoint0 };
		static const GLfloat tex[12] = { 0,0, 0,1, 1,1, 1,1, 1,0, 0,0 };
		for(int c=0; c<6; c++)
		{
			starPos[starPosIdx++] = corners[c]->x;
			starPos[starPosIdx++] = corners[c]->y;
			starPos[starPosIdx++] = corners[c]->z;
			texCoord[texCoordIdx++] = tex[2*c];
			texCoord[texCoordIdx++] = tex[2*c + 1];
		}
	}

	vao.CreateGL(re, vertices, 2);
	vao.SelectGL();
	re.glBindBuffer(GL_ARRAY_BUFFER, vao.Buffer(0));
	re.glBufferData(GL_ARRAY_BUFFER, vertices*3*sizeof(GLfloat), starPos.constData(), GL_STATIC_DRAW);
	re.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
	re.glBindBuffer(GL_ARRAY_BUFFER, vao.Buffer(1));
	re.glBufferData(GL_ARRAY_BUFFER, vertices*2*sizeof(GLfloat), texCoord.constData(), GL_STATIC_DRAW);
	re.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);
	re.glBindBuffer(GL_ARRAY_BUFFER, 0);
	vao.DeselectGL();
}

void auNebula::RenderNebulaRange(double distance, AuGLEffects& re, const AuMatrix4x4& projection, const AuMatrix4x4& model,
		GLuint texture, int first, int count)
{
	Q_UNUSED(distance);
	if(m_vNebula.isEmpty() || count <= 0)
		return;

	re.GLSL().NebulaShader().Select();
	re.GLSL().NebulaShader().SetProjectionModelView(projection * model);
	re.GLSL().NebulaShader().SetTexture(texture);

	AuPoint vRight(model[0], model[4], model[8]);
	AuPoint vUp(model[1], model[5], model[9]);
	float fAdjustedSize = 4.0f/300.0f;

	int vertices = count * 6;
	QVector<GLfloat> nebPos(vertices*3);
	QVector<GLfloat> nebCol(vertices*3);
	QVector<GLfloat> nebTex(vertices*2);
	int nebPosIdx = 0;
	int nebColIdx = 0;
	int nebTexIdx = 0;
	for(int i=first; i<first + count; i++)
	{
		const nebParticle& p = m_vNebula.at(i);
		AuPoint vPoint0 = p.pos + ((-vRight - vUp) * fAdjustedSize );
		AuPoint vPoint1 = p.pos + (( vRight - vUp) * fAdjustedSize );
		AuPoint vPoint2 = p.pos + (( vRight + vUp) * fAdjustedSize );
		AuPoint vPoint3 = p.pos + ((-vRight + vUp) * fAdjustedSize );

		const AuPoint* corners[6] = { &vPoint0, &vPoint3, &vPoint2, &vPoint2, &vPoint1, &vPoint0 };
		static const GLfloat tex[12] = { 0,0, 0,1, 1,1, 1,1, 1,0, 0,0 };
		for(int c=0; c<6; c++)
		{
			nebPos[nebPosIdx++] = corners[c]->x;
			nebPos[nebPosIdx++] = corners[c]->y;
			nebPos[nebPosIdx++] = corners[c]->z;
			nebCol[nebColIdx++] = p.r;
			nebCol[nebColIdx++] = p.g;
			nebCol[nebColIdx++] = p.b;
			nebTex[nebTexIdx++] = tex[2*c];
			nebTex[nebTexIdx++] = tex[2*c + 1];
		}
	}

	AuGLVAO vao;
	vao.CreateGL(re, vertices, 3);
	vao.SelectGL();
	re.glBindBuffer(GL_ARRAY_BUFFER, vao.Buffer(0));
	re.glBufferData(GL_ARRAY_BUFFER, vertices*3*sizeof(GLfloat), nebPos.constData(), GL_STREAM_DRAW);
	re.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
	re.glBindBuffer(GL_ARRAY_BUFFER, vao.Buffer(1));
	re.glBufferData(GL_ARRAY_BUFFER, vertices*2*sizeof(GLfloat), nebTex.constData(), GL_STREAM_DRAW);
	re.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);
	re.glBindBuffer(GL_ARRAY_BUFFER, vao.Buffer(2));
	re.glBufferData(GL_ARRAY_BUFFER, vertices*3*sizeof(GLfloat), nebCol.constData(), GL_STREAM_DRAW);
	re.glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, 0);
	re.glBindBuffer(GL_ARRAY_BUFFER, 0);
	vao.DrawGL(GL_TRIANGLES);
	vao.DeselectGL();
	vao.DeleteGL();

	re.GLSL().NebulaShader().Deselect();
}
