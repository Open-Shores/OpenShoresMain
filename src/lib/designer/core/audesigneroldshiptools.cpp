// Copyright (c) 2026 OpenShores

#include "audesigneroldship.h"
//
#include "auapp.h"
#include "auframe.h"
#include "auglobal.h"
#include "oldbuildingedit.h"
#include "oldshipedit.h"
#include "oldshiptools.h"
#include "oldshiptypes.h"
#include "oldshipview.h"
#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QGridLayout>
#include <QComboBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstdlib>

static const char* const StampsKey = "/Designer/OldShipStamps";
static const char* const AutoNumberKey = "/Designer/OldShipAutoNumber";
static const int UndoLimit = 100;

static void RemoveStampNamed(QList<OldShip::Stamp>& stamps, const std::string& name)
{
	for(int i = stamps.size() - 1; i >= 0; i--)
		if(stamps[i].name == name)
			stamps.removeAt(i);
}

static void OutlineLines(const std::vector<OldShip::GridPoint>& outline, int dx, int dy, std::vector<OldShip::Vec3>& lines)
{
	size_t n = outline.size();
	for(size_t i = 0; i < n; i++)
	{
		const OldShip::GridPoint& a = outline[i];
		const OldShip::GridPoint& b = outline[(i + 1) % n];
		lines.push_back(OldShip::Vec3((a.x + dx) * OldShip::GridUnit, (a.y + dy) * OldShip::GridUnit, OldShip::IconLift));
		lines.push_back(OldShip::Vec3((b.x + dx) * OldShip::GridUnit, (b.y + dy) * OldShip::GridUnit, OldShip::IconLift));
	}
}

static QJsonObject StampToJson(const OldShip::Stamp& stamp)
{
	QJsonArray rooms;
	for(size_t i = 0; i < stamp.rooms.size(); i++)
	{
		QJsonArray points;
		for(size_t p = 0; p < stamp.rooms[i].points.size(); p++)
		{
			points.append(stamp.rooms[i].points[p].x);
			points.append(stamp.rooms[i].points[p].y);
		}
		QJsonObject room;
		room.insert("t", stamp.rooms[i].type);
		room.insert("p", points);
		rooms.append(room);
	}
	QJsonArray details;
	for(size_t i = 0; i < stamp.details.size(); i++)
	{
		QJsonArray detail;
		detail.append(stamp.details[i].type);
		detail.append(stamp.details[i].x);
		detail.append(stamp.details[i].y);
		detail.append(stamp.details[i].commodity);
		details.append(detail);
	}
	QJsonObject out;
	out.insert("name", QString::fromUtf8(stamp.name.c_str()));
	out.insert("w", stamp.w);
	out.insert("h", stamp.h);
	out.insert("rooms", rooms);
	out.insert("details", details);
	return out;
}

static bool StampFromJson(const QJsonObject& from, OldShip::Stamp& stamp)
{
	stamp = OldShip::Stamp();
	stamp.name = from.value("name").toString().trimmed().left(AuOldShipNameMax).toUtf8().constData();
	const QJsonArray rooms = from.value("rooms").toArray();
	const QJsonArray details = from.value("details").toArray();
	if(rooms.isEmpty() || rooms.size() > 200 || details.size() > 2000)
		return false;
	for(int i = 0; i < rooms.size(); i++)
	{
		const QJsonObject room = rooms[i].toObject();
		const QJsonArray points = room.value("p").toArray();
		if(points.size() < 6 || (points.size() & 1) || points.size() > 400)
			return false;
		OldShip::StampRoom sr;
		sr.type = room.value("t").toInt(-1);
		for(int p = 0; p + 1 < points.size(); p += 2)
		{
			OldShip::GridPoint point;
			point.x = points[p].toInt(-1);
			point.y = points[p + 1].toInt(-1);
			sr.points.push_back(point);
			stamp.w = MAX(point.x, stamp.w);
			stamp.h = MAX(point.y, stamp.h);
		}
		stamp.rooms.push_back(sr);
	}
	for(int i = 0; i < details.size(); i++)
	{
		const QJsonArray detail = details[i].toArray();
		if(detail.size() != 4)
			return false;
		OldShip::StampDetail sd;
		sd.type = detail[0].toInt(-1);
		sd.x = detail[1].toDouble();
		sd.y = detail[2].toDouble();
		sd.commodity = detail[3].toInt(0);
		stamp.details.push_back(sd);
	}
	return OldShip::StampIsSound(stamp);
}

static QString PiecesLeftOut(int lost)
{
	return lost == 1 ? QObject::tr(" 1 piece of equipment did not fit and was left out.")
			: lost > 1 ? QObject::tr(" %1 pieces of equipment did not fit and were left out.").arg(lost)
			: QString();
}

QList<OldShip::Stamp> AuOldShipPanel::SavedStamps()
{
	QList<OldShip::Stamp> stamps;
	QByteArray stored;
	g_Au.Settings().readEntry(StampsKey, stored);
	const QJsonArray list = QJsonDocument::fromJson(stored).array();
	for(int i = 0; i < list.size(); i++)
	{
		OldShip::Stamp stamp;
		if(StampFromJson(list[i].toObject(), stamp))
			stamps.append(stamp);
	}
	return stamps;
}

void AuOldShipPanel::KeepStamps(const QList<OldShip::Stamp>& stamps)
{
	QJsonArray list;
	for(int i = 0; i < stamps.size(); i++)
		list.append(StampToJson(stamps[i]));
	g_Au.Settings().writeEntry(StampsKey, QJsonDocument(list).toJson(QJsonDocument::Compact));
}

QString AuOldShipPanel::StampCode(const OldShip::Stamp& stamp)
{
	return "STAMP1." + QString::fromLatin1(QJsonDocument(StampToJson(stamp)).toJson(QJsonDocument::Compact).toBase64());
}

bool AuOldShipPanel::StampFromCode(const QString& code, OldShip::Stamp& stamp)
{
	QString text(code);
	text.remove(QRegExp("\\s+"));
	if(!text.startsWith("STAMP1."))
		return false;
	const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromBase64(text.mid(7).toLatin1()));
	return doc.isObject() && StampFromJson(doc.object(), stamp);
}

void AuOldShipPanel::InitEditState()
{
	m_StrokeOpen = false;
	m_StrokeRemembered = false;
	m_StrokeFirst = false;
	m_StrokeErase = false;
	m_StrokeHasLast = false;
	m_StrokeLastX = m_StrokeLastY = 0;
	m_ToolState.autoNumber = g_Au.Settings().readBoolEntry(AutoNumberKey, true);
	m_BrushShape = BRUSH_Cell;
	m_CornerCut = 0;
	m_BoxActive = false;
	m_BoxI0 = m_BoxJ0 = 0;
	m_SelectionDeck = 0;
	m_MoveActive = false;
	m_MoveI0 = m_MoveJ0 = m_MoveDx = m_MoveDy = 0;
	m_MoveFits = true;
	m_StampTurn = 0;
	m_StampFits = true;
	m_UndoButton = 0;
	m_RedoButton = 0;
	m_MirrorButton = 0;
	m_SelectionMenu = 0;
	m_BrushButton[0] = m_BrushButton[1] = m_BrushButton[2] = 0;
	m_CornerCutBox = 0;
	m_AutoNumber = 0;
}

