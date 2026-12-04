// Copyright (c) 2026 OpenShores

#ifndef AUINSTANCES_H
#define AUINSTANCES_H

#include "auglsl.h"
#include <QVector>
#include <map>
#include <tuple>
#include <utility>

struct AuInstanceBuffers
{
	static int& Reallocations() { static int n = 0; return n; }

	static bool Upload(AuOpenGLFunctions& GLf, GLuint buffer, GLsizeiptr& capacity, bool attached, const void* data,
			GLsizeiptr bytes, GLsizeiptr most)
	{
		bool attach = !attached;
		GLf.glBindBuffer(GL_TEXTURE_BUFFER, buffer);
		if(bytes > capacity)
		{
			capacity = MAX(MIN(most, MAX((GLsizeiptr)(64 * 1024), capacity * 2)), bytes);
			Reallocations()++;
			attach = true;
		}
		GLf.glBufferData(GL_TEXTURE_BUFFER, capacity, 0, GL_STREAM_DRAW);
		GLf.glBufferSubData(GL_TEXTURE_BUFFER, 0, bytes, data);
		GLf.glBindBuffer(GL_TEXTURE_BUFFER, 0);
		return attach;
	}
};

class AuFloraInstances
{
private:
	struct Group
	{
		Group() : vao(0), zone(0), light(false) {}

		AuGLVAO*						vao;
		int								zone;
		bool							light;
		QVector<GLfloat>				data;
	};
	struct Batch
	{
		AuGLVAO*						vao;
		int								zone;
		int								first;
		int								count;
		bool							light;
	};
	typedef std::map<std::pair<int, AuGLVAO*>, Group> GroupMap;
	GroupMap							m_Groups;
	int									m_Count;

public:
	enum { MaxPlants = 10900 };

	static GLuint& InstanceBuffer() { static GLuint b = 0; return b; }
	static GLuint& InstanceTexture() { static GLuint t = 0; return t; }
	static GLsizeiptr& Capacity() { static GLsizeiptr c = 0; return c; }
	static bool& Attached() { static bool a = false; return a; }

	AuFloraInstances() : m_Count(0) {}

	bool Room(int n) const
	{
		return m_Count + n <= MaxPlants;
	}

	bool Add(AuGLVAO* vao, int zone, const AuMatrix4x4& t, float glowR, float glowG, float glowB, int wind, float fade = 0.f, bool light = false)
	{
		if(m_Count >= MaxPlants)
			return false;
		Group& g = m_Groups[std::make_pair(zone, vao)];
		g.vao = vao;
		g.zone = zone;
		g.light = light;
		const double* m = t.GLMatrix();
		for(int i=0; i<16; i++)
			g.data.append((GLfloat)m[i]);
		g.data << glowR << glowG << glowB << (GLfloat)(wind < 10 ? wind : 0);
		g.data << fade << (light ? 1.f : 0.f) << 0.f << 0.f;
		m_Count++;
		return true;
	}

	bool IsEmpty() const
	{
		return !m_Count;
	}

	template<class SHADER, class TEXTURE> void Draw(AuOpenGLFunctions& GLf, SHADER& shader, TEXTURE texture, bool upload = true,
			bool clear = true, int only = -1)
	{
		if(!m_Count)
			return;
		QVector<GLfloat> all;
		all.reserve(m_Count * 24);
		QVector<Batch> draws;
		for(GroupMap::const_iterator gi = m_Groups.cbegin(); gi != m_Groups.cend(); gi++)
		{
			Batch b;
			b.vao = gi->second.vao;
			b.zone = gi->second.zone;
			b.first = all.count() / 24;
			b.count = gi->second.data.count() / 24;
			b.light = gi->second.light;
			draws.append(b);
			all += gi->second.data;
		}
		if(!InstanceBuffer())
		{
			GLf.glGenBuffers(1, &InstanceBuffer());
			GLf.glGenTextures(1, &InstanceTexture());
		}
		bool attach = !Attached();
		if(upload)
			attach = AuInstanceBuffers::Upload(GLf, InstanceBuffer(), Capacity(), Attached(), all.constData(),
					all.count() * (GLsizeiptr)sizeof(GLfloat), (GLsizeiptr)MaxPlants * 24 * (GLsizeiptr)sizeof(GLfloat));
		GLf.glActiveTexture(GL_TEXTURE0 + AuGLSLFlora::InstanceUnit);
		GLf.glBindTexture(GL_TEXTURE_BUFFER, InstanceTexture());
		if(attach)
		{
			GLf.glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, InstanceBuffer());
			Attached() = true;
		}
		GLf.glActiveTexture(GL_TEXTURE0);

