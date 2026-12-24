// Copyright (c) 2026 OpenShores

#ifndef AuShroudClient_H
#define AuShroudClient_H

#include "aupoint.h"
#include <QList>

class DaAtom;

class AuShroudClientSeen
{
public:
	AuPoint								m_Loc;
	int									m_Level;
	int									m_Day;
};

class AuShroudClient
{
public:
	static void NoteWire(quint32 systemId, quint8 wire);
	static int LevelAt(const DaAtom* sceneAtom);
	static float FogFadeAt(const DaAtom* sceneAtom);
	static void Seen(QList<AuShroudClientSeen>& out);
};

#endif // AuShroudClient_H