void AuOldShipPanel::ResetEditState()
{
	m_UndoList.clear();
	m_RedoList.clear();
	m_Committed = m_Design;
	m_StrokeOpen = false;
	m_StrokeRemembered = false;
	m_BoxActive = false;
	m_BoxOutline.clear();
	m_MoveActive = false;
	m_MoveDx = m_MoveDy = 0;
	m_Selection.clear();
	m_ToolState.mirrorNumbers.clear();
	m_StampFitKey.clear();
	UpdateEditControls();
}

void AuOldShipPanel::HistoryRemember()
{
	std::vector<uint8_t> oldData, newData;
	m_Committed.Write(oldData);
	m_Design.Write(newData);
	if(oldData == newData)
		return;
	if(!m_StrokeOpen || !m_StrokeRemembered)
	{
		m_UndoList.append(m_Committed);
		while(m_UndoList.size() > UndoLimit)
			m_UndoList.removeFirst();
		m_RedoList.clear();
		m_StrokeRemembered = m_StrokeOpen;
	}
	m_Committed = m_Design;
	UpdateEditControls();
}

void AuOldShipPanel::HistoryApplied(const QString& msg)
{
	m_Committed = m_Design;
	m_StrokeOpen = false;
	m_BoxActive = false;
	m_MoveActive = false;
	m_Selection.clear();
	m_RoofClicks = 0;
	bool wasModified = m_Modified;
	m_Modified = true;
	m_Revision++;
	UpdateControls();
	UpdateReport();
	if(!wasModified)
		UpdateTitle();
	UpdateEditControls();
	m_Status->setText(msg);
	emit DesignEdited();
}

void AuOldShipPanel::Undo()
{
	if(m_BoxActive || m_MoveActive)
	{
		ViewStrokeEnd(true);
		return;
	}
	if(m_UndoList.isEmpty())
	{
		m_Status->setText(tr("Nothing to undo."));
		return;
	}
	m_RedoList.append(m_Design);
	m_Design = m_UndoList.takeLast();
	HistoryApplied(tr("Undone."));
}

void AuOldShipPanel::Redo()
{
	if(m_RedoList.isEmpty())
	{
		m_Status->setText(tr("Nothing to redo."));
		return;
	}
	m_UndoList.append(m_Design);
	m_Design = m_RedoList.takeLast();
	HistoryApplied(tr("Redone."));
}

void AuOldShipPanel::UpdateEditControls()
{
	if(m_UndoButton)
		m_UndoButton->setEnabled(!m_UndoList.isEmpty());
	if(m_RedoButton)
		m_RedoButton->setEnabled(!m_RedoList.isEmpty());
	if(m_MirrorButton)
		m_MirrorButton->setChecked(m_ToolState.mirror);
	for(int i = 0; i < 3; i++)
		if(m_BrushButton[i])
			m_BrushButton[i]->setChecked(m_BrushShape == i);
	if(m_CornerCutBox)
		m_CornerCutBox->setEnabled(m_BrushShape == BRUSH_Box);
}

QWidget* AuOldShipPanel::CreateEditRow()
{
	bool bd = IsBuilding();
	QWidget* row = new QWidget(this);
	QHBoxLayout* lay = new QHBoxLayout(row);
	lay->setMargin(0);
	lay->setSpacing(2);

	m_UndoButton = new QPushButton(tr("Undo"), row);
	m_UndoButton->setFocusPolicy(Qt::NoFocus);
	m_UndoButton->setToolTip(tr("<html><b>Undo</b><br>Reverses the last change to the design. Same as Edit, "
				"Undo.</html>"));
	connect(m_UndoButton, SIGNAL(clicked()), SLOT(UndoClicked()));
	lay->addWidget(m_UndoButton);

	m_RedoButton = new QPushButton(tr("Redo"), row);
	m_RedoButton->setFocusPolicy(Qt::NoFocus);
	m_RedoButton->setToolTip(tr("<html><b>Redo</b><br>Restores the last change that was undone. Same as Edit, "
				"Redo.</html>"));
	connect(m_RedoButton, SIGNAL(clicked()), SLOT(RedoClicked()));
	lay->addWidget(m_RedoButton);
	lay->addSpacing(6);

	m_MirrorButton = Button(":data/ScSymmetry.png", bd
			? tr("<b>Mirror</b><br>Repeats everything you paint, place or erase on the other side of the north-south line "
				"through the middle of the site.")
			: tr("<b>Mirror</b><br>Repeats everything you paint, place or erase on the other side of the centerline."));
	m_MirrorButton->setCheckable(true);
	connect(m_MirrorButton, SIGNAL(clicked(bool)), SLOT(MirrorClicked(bool)));
	lay->addWidget(m_MirrorButton);

	lay->addWidget(AddTool(TOOL_Select, 0, ":data/ScGroup.png", bd
			? tr("<b>Select Rooms</b><br>Click rooms on the current story to select them. Shift-click adds "
				"rooms. Drag or use the arrow keys to move the selection. Delete erases it.")
			: tr("<b>Select Rooms</b><br>Click rooms on the current deck to select them. Shift-click adds "
				"rooms. Drag or use the arrow keys to move the selection. Delete erases it.")));

	QToolButton* stamps = Button(":data/ScMoveBlock.png", tr("<b>Stamps</b><br>Keep the selected rooms, with their equipment, "
				"as a named stamp. Place a stamp in any design with a click."));
	connect(stamps, SIGNAL(clicked()), SLOT(Stamps()));
	lay->addWidget(stamps);

	lay->addWidget(AddTool(TOOL_Pick, 0, ":data/DesignerTargetShape.png", tr("<b>Pick</b><br>Click a room or a piece of "
					"equipment to make it the current tool.")));
	if(!bd)
	{
		QToolButton* style = Button(":data/ScTexPalette.png", tr("<b>Ship Style</b><br>The shape of the hull walls and their "
					"windows, for the entire design, for rooms of a kind, for a deck, or for the rooms you click. The style is "
					"saved with the design."));
		connect(style, SIGNAL(clicked()), SLOT(ShipStyle()));
		lay->addWidget(style);
	}
	QToolButton* selection = new QToolButton(row);
	selection->setText(tr("Select"));
	selection->setAutoRaise(true);
	selection->setFocusPolicy(Qt::NoFocus);
	selection->setPopupMode(QToolButton::InstantPopup);
	selection->setToolTip(tr("<html><b>Select</b><br>What to do with the selected rooms and their equipment.</html>"));
	m_SelectionMenu = new QMenu(selection);
	m_SelectionMenu->addAction(bd ? tr("Select All On Story") : tr("Select All On Deck"), this, SLOT(SelectAll()));
	m_SelectionMenu->addAction(tr("Select Rooms Without A Twin"), this, SLOT(SelectLopsided()));
	m_SelectionMenu->addSeparator();
	m_SelectionMenu->addAction(tr("Flip Selection"), this, SLOT(FlipSelection()));
	m_SelectionMenu->addAction(tr("Turn Selection Left"), this, SLOT(TurnSelectionLeft()));
	m_SelectionMenu->addAction(tr("Turn Selection Right"), this, SLOT(TurnSelectionRight()));
	m_SelectionMenu->addAction(tr("Copy Selection To Other Side"), this, SLOT(CopySelectionAcross()));
	m_SelectionMenu->addAction(bd ? tr("Copy Selection To Story Above") : tr("Copy Selection To Deck Above"), this,
			SLOT(CopySelectionUp()));
	m_SelectionMenu->addAction(bd ? tr("Copy Selection To Story Below") : tr("Copy Selection To Deck Below"), this,
			SLOT(CopySelectionDown()));
	m_SelectionMenu->addSeparator();
	m_SelectionMenu->addAction(tr("Erase Selection"), this, SLOT(EraseSelection()));
	selection->setMenu(m_SelectionMenu);
	lay->addWidget(selection);

	m_DeckBox = new QComboBox(row);
	m_DeckBox->setFocusPolicy(Qt::NoFocus);
	m_DeckBox->setMaxVisibleItems(24);
	m_DeckBox->setToolTip(bd
			? tr("<html><b>Stories</b><br>The stories of the design and what is on them. Pick one to move the grid there.</html>")
			: tr("<html><b>Decks</b><br>The decks of the design and what is on them. Pick one to move the grid there.</html>"));
	connect(m_DeckBox, SIGNAL(activated(int)), SLOT(DeckPicked(int)));
	lay->addWidget(m_DeckBox, 1);
	UpdateViewControls();
	return row;
}