		int zone = -1;
		for(QVector<Batch>::const_iterator di = draws.cbegin(); di != draws.cend(); di++)
		{
			if(only >= 0 && (*di).light != (only == 1))
				continue;
			if((*di).zone != zone)
			{
				zone = (*di).zone;
				shader.SetTexture(texture(zone));
			}
			shader.SetInstanced(true, (*di).first);
			(*di).vao->SelectGL();
			(*di).vao->DrawGLInstanced((*di).count);
			(*di).vao->DeselectGL();
		}
		shader.SetInstanced(false);
		if(clear)
		{
			m_Groups.clear();
			m_Count = 0;
		}
	}
};

class AuRockInstances
{
private:
	struct Group
	{
		AuGLVAO*						vao;
		float							amb[3];
		float							glow[3];
		QVector<GLfloat>				data;
	};
	struct Batch
	{
		const Group*					g;
		int								first;
		int								count;
	};
	typedef std::map<std::tuple<AuGLVAO*, float, float, float, float, float, float>, Group> GroupMap;
	GroupMap							m_Groups;
	int									m_Count;

public:
	enum { MaxRocks = 16000 };

	static GLuint& InstanceBuffer() { static GLuint b = 0; return b; }
	static GLuint& InstanceTexture() { static GLuint t = 0; return t; }
	static GLsizeiptr& Capacity() { static GLsizeiptr c = 0; return c; }
	static bool& Attached() { static bool a = false; return a; }

	AuRockInstances() : m_Count(0) {}

	bool IsEmpty() const
	{
		return !m_Count;
	}

	bool Add(AuGLVAO* vao, float ambR, float ambG, float ambB, float glowR, float glowG, float glowB, const AuMatrix4x4& t)
	{
		if(m_Count >= MaxRocks)
			return false;
		Group& g = m_Groups[std::make_tuple(vao, ambR, ambG, ambB, glowR, glowG, glowB)];
		g.vao = vao;
		g.amb[0] = ambR;
		g.amb[1] = ambG;
		g.amb[2] = ambB;
		g.glow[0] = glowR;
		g.glow[1] = glowG;
		g.glow[2] = glowB;
		const double* m = t.GLMatrix();
		for(int i=0; i<16; i++)
			g.data.append((GLfloat)m[i]);
		m_Count++;
		return true;
	}

	template<class SHADER> void Draw(AuOpenGLFunctions& GLf, SHADER& shader)
	{
		if(!m_Count)
			return;
		QVector<GLfloat> all;
		all.reserve(m_Count * 16);
		QVector<Batch> draws;
		for(GroupMap::const_iterator gi = m_Groups.cbegin(); gi != m_Groups.cend(); gi++)
		{
			Batch b;
			b.g = &gi->second;
			b.first = all.count() / 16;
			b.count = gi->second.data.count() / 16;
			draws.append(b);
			all += gi->second.data;
		}
		if(!InstanceBuffer())
		{
			GLf.glGenBuffers(1, &InstanceBuffer());
			GLf.glGenTextures(1, &InstanceTexture());
		}
		bool attach = AuInstanceBuffers::Upload(GLf, InstanceBuffer(), Capacity(), Attached(), all.constData(),
				all.count() * (GLsizeiptr)sizeof(GLfloat), (GLsizeiptr)MaxRocks * 16 * (GLsizeiptr)sizeof(GLfloat));
		GLf.glActiveTexture(GL_TEXTURE0 + SHADER::InstanceUnit);
		GLf.glBindTexture(GL_TEXTURE_BUFFER, InstanceTexture());
		if(attach)
		{
			GLf.glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, InstanceBuffer());
			Attached() = true;
		}
		GLf.glActiveTexture(GL_TEXTURE0);

		for(QVector<Batch>::const_iterator di = draws.cbegin(); di != draws.cend(); di++)
		{
			const Group* g = (*di).g;
			shader.SetAmbientLight(g->amb[0], g->amb[1], g->amb[2]);
			shader.SetGlowAlpha(g->glow[0], g->glow[1], g->glow[2], 1.f);
			shader.SetInstanced(true, (*di).first);
			g->vao->SelectGL();
			g->vao->DrawGLInstanced((*di).count);
			g->vao->DeselectGL();
		}
		shader.SetInstanced(false);
		m_Groups.clear();
		m_Count = 0;
	}
};

#endif
