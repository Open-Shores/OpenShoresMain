// Copyright (c) 2026 OpenShores

#ifndef AuBioNotes_H
#define AuBioNotes_H

#include "auclientlib.h"
#include "auid.h"
#include <QTextEdit>
#include <QTextListFormat>
#include <QWidget>

class QTimer;
class QToolButton;

class AUCLIENT_DLL AuBioNotesEdit : public QTextEdit
{
public:
	AuBioNotesEdit(QWidget* parent=0);

	void ToggleBold();
	void ToggleItalic();
	void ToggleStrikeOut();
	void ToggleHeading();
	void ToggleList(QTextListFormat::Style style, bool checklist);

protected:
	virtual bool canInsertFromMimeData(const QMimeData* source) const;
	virtual void insertFromMimeData(const QMimeData* source);
	virtual void keyPressEvent(QKeyEvent* event);
	virtual void mousePressEvent(QMouseEvent* event);
};

class AUCLIENT_DLL AuBioNotes : public QWidget
{
	Q_OBJECT;

	AuId					m_UnitId;
	bool					m_Dirty;
	bool					m_Busy;
	QTimer*					m_SaveTimer;
	QTimer*					m_WatchTimer;

	// Widgets
	AuBioNotesEdit*			m_Edit;
	QToolButton*			m_Bold;
	QToolButton*			m_Italic;
	QToolButton*			m_Strike;

public:
	AuBioNotes(QWidget* parent=0);
	virtual ~AuBioNotes();

protected:
	virtual void hideEvent(QHideEvent* event);
	virtual void showEvent(QShowEvent* event);

private:
	QToolButton* AddButton(const QString& face, const QString& tip);
	QString NotesPath(const AuId& unitId) const;
	void Load();

private slots:
	void BoldClicked();
	void BulletsClicked();
	void CheckAvatar();
	void FormatChanged();
	void HeadingClicked();
	void ItalicClicked();
	void NumbersClicked();
	void Save();
	void StrikeClicked();
	void TextChanged();
};

#endif