QLayout* AuOldShipPanel::CreateBrushRow(QWidget* parent)
{
	QHBoxLayout* lay = new QHBoxLayout;
	lay->setMargin(0);
	lay->setSpacing(2);

	const QString label[3] = { tr("Cell"), tr("Box"), tr("Line") };
	const QString tip[3] =
	{
		tr("<html><b>Cell Brush</b><br>Paint or erase one cell at a time. The enabled grid lines decide its shape.</html>"),
		tr("<html><b>Box Brush</b><br>Drag to paint a block of cells. Hold Shift to cut the corners into an "
			"octagon.</html>"),
		tr("<html><b>Line Brush</b><br>Drag a straight run of cells, one cell wide.</html>")
	};
	QButtonGroup* shapes = new QButtonGroup(parent);
	shapes->setExclusive(true);
	for(int i = 0; i < 3; i++)
	{
		m_BrushButton[i] = new QToolButton(parent);
		m_BrushButton[i]->setText(label[i]);
		m_BrushButton[i]->setAutoRaise(true);
		m_BrushButton[i]->setCheckable(true);
		m_BrushButton[i]->setFocusPolicy(Qt::NoFocus);
		m_BrushButton[i]->setToolTip(tip[i]);
		shapes->addButton(m_BrushButton[i], i);
		lay->addWidget(m_BrushButton[i]);
	}
	connect(shapes, SIGNAL(buttonClicked(int)), SLOT(BrushShapePicked(int)));
	lay->addSpacing(6);

	lay->addWidget(new QLabel(tr("Corner cut"), parent));
	m_CornerCutBox = new QSpinBox(parent);
	m_CornerCutBox->setRange(0, OldShip::CornerCutMax);
	m_CornerCutBox->setFocusPolicy(Qt::ClickFocus);
	m_CornerCutBox->setToolTip(tr("<html><b>Corner Cut</b><br>Cuts the corners of a box at 45 degrees, this "
				"many cells deep.</html>"));
	connect(m_CornerCutBox, SIGNAL(valueChanged(int)), SLOT(CornerCutChanged(int)));
	lay->addWidget(m_CornerCutBox);
	lay->addStretch(1);

	m_AutoNumber = new QCheckBox(tr("Auto Number"), parent);
	m_AutoNumber->setFocusPolicy(Qt::NoFocus);
	m_AutoNumber->setChecked(m_ToolState.autoNumber);
	m_AutoNumber->setToolTip(tr("<html><b>Auto Number</b><br>When checked, a room painted apart from the "
				"current room gets the next free room number. When unchecked, the room number is changed "
				"manually.</html>"));
	connect(m_AutoNumber, SIGNAL(clicked(bool)), SLOT(AutoNumberClicked(bool)));
	lay->addWidget(m_AutoNumber);
	UpdateEditControls();
	return lay;
}

void AuOldShipPanel::UndoClicked()
{
	Undo();
}

void AuOldShipPanel::RedoClicked()
{
	Redo();
}

void AuOldShipPanel::MirrorClicked(bool on)
{
	m_ToolState.mirror = on;
	m_ToolState.mirrorNumbers.clear();
	m_StampFitKey.clear();
	m_Status->setText(on ? (IsBuilding() ? tr("Mirror is on. Changes are repeated on the other side of the site.")
				: tr("Mirror is on. Changes are repeated on the other side of the centerline.")) : tr("Mirror off."));
}

void AuOldShipPanel::BrushShapePicked(int shape)
{
	m_BrushShape = MAX(MIN(2, shape), 0);
	UpdateEditControls();
	if(m_Tool == TOOL_Room)
		SelectTool(m_Tool, m_ToolArg, QString(), m_ToolCommodity);
}

void AuOldShipPanel::CornerCutChanged(int cells)
{
	m_CornerCut = MAX(MIN(OldShip::CornerCutMax, cells), 0);
}

void AuOldShipPanel::AutoNumberClicked(bool on)
{
	m_ToolState.autoNumber = on;
	g_Au.Settings().writeEntry(AutoNumberKey, on);
}

