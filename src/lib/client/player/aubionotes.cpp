// Copyright (c) 2026 OpenShores

#include "aubionotes.h"
//
#include "auglobal.h"
#include "dgdata.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QSaveFile>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

static const int NotesMaxChars = 16000;
static const int NotesSaveDelayMs = 1000;

//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

AuBioNotesEdit::AuBioNotesEdit(QWidget* parent) : QTextEdit(parent)
{
	setAcceptRichText(false);
}

bool AuBioNotesEdit::canInsertFromMimeData(const QMimeData* source) const
{
	return source->hasText();
}

void AuBioNotesEdit::insertFromMimeData(const QMimeData* source)
{
	if(source->hasText())
		insertPlainText(source->text());
}

void AuBioNotesEdit::keyPressEvent(QKeyEvent* event)
{
	if(event->matches(QKeySequence::Bold))
	{
		ToggleBold();
		return;
	}
	if(event->matches(QKeySequence::Italic))
	{
		ToggleItalic();
		return;
	}
	QTextEdit::keyPressEvent(event);
}

void AuBioNotesEdit::mousePressEvent(QMouseEvent* event)
{
	if(event->button() == Qt::LeftButton)
	{
		QTextCursor at = cursorForPosition(event->pos());
		QTextBlock block = at.block();
		QTextBlockFormat bf = block.blockFormat();
		if(block.textList() && bf.marker() != QTextBlockFormat::MarkerType::NoMarker)
		{
			QTextCursor start(block);
			QRect line = cursorRect(start);
			int markerWidth = MAX(16, line.height() * 2);
			if(event->pos().x() < line.left() && event->pos().x() >= line.left() - markerWidth &&
					event->pos().y() >= line.top() && event->pos().y() < line.bottom() + 1)
			{
				bf.setMarker(bf.marker() == QTextBlockFormat::MarkerType::Checked ?
						QTextBlockFormat::MarkerType::Unchecked : QTextBlockFormat::MarkerType::Checked);
				start.setBlockFormat(bf);
				event->accept();
				return;
			}
		}
	}
	QTextEdit::mousePressEvent(event);
}

void AuBioNotesEdit::ToggleBold()
{
	QTextCharFormat fmt;
	fmt.setFontWeight(fontWeight() > QFont::Normal ? QFont::Normal : QFont::Bold);
	mergeCurrentCharFormat(fmt);
}

void AuBioNotesEdit::ToggleItalic()
{
	QTextCharFormat fmt;
	fmt.setFontItalic(!fontItalic());
	mergeCurrentCharFormat(fmt);
}

void AuBioNotesEdit::ToggleStrikeOut()
{
	QTextCharFormat fmt;
	fmt.setFontStrikeOut(!currentCharFormat().fontStrikeOut());
	mergeCurrentCharFormat(fmt);
}

void AuBioNotesEdit::ToggleHeading()
{
	QTextCursor cursor = textCursor();
	bool heading = cursor.blockFormat().headingLevel() > 0;
	QTextDocument* doc = document();
	QTextBlock first = doc->findBlock(cursor.selectionStart());
	QTextBlock last = doc->findBlock(cursor.selectionEnd());
	cursor.beginEditBlock();
	for(QTextBlock block = first; block.isValid(); block = block.next())
	{
		QTextCursor bc(block);
		QTextBlockFormat bf = block.blockFormat();
		bf.setHeadingLevel(heading ? 0 : 2);
		bc.setBlockFormat(bf);

		QTextCharFormat cf;
		if(heading)
		{
			cf.setProperty(QTextFormat::FontSizeAdjustment, 0);
			cf.setFontWeight(QFont::Normal);
		}
		else
		{
			cf.setProperty(QTextFormat::FontSizeAdjustment, 2);
			cf.setFontWeight(QFont::Bold);
			cf.setFontItalic(false);
			cf.setFontStrikeOut(false);
		}
		bc.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
		bc.mergeCharFormat(cf);
		bc.mergeBlockCharFormat(cf);
		if(block == last)
			break;
	}
	cursor.endEditBlock();
	if(!cursor.hasSelection())
	{
		QTextCharFormat cf = cursor.blockCharFormat();
		setCurrentCharFormat(cf);
	}
}

