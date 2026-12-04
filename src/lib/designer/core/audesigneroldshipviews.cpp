// Copyright (c) 2026 OpenShores

#include "audesigneroldship.h"
//
#include "auglobal.h"
#include "oldshipedit.h"
#include "oldshipview.h"
#include <QButtonGroup>
#include <QComboBox>
#include <QLabel>
#include <QToolButton>

void AuOldShipPanel::InitViewState()
{
	m_DeckBox = 0;
	m_DeckBoxRevision = -1;
	m_DeckBoxDeck = 0;
}

void AuOldShipPanel::UpdateViewControls()
{
	if(!m_DeckBox || (m_DeckBoxRevision == m_Revision && m_DeckBoxDeck == m_Deck && m_DeckBox->count()))
		return;
	m_DeckBoxRevision = m_Revision;
	m_DeckBoxDeck = m_Deck;
	QMap<int, int> rooms, equipment;
	for(size_t i = 0; i < m_Design.rooms.size(); i++)
		rooms[m_Design.rooms[i].deck]++;
	for(size_t i = 0; i < m_Design.details.size(); i++)
		equipment[m_Design.details[i].deck]++;
	int low = m_Deck, high = m_Deck;
	if(!rooms.isEmpty())
	{
		low = MIN(low, rooms.firstKey() - 1);
		high = MAX(rooms.lastKey() + 1, high);
	}
	low = MAX(-OldShip::DeckLimit + 1, low);
	high = MIN(high, OldShip::DeckLimit - 1);
	m_DeckBox->blockSignals(true);
	m_DeckBox->clear();
	for(int deck = high; deck >= low; deck--)
	{
		int count = rooms.value(deck, 0);
		QString text = count ? (count == 1 ? tr("%1 %2, 1 room").arg(DeckWord(true)).arg(deck)
					: tr("%1 %2, %3 rooms").arg(DeckWord(true)).arg(deck).arg(count))
				: tr("%1 %2, empty").arg(DeckWord(true)).arg(deck);
		if(equipment.value(deck, 0))
			text += AuOldShipCounted(equipment.value(deck), tr(", 1 piece of equipment"), tr(", %1 pieces of equipment"));
		m_DeckBox->addItem(text, deck);
	}
	m_DeckBox->setCurrentIndex(MAX(m_DeckBox->findData(m_Deck), 0));
	m_DeckBox->blockSignals(false);
}

void AuOldShipPanel::DeckPicked(int index)
{
	if(!m_DeckBox || index < 0)
		return;
	int deck = m_DeckBox->itemData(index).toInt();
	if(deck == m_Deck || deck <= -OldShip::DeckLimit || deck >= OldShip::DeckLimit)
		return;
	m_Deck = deck;
	m_RoofClicks = 0;
	UpdateControls();
}