QString AuOldShipPanel::ToolHint()
{
	switch(m_Tool)
	{
	case TOOL_Room:
		if(m_RetypeMode)
			return tr("Click a room to make it a %1.").arg(RoomName(m_ToolArg));
		if(m_BrushShape == BRUSH_Box)
			return tr("Drag to paint a box of %1 %2. Hold Ctrl to erase. Hold Shift to round the corners.").arg(RoomName(m_ToolArg))
					.arg(OldShip::RoomNumberShown(m_RoomNumber));
		if(m_BrushShape == BRUSH_Line)
			return tr("Drag to paint a line of %1 %2. Hold Ctrl to erase.").arg(RoomName(m_ToolArg)).arg(OldShip::RoomNumberShown(m_RoomNumber));
		return tr("Click or drag to paint cells of %1 %2. Hold Ctrl to erase.").arg(RoomName(m_ToolArg))
				.arg(OldShip::RoomNumberShown(m_RoomNumber));
	case TOOL_Select:
	{
		int count = (int)SelectedRooms().size();
		if(!count)
			return tr("Click a room to select it. Shift-click adds rooms.");
		return (count == 1 ? tr("1 room selected.") : tr("%1 rooms selected.").arg(count))
				+ tr(" Drag or use the arrow keys to move. Shift-click adds rooms. Delete erases.");
	}
	case TOOL_Stamp:
		return tr("Stamp %1. Click on the current %2 to place it. Arrow keys turn it. Escape cancels.").arg(QString::fromUtf8(m_Stamp.name.c_str())).arg(DeckWord(false));
	case TOOL_Pick:
		return tr("Click a room or a piece of equipment to pick it up as the current tool.");
	case TOOL_Style:
		return StyleHint();
	default:
		break;
	}
	return QString();
}

std::vector<int> AuOldShipPanel::SelectedRooms()
{
	if(m_SelectionDeck != m_Deck)
		m_Selection.clear();
	return OldShip::RoomsAtPoints(m_Design, Rules(), m_Deck, m_Selection);
}

void AuOldShipPanel::SetSelection(const std::vector<int>& rooms)
{
	m_Selection.clear();
	m_SelectionDeck = m_Deck;
	for(size_t i = 0; i < rooms.size(); i++)
		if(rooms[i] >= 0 && rooms[i] < (int)m_Design.rooms.size() && m_Design.rooms[rooms[i]].deck == m_Deck)
		{
			OldShip::FootPoint inside;
			OldShip::RoomInsidePoint(m_Design.rooms[rooms[i]], inside.x, inside.y);
			m_Selection.push_back(inside);
		}
}

void AuOldShipPanel::ClearTool()
{
	QAbstractButton* down = m_ToolGroup->checkedButton();
	if(down)
	{
		m_ToolGroup->setExclusive(false);
		down->setChecked(false);
		m_ToolGroup->setExclusive(true);
	}
	m_Tool = TOOL_None;
	m_ToolArg = 0;
	m_ToolCommodity = 0;
	m_ToolIcon = QString();
	m_Selection.clear();
	m_Status->setText(QString());
	UpdateControls();
}

bool AuOldShipPanel::ToolStroke(double gx, double gy, bool pressed, Qt::KeyboardModifiers mods)
{
	switch(m_Tool)
	{
	case TOOL_Select:
		SelectStroke(gx, gy, pressed, mods);
		return true;
	case TOOL_Stamp:
		if(pressed)
			StampClick(gx, gy);
		return true;
	case TOOL_Pick:
		if(pressed)
			PickUp(gx, gy);
		return true;
	case TOOL_Style:
		if(pressed)
			StyleClick(gx, gy, mods);
		return true;
	default:
		break;
	}
	bool cells = (m_Tool == TOOL_Room && !m_RetypeMode) || m_Tool == TOOL_EraseCells;
	if(!cells || m_BrushShape == BRUSH_Cell)
		return false;

	int i = (int)floor(gx / 2.0), j = (int)floor(gy / 2.0);
	if(pressed)
	{
		m_BoxActive = true;
		m_BoxI0 = i;
		m_BoxJ0 = j;
	}
	if(!m_BoxActive)
		return true;
	int i1 = i, j1 = j;
	if(m_BrushShape == BRUSH_Line)
	{
		if(abs(i1 - m_BoxI0) >= abs(j1 - m_BoxJ0))
			j1 = m_BoxJ0;
		else
			i1 = m_BoxI0;
	}
	int wide = abs(i1 - m_BoxI0) + 1, deep = abs(j1 - m_BoxJ0) + 1;
	int cut = 0;
	if(m_BrushShape == BRUSH_Box)
		cut = (mods & Qt::ShiftModifier) && wide > 2 && deep > 2 ? OldShip::RoundCut(wide, deep) : m_CornerCut;
	m_BoxOutline = OldShip::BoxOutline(m_BoxI0, m_BoxJ0, i1, j1, cut);
	m_Status->setText(tr("%1 x %2 cells  (%3 x %4 ft)").arg(wide).arg(deep).arg(wide * OldShip::CellSize, 0, 'f', 0)
			.arg(deep * OldShip::CellSize, 0, 'f', 0));
	return true;
}

void AuOldShipPanel::ViewStrokeEnd(bool cancel)
{
	bool box = m_BoxActive, move = m_MoveActive;
	m_BoxActive = false;
	m_MoveActive = false;
	if(box && !cancel && m_BoxOutline.size() >= 3)
	{
		int numberBefore = m_RoomNumber;
		size_t detailsBefore = m_Design.details.size();
		bool erase = m_Tool == TOOL_EraseCells || m_StrokeErase;
		std::string reason;
		bool done = erase ? OldShip::ToolEraseCells(m_Design, Rules(), m_ToolState, m_Deck, m_BoxOutline, reason)
				: OldShip::ToolPaint(m_Design, Rules(), m_ToolState, m_Deck, m_BoxOutline, m_ToolArg, m_RoomNumber, true, reason);
		if(done)
		{
			int lost = (int)detailsBefore - (int)m_Design.details.size();
			if(lost > 0)
				m_Status->setText(AuOldShipCounted(lost,
						tr("Done. 1 piece of equipment no longer fit and was removed."),
						tr("Done. %1 pieces of equipment no longer fit and were removed.")));
			else if(m_RoomNumber != numberBefore)
				m_Status->setText(tr("Started %1 %2.").arg(RoomName(m_ToolArg)).arg(OldShip::RoomNumberShown(m_RoomNumber)));
			else
				m_Status->setText(ToolHint());
			DesignChanged();
		}
		else
			m_Status->setText(AuOldShipRedText(QString::fromStdString(reason)));
	}
	else if(box)
		m_Status->setText(ToolHint());
	m_BoxOutline.clear();
	int dx = m_MoveDx, dy = m_MoveDy;
	m_MoveDx = m_MoveDy = 0;
	if(move && !cancel && (dx || dy))
		MoveSelection(dx, dy, false, false, QString());
	else if(move)
		m_Status->setText(ToolHint());
	m_StrokeOpen = false;
	m_StrokeErase = false;
}

void AuOldShipPanel::ViewIdle()
{
	if(m_StrokeOpen)
		ViewStrokeEnd(false);
}