void AuBioNotesEdit::ToggleList(QTextListFormat::Style style, bool checklist)
{
	QTextCursor cursor = textCursor();
	QTextList* list = cursor.currentList();
	bool isChecklist = cursor.blockFormat().marker() != QTextBlockFormat::MarkerType::NoMarker;
	bool remove = list && list->format().style() == style && isChecklist == checklist;

	QTextDocument* doc = document();
	QTextBlock first = doc->findBlock(cursor.selectionStart());
	QTextBlock last = doc->findBlock(cursor.selectionEnd());

	cursor.beginEditBlock();
	if(!remove)
	{
		if(list)
		{
			QTextListFormat lf = list->format();
			lf.setStyle(style);
			list->setFormat(lf);
		}
		else
		{
			QTextListFormat lf;
			lf.setStyle(style);
			lf.setIndent(1);
			cursor.createList(lf);
		}
	}
	for(QTextBlock block = first; block.isValid(); block = block.next())
	{
		QTextCursor bc(block);
		QTextBlockFormat bf = block.blockFormat();
		if(remove)
		{
			if(block.textList())
				block.textList()->remove(block);
			bf = block.blockFormat();
			bf.setIndent(0);
			bf.setMarker(QTextBlockFormat::MarkerType::NoMarker);
		}
		else if(!checklist)
			bf.setMarker(QTextBlockFormat::MarkerType::NoMarker);
		else if(bf.marker() == QTextBlockFormat::MarkerType::NoMarker)
			bf.setMarker(QTextBlockFormat::MarkerType::Unchecked);
		bc.setBlockFormat(bf);
		if(block == last)
			break;
	}
	cursor.endEditBlock();
}

//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

AuBioNotes::AuBioNotes(QWidget* parent) : QWidget(parent)
{
	m_Dirty = false;
	m_Busy = false;

	m_SaveTimer = new QTimer(this);
	m_SaveTimer->setSingleShot(true);
	m_SaveTimer->setInterval(NotesSaveDelayMs);
	connect(m_SaveTimer, SIGNAL(timeout()), SLOT(Save()));

	m_WatchTimer = new QTimer(this);
	m_WatchTimer->setInterval(1000);
	connect(m_WatchTimer, SIGNAL(timeout()), SLOT(CheckAvatar()));

	m_Edit = new AuBioNotesEdit(this);
	connect(m_Edit, SIGNAL(textChanged()), SLOT(TextChanged()));
	connect(m_Edit, SIGNAL(currentCharFormatChanged(const QTextCharFormat&)), SLOT(FormatChanged()));

	QHBoxLayout* bar = new QHBoxLayout;
	bar->setSpacing(2);

	m_Bold = AddButton("B", tr("Bold (Ctrl+B)"));
	QFont font = m_Bold->font();
	font.setBold(true);
	m_Bold->setFont(font);
	m_Bold->setCheckable(true);
	connect(m_Bold, SIGNAL(clicked()), SLOT(BoldClicked()));
	bar->addWidget(m_Bold);

	m_Italic = AddButton("I", tr("Italic (Ctrl+I)"));
	font = m_Italic->font();
	font.setItalic(true);
	m_Italic->setFont(font);
	m_Italic->setCheckable(true);
	connect(m_Italic, SIGNAL(clicked()), SLOT(ItalicClicked()));
	bar->addWidget(m_Italic);

	m_Strike = AddButton("S", tr("Strikethrough"));
	font = m_Strike->font();
	font.setStrikeOut(true);
	m_Strike->setFont(font);
	m_Strike->setCheckable(true);
	connect(m_Strike, SIGNAL(clicked()), SLOT(StrikeClicked()));
	bar->addWidget(m_Strike);

	bar->addSpacing(8);

	QToolButton* heading = AddButton("H", tr("Heading"));
	connect(heading, SIGNAL(clicked()), SLOT(HeadingClicked()));
	bar->addWidget(heading);

	QToolButton* bullets = AddButton(QString(QChar(0x2022)), tr("Bullet list"));
	connect(bullets, SIGNAL(clicked()), SLOT(BulletsClicked()));
	bar->addWidget(bullets);

	QToolButton* numbers = AddButton("1.", tr("Numbered list"));
	connect(numbers, SIGNAL(clicked()), SLOT(NumbersClicked()));
	bar->addWidget(numbers);

	bar->addStretch(1);

	QVBoxLayout* lay = new QVBoxLayout;
	lay->setMargin(2);
	lay->setSpacing(2);
	lay->addLayout(bar);
	lay->addWidget(m_Edit, 1);
	setLayout(lay);
}

AuBioNotes::~AuBioNotes()
{
	Save();
}