void AuOldShipPanel::SelectStroke(double gx, double gy, bool pressed, Qt::KeyboardModifiers mods)
{
	if(pressed)
	{
		OldShip::Editor editor(m_Design, Rules());
		int at = editor.RoomAt(m_Deck, gx, gy);
		if(at >= 0 && OldShip::IsRoofType(m_Design.rooms[at].type))
			at = -1;
		std::vector<int> rooms = SelectedRooms();
		const std::vector<int>::iterator found = std::find(rooms.begin(), rooms.end(), at);
		if(at < 0)
		{
			if(!(mods & Qt::ShiftModifier))
				m_Selection.clear();
			m_Status->setText(ToolHint());
			return;
		}
		if(mods & Qt::ShiftModifier)
		{
			if(found != rooms.end())
				rooms.erase(found);
			else
				rooms.push_back(at);
			SetSelection(rooms);
			m_Status->setText(ToolHint());
			return;
		}
		if(found == rooms.end())
			SetSelection(std::vector<int>(1, at));
		m_MoveActive = true;
		m_MoveI0 = (int)floor(gx / 2.0);
		m_MoveJ0 = (int)floor(gy / 2.0);
		m_MoveDx = m_MoveDy = 0;
		m_MoveFits = true;
		m_Status->setText(ToolHint());
		return;
	}
	if(!m_MoveActive)
		return;
	int dx = ((int)floor(gx / 2.0) - m_MoveI0) * 2, dy = ((int)floor(gy / 2.0) - m_MoveJ0) * 2;
	if(dx == m_MoveDx && dy == m_MoveDy)
		return;
	m_MoveDx = dx;
	m_MoveDy = dy;
	if(!dx && !dy)
	{
		m_MoveFits = true;
		m_Status->setText(ToolHint());
		return;
	}
	OldShip::Design trial(m_Design);
	std::string reason;
	m_MoveFits = OldShip::MoveRooms(trial, Rules(), m_Deck, SelectedRooms(), dx, dy, false, false, 0, 0, reason);
	if(m_MoveFits)
		m_Status->setText((IsBuilding() ? tr("Move %1 cells east, %2 north.") : tr("Move %1 cells to starboard, %2 forward."))
				.arg(dx / 2).arg(dy / 2));
	else
		m_Status->setText(AuOldShipRedText(tr("Cannot move there. %1").arg(QString::fromStdString(reason))));
}

bool AuOldShipPanel::MoveSelection(int dx, int dy, bool flip, bool keep, const QString& done)
{
	const std::vector<int> rooms = SelectedRooms();
	if(rooms.empty())
	{
		m_Status->setText(AuOldShipRedText(tr("Select rooms first with the Select Rooms tool.")));
		return false;
	}
	std::vector<OldShip::FootPoint> placed;
	int lost = 0;
	std::string reason;
	if(!OldShip::MoveRooms(m_Design, Rules(), m_Deck, rooms, dx, dy, flip, keep, &placed, &lost, reason))
	{
		m_Status->setText(AuOldShipRedText(tr("Cannot move there. %1").arg(QString::fromStdString(reason))));
		return false;
	}
	m_Selection = placed;
	m_SelectionDeck = m_Deck;
	QString msg = !done.isEmpty() ? done : rooms.size() == 1 ? tr("Room moved.") : tr("%1 rooms moved.").arg(rooms.size());
	if(lost > 0)
		msg += AuOldShipCounted(lost, tr(" 1 piece of equipment no longer fit and was removed."),
				tr(" %1 pieces of equipment no longer fit and were removed."));
	m_Status->setText(msg);
	DesignChanged();
	return true;
}

void AuOldShipPanel::SelectAll()
{
	const std::vector<int> rooms = OldShip::RoomsOnDeck(m_Design, m_Deck);
	if(m_Tool != TOOL_Select)
		UseTool(TOOL_Select);
	SetSelection(rooms);
	m_Status->setText(rooms.empty() ? AuOldShipRedText(tr("This %1 has no rooms.").arg(DeckWord(false))) : ToolHint());
}

void AuOldShipPanel::SelectLopsided()
{
	const OldShip::Lopsided found = OldShip::LopsidedRooms(m_Design, m_Deck);
	std::vector<int> rooms(found.noTwin);
	rooms.insert(rooms.end(), found.fittedDifferently.begin(), found.fittedDifferently.end());
	rooms.insert(rooms.end(), found.centerDiffers.begin(), found.centerDiffers.end());
	if(m_Tool != TOOL_Select)
		UseTool(TOOL_Select);
	SetSelection(rooms);
	if(OldShip::RoomsOnDeck(m_Design, m_Deck).empty())
	{
		m_Status->setText(AuOldShipRedText(tr("This %1 has no rooms.").arg(DeckWord(false))));
		return;
	}
	QStringList parts;
	if(!found.noTwin.empty())
		parts += found.noTwin.size() == 1 ? tr("1 room has no twin on the other side")
				: tr("%1 rooms have no twin on the other side").arg(found.noTwin.size());
	if(!found.fittedDifferently.empty())
		parts += found.fittedDifferently.size() == 1 ? tr("1 room is fitted out differently from its twin")
				: tr("%1 rooms are fitted out differently from their twins").arg(found.fittedDifferently.size());
	if(!found.centerDiffers.empty())
		parts += found.centerDiffers.size() == 1 ? tr("1 room on the middle line has different equipment on its two sides")
				: tr("%1 rooms on the middle line have different equipment on their two sides").arg(found.centerDiffers.size());
	if(parts.isEmpty())
		m_Status->setText(tr("Both sides of this %1 match.").arg(DeckWord(false)));
	else
		m_Status->setText(parts.join(". ") + "." + (found.noTwin.empty() && found.fittedDifferently.empty() ? QString()
					: tr(" Use Copy Selection To Other Side to make them match.")));
}

void AuOldShipPanel::FlipSelection()
{
	MoveSelection(0, 0, true, false, tr("Selection flipped."));
}

void AuOldShipPanel::TurnSelectionLeft()
{
	TurnSelection(3);
}

void AuOldShipPanel::TurnSelectionRight()
{
	TurnSelection(1);
}

void AuOldShipPanel::TurnSelection(int quarterTurns)
{
	const std::vector<int> rooms = SelectedRooms();
	OldShip::Stamp stamp;
	int x0 = 0, y0 = 0;
	if(rooms.empty() || !OldShip::GrabStamp(m_Design, m_Deck, rooms, stamp, x0, y0))
	{
		m_Status->setText(AuOldShipRedText(tr("Select rooms first with the Select Rooms tool.")));
		return;
	}
	const OldShip::Stamp turned = OldShip::TurnStamp(stamp, quarterTurns);
	int ox = x0 + ((stamp.w - turned.w) / 4) * 2, oy = y0 + ((stamp.h - turned.h) / 4) * 2;
	OldShip::Design trial(m_Design);
	int lost = 0;
	std::string reason;
	if(!OldShip::EraseRooms(trial, Rules(), m_Deck, rooms)
			|| !OldShip::PlaceStamp(trial, Rules(), turned, ox, oy, m_Deck, false, &lost, reason))
	{
		m_Status->setText(AuOldShipRedText(tr("Cannot turn the selection. %1").arg(QString::fromStdString(reason))));
		return;
	}
	m_Design = trial;
	const std::vector<std::vector<OldShip::GridPoint> > outlines = OldShip::StampOutlines(turned, ox, oy, false);
	m_Selection.clear();
	for(size_t i = 0; i < outlines.size(); i++)
	{
		OldShip::Room room;
		room.points = outlines[i];
		OldShip::FootPoint inside;
		if(OldShip::RoomInsidePoint(room, inside.x, inside.y))
			m_Selection.push_back(inside);
	}
	m_SelectionDeck = m_Deck;
	m_Status->setText((rooms.size() == 1 ? tr("Room turned.") : tr("%1 rooms turned.").arg(rooms.size())) + PiecesLeftOut(lost));
	DesignChanged();
}

void AuOldShipPanel::CopySelectionAcross()
{
	MoveSelection(0, 0, true, true, tr("Selection copied to the other side."));
}

void AuOldShipPanel::CopySelectionUp()
{
	CopySelectionToDeck(1);
}

void AuOldShipPanel::CopySelectionDown()
{
	CopySelectionToDeck(-1);
}

void AuOldShipPanel::CopySelectionToDeck(int decks)
{
	OldShip::Stamp stamp;
	int x0 = 0, y0 = 0;
	if(!OldShip::GrabStamp(m_Design, m_Deck, SelectedRooms(), stamp, x0, y0))
	{
		m_Status->setText(AuOldShipRedText(tr("Select rooms first with the Select Rooms tool.")));
		return;
	}
	int deck = m_Deck + decks;
	bool there = IsBuilding() ? deck >= m_Rules.MinDeck() && deck <= m_Rules.MaxDeck()
			: deck >= -OldShip::DeckAddLimit && deck <= OldShip::DeckAddLimit;
	if(!there)
	{
		m_Status->setText(AuOldShipRedText(tr("There is no %1 there.").arg(DeckWord(false))));
		return;
	}
	int lost = 0;
	std::string reason;
	if(!OldShip::PlaceStamp(m_Design, Rules(), stamp, x0, y0, deck, false, &lost, reason))
	{
		m_Status->setText(AuOldShipRedText(tr("The copy cannot go there. %1").arg(QString::fromStdString(reason))));
		return;
	}
	m_Selection.clear();
	m_Deck = deck;
	QString copied = stamp.rooms.size() == 1 ? tr("Room copied to %1 %2.").arg(DeckWord(false)).arg(deck)
			: tr("%1 rooms copied to %2 %3.").arg(stamp.rooms.size()).arg(DeckWord(false)).arg(deck);
	m_Status->setText(copied + PiecesLeftOut(lost));
	DesignChanged();
}

void AuOldShipPanel::EraseSelection()
{
	const std::vector<int> rooms = SelectedRooms();
	if(rooms.empty())
	{
		m_Status->setText(AuOldShipRedText(tr("Select rooms first with the Select Rooms tool.")));
		return;
	}
	if(!OldShip::EraseRooms(m_Design, Rules(), m_Deck, rooms))
		return;
	m_Selection.clear();
	m_Status->setText(rooms.size() == 1 ? tr("Room erased.") : tr("%1 rooms erased.").arg(rooms.size()));
	DesignChanged();
}

void AuOldShipPanel::UseTool(TOOL tool)
{
	for(int i = 0; i < m_Tools.size(); i++)
		if(m_Tools[i].tool == tool && m_ToolGroup->button(i))
		{
			m_ToolGroup->button(i)->setChecked(true);
			SelectTool(tool, m_Tools[i].arg, m_Tools[i].icon, m_Tools[i].commodity);
			return;
		}
}

bool AuOldShipPanel::SaveSelectionAsStamp(const QString& name, QString& msg)
{
	OldShip::Stamp stamp;
	int x0 = 0, y0 = 0;
	if(!OldShip::GrabStamp(m_Design, m_Deck, SelectedRooms(), stamp, x0, y0))
	{
		msg = tr("Select rooms first with the Select Rooms tool.");
		return false;
	}
	QString trimmed = name.trimmed().left(AuOldShipNameMax);
	if(trimmed.isEmpty())
	{
		msg = tr("Give the stamp a name first.");
		return false;
	}
	stamp.name = trimmed.toUtf8().constData();
	QList<OldShip::Stamp> stamps = SavedStamps();
	RemoveStampNamed(stamps, stamp.name);
	stamps.append(stamp);
	KeepStamps(stamps);
	int rooms = (int)stamp.rooms.size(), pieces = (int)stamp.details.size();
	if(rooms == 1)
		msg = AuOldShipCounted(pieces, tr("Stamp %1 saved with 1 room and 1 piece of equipment.").arg(trimmed),
				tr("Stamp %1 saved with 1 room and %2 pieces of equipment.").arg(trimmed));
	else
		msg = AuOldShipCounted(pieces, tr("Stamp %1 saved with %2 rooms and 1 piece of equipment.").arg(trimmed).arg(rooms),
				tr("Stamp %1 saved with %2 rooms and %3 pieces of equipment.").arg(trimmed).arg(rooms));
	return true;
}

void AuOldShipPanel::UseStamp(const OldShip::Stamp& stamp)
{
	ClearTool();
	m_Stamp = stamp;
	m_StampTurn = 0;
	m_StampFitKey.clear();
	m_Tool = TOOL_Stamp;
	m_Status->setText(ToolHint());
}

void AuOldShipPanel::Stamps()
{
	AuOldShipStampsDlg dlg(this, auApp->Frame());
	if(auApp->Frame()->ExecDialog(dlg) == QDialog::Accepted && dlg.HasChosen())
		UseStamp(dlg.Chosen());
}

void AuOldShipPanel::StampClick(double gx, double gy)
{
	const OldShip::Stamp stamp = OldShip::TurnStamp(m_Stamp, m_StampTurn);
	int ox = 0, oy = 0, lost = 0;
	OldShip::StampOrigin(stamp, gx, gy, ox, oy);
	std::string reason;
	if(!OldShip::PlaceStamp(m_Design, Rules(), stamp, ox, oy, m_Deck, m_ToolState.mirror, &lost, reason))
	{
		m_Status->setText(AuOldShipRedText(tr("The stamp cannot go there. %1").arg(QString::fromStdString(reason))));
		return;
	}
	m_Status->setText(tr("Stamped %1.").arg(QString::fromUtf8(stamp.name.c_str())) + PiecesLeftOut(lost));
	DesignChanged();
}