QToolButton* AuBioNotes::AddButton(const QString& face, const QString& tip)
{
	QToolButton* button = new QToolButton(this);
	button->setText(face);
	button->setToolTip(tip);
	button->setFocusPolicy(Qt::NoFocus);
	button->setMinimumWidth(26);
	return button;
}

QString AuBioNotes::NotesPath(const AuId& unitId) const
{
	QString base = QDir::cleanPath(g_Au.BaseDir());
	QString cache = QDir::cleanPath(g_Au.CacheApp());
	if(base.isEmpty() || base == cache || base.startsWith(cache + "/"))
		base = QDir::home().absoluteFilePath(g_Au.ApplicationName());
	QString dir = base + "/Notes";
	if(g_Au.IsSceneSolo())
		dir += "/Solo";
	return dir + "/" + QString::number(unitId.GetID()) + ".txt";
}

void AuBioNotes::showEvent(QShowEvent* event)
{
	QWidget::showEvent(event);
	CheckAvatar();
	m_WatchTimer->start();
}

void AuBioNotes::hideEvent(QHideEvent* event)
{
	m_WatchTimer->stop();
	Save();
	QWidget::hideEvent(event);
}

void AuBioNotes::CheckAvatar()
{
	const DgData& gd = g_Au.LockDataForRead();
	AuId unitId = gd.ClientUnitId();
	g_Au.UnlockData();

	if(unitId == m_UnitId)
		return;
	Save();
	m_UnitId = unitId;
	Load();
}

void AuBioNotes::Load()
{
	QString text;
	if(!m_UnitId.IsNull())
	{
		QFile file(NotesPath(m_UnitId));
		if(file.open(QIODevice::ReadOnly))
			text = QString::fromUtf8(file.readAll());
	}

	m_Busy = true;
	m_Edit->document()->setMarkdown(text);
	for(QTextBlock block = m_Edit->document()->begin(); block.isValid(); block = block.next())
	{
		QTextBlockFormat bf = block.blockFormat();
		if(!block.textList() && bf.marker() != QTextBlockFormat::MarkerType::NoMarker)
		{
			bf.setMarker(QTextBlockFormat::MarkerType::NoMarker);
			QTextCursor(block).setBlockFormat(bf);
		}
	}
	m_Edit->document()->clearUndoRedoStacks();
	m_Edit->moveCursor(QTextCursor::End);
	m_Busy = false;
	m_Dirty = false;
	m_SaveTimer->stop();
	if(m_Edit->document()->characterCount() - 1 > NotesMaxChars)
		TextChanged();
	FormatChanged();
}

void AuBioNotes::Save()
{
	m_SaveTimer->stop();
	if(!m_Dirty || m_UnitId.IsNull())
		return;

	QString path = NotesPath(m_UnitId);
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
		return;
	file.write(m_Edit->document()->toMarkdown().toUtf8());
	if(file.commit())
		m_Dirty = false;
}

void AuBioNotes::TextChanged()
{
	if(m_Busy)
		return;

	QTextDocument* doc = m_Edit->document();
	if(doc->characterCount() - 1 > NotesMaxChars)
	{
		m_Busy = true;
		QTextCursor cursor(doc);
		cursor.setPosition(NotesMaxChars);
		cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
		cursor.removeSelectedText();
		m_Busy = false;
	}

	m_Dirty = true;
	m_SaveTimer->start();
}

void AuBioNotes::FormatChanged()
{
	m_Bold->setChecked(m_Edit->fontWeight() > QFont::Normal);
	m_Italic->setChecked(m_Edit->fontItalic());
	m_Strike->setChecked(m_Edit->currentCharFormat().fontStrikeOut());
}

void AuBioNotes::BoldClicked()
{
	m_Edit->ToggleBold();
	m_Edit->setFocus();
}

void AuBioNotes::ItalicClicked()
{
	m_Edit->ToggleItalic();
	m_Edit->setFocus();
}

void AuBioNotes::StrikeClicked()
{
	m_Edit->ToggleStrikeOut();
	m_Edit->setFocus();
}

void AuBioNotes::HeadingClicked()
{
	m_Edit->ToggleHeading();
	m_Edit->setFocus();
}

void AuBioNotes::BulletsClicked()
{
	m_Edit->ToggleList(QTextListFormat::ListDisc, false);
	m_Edit->setFocus();
}

void AuBioNotes::NumbersClicked()
{
	m_Edit->ToggleList(QTextListFormat::ListDecimal, false);
	m_Edit->setFocus();
}