void AuOldShipPanel::PickUp(double gx, double gy)
{
	int x = (int)floor(gx + 0.5), y = (int)floor(gy + 0.5);
	for(size_t i = 0; i < m_Design.details.size(); i++)
	{
		const OldShip::Detail& d = m_Design.details[i];
		if(d.deck != m_Deck || d.x != x || d.y != y)
			continue;
		int base = OldShip::DetailBase(d.type);
		int commodity = base == OldShip::DETAILTYPE_VehicleLoc ? d.extra : 0;
		for(int t = 0; t < m_Tools.size(); t++)
			if(m_Tools[t].tool == TOOL_Detail && m_Tools[t].arg == base && m_Tools[t].commodity == commodity
					&& m_ToolGroup->button(t) && m_ToolGroup->button(t)->isEnabled())
			{
				m_ToolGroup->button(t)->setChecked(true);
				SelectTool(TOOL_Detail, base, m_Tools[t].icon, commodity);
				const int* family = OldShip::DetailFamily(base);
				for(int k = 0; family && k < OldShip::DetailTurns; k++)
					if(family[k] == d.type)
					{
						m_Turn = k;
						break;
					}
				m_Status->setText(tr("Selected %1.").arg(DetailName(d.type)));
				return;
			}
	}
	OldShip::Editor editor(m_Design, Rules());
	int at = editor.RoomAt(m_Deck, gx, gy);
	if(at >= 0)
		for(int t = 0; t < m_Tools.size(); t++)
			if(m_Tools[t].tool == TOOL_Room && m_Tools[t].arg == m_Design.rooms[at].type && m_ToolGroup->button(t))
			{
				int number = m_Design.rooms[at].style & OldShip::RoomNumberMax;
				m_ToolGroup->button(t)->setChecked(true);
				SelectTool(TOOL_Room, m_Tools[t].arg, m_Tools[t].icon, 0);
				m_RoomNumber = number;
				UpdateControls();
				m_Status->setText(tr("Selected %1 %2.").arg(RoomName(m_ToolArg)).arg(OldShip::RoomNumberShown(m_RoomNumber)));
				return;
			}
	m_Status->setText(AuOldShipRedText(tr("There is nothing there to pick up.")));
}

bool AuOldShipPanel::ViewKey(int key, Qt::KeyboardModifiers mods)
{
	if((mods & Qt::ControlModifier) && key == Qt::Key_Z)
	{
		if(mods & Qt::ShiftModifier)
			Redo();
		else
			Undo();
		return true;
	}
	if((mods & Qt::ControlModifier) && key == Qt::Key_Y)
	{
		Redo();
		return true;
	}
	if(key == Qt::Key_Escape)
	{
		if(m_BoxActive || m_MoveActive)
		{
			ViewStrokeEnd(true);
			return true;
		}
		if(m_Tool == TOOL_Stamp || m_Tool == TOOL_Style)
		{
			ClearTool();
			return true;
		}
		if(m_Tool == TOOL_Select && !m_Selection.empty())
		{
			m_Selection.clear();
			m_Status->setText(ToolHint());
			return true;
		}
		return false;
	}
	if(m_Tool == TOOL_Stamp && (key == Qt::Key_Left || key == Qt::Key_Right))
	{
		m_StampTurn = (m_StampTurn + (key == Qt::Key_Right ? 1 : 3)) & 3;
		m_StampFitKey.clear();
		m_Status->setText(tr("Stamp turned %1 degrees.").arg(m_StampTurn * 90));
		return true;
	}
	if(m_Tool == TOOL_Select && !SelectedRooms().empty())
	{
		switch(key)
		{
		case Qt::Key_Left: MoveSelection(-2, 0, false, false, QString()); return true;
		case Qt::Key_Right: MoveSelection(2, 0, false, false, QString()); return true;
		case Qt::Key_Up: MoveSelection(0, 2, false, false, QString()); return true;
		case Qt::Key_Down: MoveSelection(0, -2, false, false, QString()); return true;
		case Qt::Key_Delete:
		case Qt::Key_Backspace: EraseSelection(); return true;
		default: break;
		}
	}
	return false;
}

void AuOldShipPanel::ViewGhost(double gx, double gy, bool hasMouse, std::vector<OldShip::Vec3>& yellow,
		std::vector<OldShip::Vec3>& green, std::vector<OldShip::Vec3>& red)
{
	if(m_ToolState.mirror)
	{
		double reach = IsBuilding() ? OldShip::BuildingSiteRadius(m_Building.industry, m_Deck) : OldShip::GridRadius;
		yellow.push_back(OldShip::Vec3(0, -reach, OldShip::IconLift));
		yellow.push_back(OldShip::Vec3(0, reach, OldShip::IconLift));
	}
	if(m_BoxActive && m_BoxOutline.size() >= 3)
	{
		std::vector<OldShip::Vec3>& into = m_Tool == TOOL_EraseCells || m_StrokeErase ? red : yellow;
		OutlineLines(m_BoxOutline, 0, 0, into);
		if(m_ToolState.mirror)
		{
			const std::vector<OldShip::GridPoint> twin = OldShip::MirrorOutline(m_BoxOutline);
			if(!OldShip::SameOutline(twin, m_BoxOutline))
				OutlineLines(twin, 0, 0, into);
		}
	}
	if(m_Tool == TOOL_Select)
	{
		const std::vector<int> rooms = SelectedRooms();
		for(size_t i = 0; i < rooms.size(); i++)
		{
			OutlineLines(m_Design.rooms[rooms[i]].points, 0, 0, green);
			if(m_MoveActive && (m_MoveDx || m_MoveDy))
				OutlineLines(m_Design.rooms[rooms[i]].points, m_MoveDx, m_MoveDy, m_MoveFits ? green : red);
		}
	}
	if(m_Tool == TOOL_Stamp && hasMouse && !m_Stamp.rooms.empty())
	{
		const OldShip::Stamp stamp = OldShip::TurnStamp(m_Stamp, m_StampTurn);
		int ox = 0, oy = 0;
		OldShip::StampOrigin(stamp, gx, gy, ox, oy);
		QString key = QString("%1|%2|%3|%4|%5|%6").arg(ox).arg(oy).arg(m_StampTurn).arg(m_Deck).arg(m_Revision)
				.arg(m_ToolState.mirror ? 1 : 0);
		if(key != m_StampFitKey)
		{
			OldShip::Design trial(m_Design);
			std::string reason;
			m_StampFits = OldShip::PlaceStamp(trial, Rules(), stamp, ox, oy, m_Deck, m_ToolState.mirror, 0, reason);
			m_StampFitKey = key;
		}
		const std::vector<std::vector<OldShip::GridPoint> > outlines = OldShip::StampOutlines(stamp, ox, oy, m_ToolState.mirror);
		for(size_t i = 0; i < outlines.size(); i++)
			OutlineLines(outlines[i], 0, 0, m_StampFits ? green : red);
	}
}

AuOldShipStampsDlg::AuOldShipStampsDlg(AuOldShipPanel* panel, QWidget* parent) : AuDialog(parent)
{
	m_Panel = panel;
	m_HasChosen = false;
	setAuDlgTitle(tr("Stamps"));
	setAuDlgIcon(QIcon(":data/ScMoveBlock.png"));

	m_List = new QListWidget(this);
	m_List->setMinimumSize(320, 220);
	m_List->setToolTip(tr("<html><b>Stamps</b><br>The standard stamps, then the ones you saved. Double-click one to place "
				"it.</html>"));
	connect(m_List, SIGNAL(itemDoubleClicked(QListWidgetItem*)), SLOT(Use()));
	connect(m_List, SIGNAL(currentRowChanged(int)), SLOT(RowChanged(int)));

	m_UseButton = new QPushButton(tr("Use Stamp"), this);
	m_UseButton->setDefault(true);
	m_UseButton->setToolTip(tr("<html><b>Use Stamp</b><br>Makes the stamp the current tool. Click on the grid to place "
				"it.</html>"));
	connect(m_UseButton, SIGNAL(clicked()), SLOT(Use()));
	m_DeleteButton = new QPushButton(tr("Delete"), this);
	m_DeleteButton->setToolTip(tr("<html><b>Delete</b><br>Deletes a stamp you saved. The standard stamps stay.</html>"));
	connect(m_DeleteButton, SIGNAL(clicked()), SLOT(Delete()));
	m_CodeButton = new QPushButton(tr("Copy Code"), this);
	m_CodeButton->setToolTip(tr("<html><b>Copy Code</b><br>Copies the stamp to the clipboard as text.</html>"));
	connect(m_CodeButton, SIGNAL(clicked()), SLOT(CopyCode()));

	QVBoxLayout* side = new QVBoxLayout;
	side->addWidget(m_UseButton);
	side->addWidget(m_CodeButton);
	side->addWidget(m_DeleteButton);
	side->addStretch(1);

	QHBoxLayout* top = new QHBoxLayout;
	top->addWidget(m_List, 1);
	top->addLayout(side);

	m_Name = new QLineEdit(this);
	m_Name->setMaxLength(AuOldShipNameMax);
	m_Name->setPlaceholderText(tr("Name of the new stamp"));
	QPushButton* saveButton = new QPushButton(tr("Save Selection As Stamp"), this);
	saveButton->setToolTip(tr("<html><b>Save Selection As Stamp</b><br>Saves the selected rooms and their "
				"equipment as a stamp.</html>"));
	connect(saveButton, SIGNAL(clicked()), SLOT(SaveSelection()));
	QHBoxLayout* saveRow = new QHBoxLayout;
	saveRow->addWidget(m_Name, 1);
	saveRow->addWidget(saveButton);

	m_Code = new QLineEdit(this);
	m_Code->setPlaceholderText(tr("Paste a stamp code here"));
	QPushButton* addButton = new QPushButton(tr("Add Stamp From Code"), this);
	addButton->setToolTip(tr("<html><b>Add Stamp From Code</b><br>Adds a stamp from a stamp code.</html>"));
	connect(addButton, SIGNAL(clicked()), SLOT(AddCode()));
	QHBoxLayout* codeRow = new QHBoxLayout;
	codeRow->addWidget(m_Code, 1);
	codeRow->addWidget(addButton);

	m_Message = new QLabel(this);
	m_Message->setWordWrap(true);

	QPushButton* closeButton = new QPushButton(tr("Close"), this);
	connect(closeButton, SIGNAL(clicked()), SLOT(reject()));
	QHBoxLayout* buttons = new QHBoxLayout;
	buttons->addWidget(m_Message, 1);
	buttons->addWidget(closeButton);

	QVBoxLayout* lay = new QVBoxLayout;
	lay->setMargin(4);
	lay->setSpacing(4);
	lay->addLayout(top, 1);
	lay->addLayout(saveRow);
	lay->addLayout(codeRow);
	lay->addLayout(buttons);
	setAuDlgLayout(lay);
	Fill(QString());
}

void AuOldShipStampsDlg::Fill(const QString& select)
{
	m_Stamps.clear();
	for(int i = 0; i < OldShip::StandardStampCount(); i++)
		m_Stamps.append(OldShip::StandardStamp(i));
	m_Standard = m_Stamps.size();
	m_Stamps += AuOldShipPanel::SavedStamps();
	m_List->clear();
	int row = 0;
	for(int i = 0; i < m_Stamps.size(); i++)
	{
		QString name = QString::fromUtf8(m_Stamps[i].name.c_str());
		m_List->addItem(tr("%1  (%2 x %3 cells)").arg(name).arg((m_Stamps[i].w + 1) / 2).arg((m_Stamps[i].h + 1) / 2));
		if(i >= m_Standard && name == select)
			row = i;
	}
	m_List->setCurrentRow(row);
	RowChanged(row);
}

void AuOldShipStampsDlg::RowChanged(int row)
{
	bool valid = row >= 0 && row < m_Stamps.size();
	m_UseButton->setEnabled(valid);
	m_CodeButton->setEnabled(valid);
	m_DeleteButton->setEnabled(valid && row >= m_Standard);
}

void AuOldShipStampsDlg::Use()
{
	int row = m_List->currentRow();
	if(row < 0 || row >= m_Stamps.size())
		return;
	m_Chosen = m_Stamps[row];
	m_HasChosen = true;
	accept();
}

void AuOldShipStampsDlg::Delete()
{
	int row = m_List->currentRow();
	if(row < m_Standard || row >= m_Stamps.size())
		return;
	QList<OldShip::Stamp> saved = AuOldShipPanel::SavedStamps();
	RemoveStampNamed(saved, m_Stamps[row].name);
	AuOldShipPanel::KeepStamps(saved);
	m_Message->setText(tr("Stamp deleted."));
	Fill(QString());
}

void AuOldShipStampsDlg::CopyCode()
{
	int row = m_List->currentRow();
	if(row < 0 || row >= m_Stamps.size())
		return;
	QApplication::clipboard()->setText(AuOldShipPanel::StampCode(m_Stamps[row]));
	m_Message->setText(tr("The stamp code is on the clipboard."));
}

void AuOldShipStampsDlg::SaveSelection()
{
	QString msg;
	bool saved = m_Panel->SaveSelectionAsStamp(m_Name->text(), msg);
	m_Message->setText(saved ? msg : AuOldShipRedText(msg));
	if(saved)
	{
		Fill(m_Name->text().trimmed().left(AuOldShipNameMax));
		m_Name->clear();
	}
}

void AuOldShipStampsDlg::AddCode()
{
	OldShip::Stamp stamp;
	if(!AuOldShipPanel::StampFromCode(m_Code->text(), stamp))
	{
		m_Message->setText(AuOldShipRedText(tr("That is not a stamp code.")));
		return;
	}
	QList<OldShip::Stamp> saved = AuOldShipPanel::SavedStamps();
	RemoveStampNamed(saved, stamp.name);
	saved.append(stamp);
	AuOldShipPanel::KeepStamps(saved);
	m_Message->setText(tr("Added stamp %1.").arg(QString::fromUtf8(stamp.name.c_str())));
	m_Code->clear();
	Fill(QString::fromUtf8(stamp.name.c_str()));
}
