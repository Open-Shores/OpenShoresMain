// Copyright (c) 2026 OpenShores

#include "audesigneroldship.h"
//
#include "auapp.h"
#include "auframe.h"
#include "auglobal.h"
#include "aupushbutton.h"
#include "oldbuildingedit.h"
#include "oldshipedit.h"
#include "oldshipstyle.h"
#include "oldshiptypes.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

static QString WallName(const OldShip::Style& style, int wall)
{
	if(wall >= OldShip::WallCustomBase)
	{
		int at = wall - OldShip::WallCustomBase;
		return at < (int)style.customWalls.size() ? QString::fromUtf8(style.customWalls[at].name.c_str()) : QString();
	}
	return QString::fromUtf8(OldShip::WallPresetName(wall));
}

static const char* const PatternNames[OldShip::PATTERN_Count] =
{
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Plain"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Two-Tone"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Bands"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Stripes Fore And Aft"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Stripes Athwartships"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Checker"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Pickets"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Hazard"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Camo"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Chevrons"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Racing Stripe"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Panel Lines"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Digital Camo"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Gradient"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Waterline")
};

static const char* const FinishNames[OldShip::FINISH_Count] =
{
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Standard"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Weathered"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Polished"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Matte"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Metallic"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Brushed")
};

static const char* const CapNames[OldShip::CAP_Count] =
{
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Flat"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Hip"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Dome"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Mansard"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Ridge"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Terrace")
};

static const char* const InsideWallNames[OldShip::InsideWallCount] =
{
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "By Room Type"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Finished"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Cargo"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Equipment"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Hull Plate"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Deck Grating"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Ceiling Panels"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Ribbed"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Top Plate")
};

static const char* const InsideFloorNames[OldShip::InsideFloorCount] =
{
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Deck Grating"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Hull Plate"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Cargo Deck"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Panels"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Top Plate"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Tread"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Wall Panel"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Equipment Panel")
};

static const char* const InsideCeilingNames[OldShip::InsideCeilingCount] =
{
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "As Built"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Panels"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Hull Plate"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Deck Grating"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Wall Panel"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Cargo"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Equipment Panel")
};

static const char* const InsideLightNames[OldShip::InsideLightCount] =
{
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Bright"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Dim"),
	QT_TRANSLATE_NOOP("AuOldShipStyleDlg", "Dark")
};

AuOldShipProfileView::AuOldShipProfileView(QWidget* parent) : QWidget(parent)
{
	setMinimumSize(120, 200);
}

void AuOldShipProfileView::SetPoints(const std::vector<OldShip::WallPoint>& points)
{
	m_Points = points;
	update();
}

void AuOldShipProfileView::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	painter.fillRect(rect(), QColor(8, 14, 24));
	double scale = MIN((width() - 24) / 5.0, (height() - 24) / 8.0);
	double x0 = 12 + scale * 0.5, y0 = height() - 12;
	painter.setPen(QColor(40, 60, 90));
	for(int foot = 0; foot <= 8; foot++)
		painter.drawLine(QPointF(12, y0 - foot * scale), QPointF(width() - 12, y0 - foot * scale));
	painter.setPen(QColor(70, 100, 140));
	painter.drawLine(QPointF(x0, y0), QPointF(x0, y0 - 8 * scale));
	painter.setRenderHint(QPainter::Antialiasing, true);
	for(size_t i = 0; i + 1 < m_Points.size(); i++)
	{
		painter.setPen(QPen(m_Points[i].window ? QColor(85, 170, 255) : QColor(230, 200, 120), 2.5));
		painter.drawLine(QPointF(x0 + m_Points[i].out * scale, y0 - m_Points[i].up * scale),
				QPointF(x0 + m_Points[i + 1].out * scale, y0 - m_Points[i + 1].up * scale));
	}
}

AuOldShipProfileDlg::AuOldShipProfileDlg(const OldShip::CustomWall& wall, QWidget* parent) : AuDialog(parent)
{
	setAuDlgTitle(tr("Wall Profile"));
	setAuDlgIcon(QIcon(":data/ScTexPalette.png"));

	m_Name = new QLineEdit(QString::fromUtf8(wall.name.c_str()), this);
	m_Name->setMaxLength(AuOldShipNameMax);
	m_Name->setPlaceholderText(tr("Name of the profile"));

	m_Table = new QTableWidget(0, 3, this);
	m_Table->setHorizontalHeaderLabels(QStringList() << tr("Feet Out") << tr("Feet Up") << tr("Window Above"));
	m_Table->horizontalHeader()->setStretchLastSection(true);
	m_Table->verticalHeader()->hide();
	m_Table->setMinimumSize(300, 240);
	m_Table->setToolTip(tr("<html><b>Profile Points</b><br>Cross section of the wall, from the deck up. Each "
				"point is a distance out from the wall line and a height. The first point is 0 out, 0 up. The "
				"last point is 0 out, 8 up. Window Above makes the wall above a point glass.</html>"));
	m_View = new AuOldShipProfileView(this);

	QPushButton* addButton = new QPushButton(tr("Add Point"), this);
	connect(addButton, SIGNAL(clicked()), SLOT(AddPoint()));
	QPushButton* removeButton = new QPushButton(tr("Remove Point"), this);
	connect(removeButton, SIGNAL(clicked()), SLOT(RemovePoint()));
	m_Message = new QLabel(this);
	m_Message->setWordWrap(true);

	QPushButton* okButton = new QPushButton(tr("OK"), this);
	okButton->setDefault(true);
	connect(okButton, SIGNAL(clicked()), SLOT(Accept()));
	QPushButton* cancelButton = new QPushButton(tr("Cancel"), this);
	connect(cancelButton, SIGNAL(clicked()), SLOT(reject()));

	QHBoxLayout* middle = new QHBoxLayout;
	middle->addWidget(m_Table, 1);
	middle->addWidget(m_View);
	QHBoxLayout* rowButtons = new QHBoxLayout;
	rowButtons->addWidget(addButton);
	rowButtons->addWidget(removeButton);
	rowButtons->addStretch(1);
	QHBoxLayout* buttons = new QHBoxLayout;
	buttons->addWidget(m_Message, 1);
	buttons->addWidget(okButton);
	buttons->addWidget(cancelButton);
	QVBoxLayout* lay = new QVBoxLayout;
	lay->setMargin(4);
	lay->setSpacing(4);
	lay->addWidget(m_Name);
	lay->addLayout(middle, 1);
	lay->addLayout(rowButtons);
	lay->addLayout(buttons);
	setAuDlgLayout(lay);

	for(size_t i = 0; i < wall.points.size(); i++)
		AddRow((int)i, wall.points[i]);
	Changed();
}

void AuOldShipProfileDlg::AddRow(int row, const OldShip::WallPoint& point)
{
	m_Table->insertRow(row);
	QDoubleSpinBox* out = new QDoubleSpinBox(m_Table);
	out->setRange(0, 4);
	out->setSingleStep(0.1);
	out->setDecimals(2);
	out->setValue(point.out);
	connect(out, SIGNAL(valueChanged(double)), SLOT(Changed()));
	QDoubleSpinBox* up = new QDoubleSpinBox(m_Table);
	up->setRange(0, 8);
	up->setSingleStep(0.1);
	up->setDecimals(2);
	up->setValue(point.up);
	connect(up, SIGNAL(valueChanged(double)), SLOT(Changed()));
	QCheckBox* window = new QCheckBox(m_Table);
	window->setChecked(point.window);
	connect(window, SIGNAL(clicked()), SLOT(Changed()));
	m_Table->setCellWidget(row, 0, out);
	m_Table->setCellWidget(row, 1, up);
	m_Table->setCellWidget(row, 2, window);
}

std::vector<OldShip::WallPoint> AuOldShipProfileDlg::Points() const
{
	std::vector<OldShip::WallPoint> points;
	for(int row = 0; row < m_Table->rowCount(); row++)
	{
		const QDoubleSpinBox* out = qobject_cast<QDoubleSpinBox*>(m_Table->cellWidget(row, 0));
		const QDoubleSpinBox* up = qobject_cast<QDoubleSpinBox*>(m_Table->cellWidget(row, 1));
		const QCheckBox* window = qobject_cast<QCheckBox*>(m_Table->cellWidget(row, 2));
		if(out && up && window)
			points.push_back(OldShip::WallPoint((float)out->value(), (float)up->value(), window->isChecked()));
	}
	return points;
}

OldShip::CustomWall AuOldShipProfileDlg::Wall() const
{
	OldShip::CustomWall wall;
	wall.name = m_Name->text().trimmed().left(AuOldShipNameMax).toUtf8().constData();
	wall.points = Points();
	return wall;
}

void AuOldShipProfileDlg::AddPoint()
{
	const std::vector<OldShip::WallPoint> points = Points();
	if((int)points.size() >= OldShip::WallPointsMax)
	{
		m_Message->setText(AuOldShipRedText(tr("A profile has at most %1 points.").arg(OldShip::WallPointsMax)));
		return;
	}
	int row = m_Table->currentRow();
	if(row < 0 || row >= (int)points.size() - 1)
		row = MAX((int)points.size() - 2, 0);
	OldShip::WallPoint point;
	if(points.size() >= 2)
		point = OldShip::WallPoint((points[row].out + points[row + 1].out) / 2, (points[row].up + points[row + 1].up) / 2,
				points[row].window);
	AddRow(points.empty() ? 0 : row + 1, point);
	Changed();
}

void AuOldShipProfileDlg::RemovePoint()
{
	int row = m_Table->currentRow();
	if(row <= 0 || row >= m_Table->rowCount() - 1)
	{
		m_Message->setText(AuOldShipRedText(tr("Pick a point between the first and the last to remove.")));
		return;
	}
	m_Table->removeRow(row);
	Changed();
}

void AuOldShipProfileDlg::Changed()
{
	const std::vector<OldShip::WallPoint> points = Points();
	m_View->SetPoints(points);
	m_Message->setText(OldShip::IsWallSound(points) ? QString()
			: AuOldShipRedText(tr("A profile must start at 0 out, 0 up, end at 0 out, 8 up, and never go down.")));
}

void AuOldShipProfileDlg::Accept()
{
	if(m_Name->text().trimmed().isEmpty())
	{
		m_Message->setText(AuOldShipRedText(tr("Give the profile a name first.")));
		return;
	}
	if(!OldShip::IsWallSound(Points()))
	{
		Changed();
		return;
	}
	accept();
}

AuOldShipStyleDlg::AuOldShipStyleDlg(const OldShip::Design& design, int deck, int roomType, QWidget* parent)
	: AuDialog(parent)
{
	m_Style = design.style;
	m_Deck = deck;
	setAuDlgTitle(tr("Ship Style"));
	setAuDlgIcon(QIcon(":data/ScTexPalette.png"));

	m_Walls = new QListWidget(this);
	m_Walls->setMinimumSize(300, 260);
	m_Walls->setToolTip(tr("<html><b>Hull Walls</b><br>Selects the shape of the hull wall and its windows. "
				"Classic is the original wall, set by the armor level. Wall shape does not affect hull volume "
				"or mass.</html>"));
	connect(m_Walls, SIGNAL(currentRowChanged(int)), SLOT(WallPicked(int)));
	m_View = new AuOldShipProfileView(this);
	m_Note = new QLabel(this);
	m_Note->setWordWrap(true);

	m_Scope = new QButtonGroup(this);
	QRadioButton* scopeShip = new QRadioButton(tr("Style the entire design"), this);
	QRadioButton* scopeType = new QRadioButton(tr("Style rooms of a kind"), this);
	QRadioButton* scopeDeck = new QRadioButton(tr("Style deck %1").arg(deck), this);
	QRadioButton* scopeRoom = new QRadioButton(tr("Style rooms by clicking"), this);
	m_Scope->addButton(scopeShip, OldShip::SCOPE_Ship);
	m_Scope->addButton(scopeType, OldShip::SCOPE_Type);
	m_Scope->addButton(scopeDeck, OldShip::SCOPE_Deck);
	m_Scope->addButton(scopeRoom, OldShip::SCOPE_Room);
	scopeShip->setChecked(true);
	m_Type = new QComboBox(this);
	for(int type = OldShip::ROOMTYPE_Barracks; type <= OldShip::ROOMTYPE_LastPainted; type++)
	{
		const OldShip::RoomTypeInfo* info = OldShip::RoomTypeInfoOf(type);
		if(info && info->name)
			m_Type->addItem(QString::fromUtf8(info->name), type);
	}
	m_Type->setCurrentIndex(MAX(m_Type->findData(roomType), 0));

	m_Armor = new QComboBox(this);
	m_Armor->addItem(tr("As The Hull Armor"), -1);
	for(int armor = 0; armor <= 10; armor++)
		m_Armor->addItem(tr("As Armor %1").arg(armor), armor);
	m_Armor->setToolTip(tr("<html><b>Window Look</b><br>Selects the armor level the styled walls resemble. Low "
				"armor has more glass. Does not change hull armor.</html>"));
	m_FollowArmor = new QCheckBox(tr("Walls Follow Armor"), this);
	m_FollowArmor->setChecked(m_Style.wallsFollowArmor);
	m_FollowArmor->setToolTip(tr("<html><b>Walls Follow Armor</b><br>When checked, wall shape varies with "
				"armor level. When unchecked, every wall is drawn exactly as its profile.</html>"));

	QPushButton* newButton = new QPushButton(tr("New Profile..."), this);
	connect(newButton, SIGNAL(clicked()), SLOT(NewProfile()));
	m_EditButton = new QPushButton(tr("Edit Profile..."), this);
	connect(m_EditButton, SIGNAL(clicked()), SLOT(EditProfile()));
	QPushButton* clearButton = new QPushButton(tr("Remove Style"), this);
	clearButton->setToolTip(tr("<html><b>Remove Style</b><br>Removes the wall and window style from the "
				"selection below.</html>"));
	connect(clearButton, SIGNAL(clicked()), SLOT(RemoveStyle()));
	QPushButton* okButton = new QPushButton(tr("Apply"), this);
	okButton->setDefault(true);
	connect(okButton, SIGNAL(clicked()), SLOT(accept()));
	QPushButton* cancelButton = new QPushButton(tr("Cancel"), this);
	connect(cancelButton, SIGNAL(clicked()), SLOT(reject()));

	QVBoxLayout* right = new QVBoxLayout;
	right->addWidget(m_View, 1);
	right->addWidget(m_Note);
	right->addWidget(newButton);
	right->addWidget(m_EditButton);
	QHBoxLayout* top = new QHBoxLayout;
	top->addWidget(m_Walls, 1);
	top->addLayout(right);
	QGridLayout* look = new QGridLayout;
	look->addWidget(new QLabel(tr("Window look"), this), 0, 0);
	look->addWidget(m_Armor, 0, 1);
	look->addWidget(m_FollowArmor, 0, 2);
	QWidget* wallPage = new QWidget(this);
	QVBoxLayout* wallLay = new QVBoxLayout(wallPage);
	wallLay->setMargin(4);
	wallLay->addLayout(top, 1);
	wallLay->addLayout(look);

	OldShip::StylePaint paint;
	bool painted = m_Style.PaintOf(deck, roomType, 0, paint);
	if(!painted)
		paint.first.source = OldShip::PAINT_None;
	OldShip::StyleGlass glass;
	bool tinted = m_Style.GlassOf(deck, roomType, 0, glass);
	OldShip::StyleTrim trim;
	bool trimmed = m_Style.TrimOf(trim);

	QWidget* paintPage = new QWidget(this);
	m_PaintPage = paintPage;
	QGridLayout* pl = new QGridLayout(paintPage);
	pl->setMargin(4);
	for(int k = 0; k < 4; k++)
	{
		m_Source[k] = new QComboBox(paintPage);
		m_Source[k]->addItem(k == 0 ? tr("No Paint") : k == 1 ? tr("No Second Color") : k == 2 ? tr("No Trim Stripe")
				: tr("No Accent Color"), (int)OldShip::PAINT_None);
		m_Source[k]->addItem(tr("A Color"), (int)OldShip::PAINT_Color);
		m_Source[k]->addItem(tr("Empire Primary Color"), (int)OldShip::PAINT_EmpirePrimary);
		m_Source[k]->addItem(tr("Empire Secondary Color"), (int)OldShip::PAINT_EmpireSecondary);
		m_Source[k]->addItem(tr("Empire Tertiary Color"), (int)OldShip::PAINT_EmpireTertiary);
		const OldShip::PaintColor& from = k == 0 ? paint.first : k == 1 ? paint.second : k == 2 ? trim.color : paint.third;
		m_Source[k]->setCurrentIndex(MAX(m_Source[k]->findData((int)(k == 2 && !trimmed ? OldShip::PAINT_None : from.source)), 0));
		m_Source[k]->setToolTip(tr("<html><b>Paint</b><br>Selects a custom color or an empire color. Empire "
					"colors change to match the empire that builds the ship.</html>"));
		m_Color[k] = new AuColorButton(paintPage);
		m_Color[k]->SetColor(QColor(from.r, from.g, from.b));
	}
	m_Opacity = new QSpinBox(paintPage);
	m_Opacity->setRange(10, 100);
	m_Opacity->setSuffix(tr("%"));
	m_Opacity->setValue(MAX(MIN(100, (int)lround(paint.opacity / 2.55)), 10));
	m_Opacity->setToolTip(tr("<html><b>Paint Strength</b><br>How much the paint covers the hull's own texture.</html>"));
	m_Pattern = new QComboBox(paintPage);
	for(int k = 0; k < OldShip::PATTERN_Count; k++)
		m_Pattern->addItem(tr(PatternNames[k]), k);
	m_Pattern->setCurrentIndex(paint.pattern);
	m_Pattern->setToolTip(tr("<html><b>Pattern</b><br>Selects how the paint and second color are arranged on "
				"the hull. Requires a second color.</html>"));
	m_PatternSize = new QDoubleSpinBox(paintPage);
	m_PatternSize->setRange(0.5, 32);
	m_PatternSize->setSingleStep(0.5);
	m_PatternSize->setSuffix(tr(" ft"));
	m_PatternSize->setValue(paint.size / 4.0);
	m_PatternSize->setToolTip(tr("<html><b>Pattern Size</b><br>The size of the pattern. For Two-Tone, the height over the "
				"deck where the second color starts. For Waterline, the height of the line over the keel.</html>"));
	m_PatternAngle = new QSpinBox(paintPage);
	m_PatternAngle->setRange(0, 180);
	m_PatternAngle->setSingleStep(5);
	m_PatternAngle->setPrefix(tr("Angle "));
	m_PatternAngle->setSuffix(QString::fromUtf8("\xC2\xB0"));
	m_PatternAngle->setValue(paint.angle);
	m_PatternAngle->setToolTip(tr("<html><b>Pattern Angle</b><br>Turns the pattern about the ship's vertical axis.</html>"));
	m_PatternSoft = new QSpinBox(paintPage);
	m_PatternSoft->setRange(0, 100);
	m_PatternSoft->setSingleStep(5);
	m_PatternSoft->setPrefix(tr("Soft "));
	m_PatternSoft->setSuffix(tr("%"));
	m_PatternSoft->setValue(paint.soft);
	m_PatternSoft->setToolTip(tr("<html><b>Soft Edge</b><br>Blends the edge between the two colors of the "
				"pattern.</html>"));
	m_Wear = new QSpinBox(paintPage);
	m_Wear->setRange(0, 100);
	m_Wear->setSingleStep(5);
	m_Wear->setPrefix(tr("Worn "));
	m_Wear->setSuffix(tr("%"));
	m_Wear->setValue(paint.wear);
	m_Wear->setToolTip(tr("<html><b>Worn Paint</b><br>Amount of paint chipped away. Wear is greatest along "
				"deck seams.</html>"));
	m_LitStyle = new QComboBox(paintPage);
	m_LitStyle->addItem(tr("Steady"), (int)OldShip::WINDOW_Steady);
	m_LitStyle->addItem(tr("Varied"), (int)OldShip::WINDOW_Varied);
	m_LitStyle->addItem(tr("Flickering"), (int)OldShip::WINDOW_Flicker);
	m_LitStyle->setCurrentIndex(MAX(m_LitStyle->findData((int)(tinted ? glass.lit : 0)), 0));
	m_LitStyle->setToolTip(tr("<html><b>Window Light</b><br>Steady lights all windows equally. Varied lights "
				"windows at different levels. Flickering makes some lights unsteady. Windows are dark when the "
				"power plant is off.</html>"));
	m_Tint = new QCheckBox(tr("Tint Windows"), paintPage);
	m_Tint->setChecked(tinted);
	m_GlassColor = new AuColorButton(paintPage);
	m_GlassColor->SetColor(QColor(glass.r, glass.g, glass.b));
	m_GlassOpacity = new QSpinBox(paintPage);
	m_GlassOpacity->setRange(5, 100);
	m_GlassOpacity->setSuffix(tr("%"));
	m_GlassOpacity->setValue(MAX(MIN(100, (int)lround(glass.opacity / 2.55)), 5));
	m_Lit = new QCheckBox(tr("Lit Windows"), paintPage);
	m_Lit->setChecked(tinted && glass.lit);
	m_Lit->setToolTip(tr("<html><b>Lit Windows</b><br>The windows glow as if the lights were on inside.</html>"));
	m_Finish = new QComboBox(paintPage);
	for(int k = 0; k < OldShip::FINISH_Count; k++)
		m_Finish->addItem(tr(FinishNames[k]), k);
	m_Finish->setCurrentIndex(m_Style.FinishOf(deck, roomType, 0));
	m_Finish->setToolTip(tr("<html><b>Finish</b><br>Selects the surface finish of the hull.</html>"));
	m_TrimLow = new QDoubleSpinBox(paintPage);
	m_TrimLow->setRange(0, 8);
	m_TrimLow->setSingleStep(0.5);
	m_TrimLow->setSuffix(tr(" ft"));
	m_TrimLow->setValue(trim.low);
	m_TrimHigh = new QDoubleSpinBox(paintPage);
	m_TrimHigh->setRange(0, 8);
	m_TrimHigh->setSingleStep(0.5);
	m_TrimHigh->setSuffix(tr(" ft"));
	m_TrimHigh->setValue(trim.high);
	m_TrimLow->setToolTip(tr("<html><b>Trim Stripe</b><br>Paints a stripe around every deck of the design, "
				"between these two heights above the deck.</html>"));
	m_TrimHigh->setToolTip(m_TrimLow->toolTip());
	pl->addWidget(new QLabel(tr("Paint"), paintPage), 0, 0);
	pl->addWidget(m_Source[0], 0, 1);
	pl->addWidget(m_Color[0], 0, 2);
	pl->addWidget(m_Opacity, 0, 3);
	pl->addWidget(new QLabel(tr("Second color"), paintPage), 1, 0);
	pl->addWidget(m_Source[1], 1, 1);
	pl->addWidget(m_Color[1], 1, 2);
	pl->addWidget(m_Pattern, 1, 3);
	pl->addWidget(m_PatternSize, 1, 4);
	pl->addWidget(new QLabel(tr("Accent color"), paintPage), 2, 0);
	pl->addWidget(m_Source[3], 2, 1);
	pl->addWidget(m_Color[3], 2, 2);
	pl->addWidget(m_PatternAngle, 2, 3);
	pl->addWidget(m_PatternSoft, 2, 4);
	pl->addWidget(m_Tint, 3, 0);
	pl->addWidget(m_Lit, 3, 1);
	pl->addWidget(m_GlassColor, 3, 2);
	pl->addWidget(m_GlassOpacity, 3, 3);
	pl->addWidget(m_LitStyle, 3, 4);
	pl->addWidget(new QLabel(tr("Finish"), paintPage), 4, 0);
	pl->addWidget(m_Finish, 4, 1);
	pl->addWidget(m_Wear, 4, 3);
	pl->addWidget(new QLabel(tr("Trim stripe (entire design)"), paintPage), 5, 0);
	pl->addWidget(m_Source[2], 5, 1);
	pl->addWidget(m_Color[2], 5, 2);
	QHBoxLayout* trimRow = new QHBoxLayout;
	trimRow->addWidget(m_TrimLow);
	trimRow->addWidget(m_TrimHigh);
	pl->addLayout(trimRow, 5, 3);
	pl->setRowStretch(6, 1);

	QWidget* capPage = new QWidget(this);
	m_CapPage = capPage;
	QGridLayout* cl = new QGridLayout(capPage);
	cl->setMargin(4);
	cl->addWidget(new QLabel(tr("Shape"), capPage), 0, 1);
	cl->addWidget(new QLabel(tr("Height"), capPage), 0, 2);
	cl->addWidget(new QLabel(tr("Reach From The Edge"), capPage), 0, 3);
	for(int k = 0; k < 2; k++)
	{
		OldShip::StyleCap cap;
		m_Style.CapOf(k ? OldShip::STYLE_Keel : OldShip::STYLE_Roof, deck, roomType, 0, cap);
		m_CapKind[k] = new QComboBox(capPage);
		for(int kind = 0; kind < OldShip::CAP_Count; kind++)
			m_CapKind[k]->addItem(tr(CapNames[kind]), kind);
		m_CapKind[k]->setCurrentIndex(cap.kind);
		m_CapKind[k]->setToolTip(k
				? tr("<html><b>Keel</b><br>The shape of the hull's underside where nothing is below it. Flat is the original. "
					"Shapes do not change hull volume or mass.</html>")
				: tr("<html><b>Roof</b><br>The shape of the hull's top where nothing is above it. Flat is the original. "
					"Shapes do not change hull volume or mass.</html>"));
		m_CapHeight[k] = new QDoubleSpinBox(capPage);
		m_CapHeight[k]->setRange(0.5, 24);
		m_CapHeight[k]->setSingleStep(0.5);
		m_CapHeight[k]->setSuffix(tr(" ft"));
		m_CapHeight[k]->setValue(cap.height);
		m_CapHeight[k]->setToolTip(tr("<html><b>Height</b><br>How far the shape rises from the flat hull at its highest.</html>"));
		m_CapReach[k] = new QDoubleSpinBox(capPage);
		m_CapReach[k]->setRange(1, 50);
		m_CapReach[k]->setSingleStep(1);
		m_CapReach[k]->setSuffix(tr(" ft"));
		m_CapReach[k]->setValue(cap.reach);
		m_CapReach[k]->setToolTip(tr("<html><b>Reach From The Edge</b><br>Distance from the hull edge at which "
					"the shape reaches full height.</html>"));
		cl->addWidget(new QLabel(k ? tr("Keel") : tr("Roof"), capPage), k + 1, 0);
		cl->addWidget(m_CapKind[k], k + 1, 1);
		cl->addWidget(m_CapHeight[k], k + 1, 2);
		cl->addWidget(m_CapReach[k], k + 1, 3);
	}
	cl->setRowStretch(3, 1);

	m_Tabs = new QTabWidget(this);
	m_Tabs->addTab(wallPage, tr("Walls"));
	m_Tabs->addTab(paintPage, tr("Paint"));
	m_Tabs->addTab(capPage, tr("Roofs And Keels"));

	OldShip::StyleInside inside;
	m_Style.InsideOf(deck, roomType, 0, inside);
	QWidget* insidePage = new QWidget(this);
	m_InsidePage = insidePage;
	QGridLayout* il = new QGridLayout(insidePage);
	il->setMargin(4);
	m_InWall = new QComboBox(insidePage);
	for(int k = 0; k < OldShip::InsideWallCount; k++)
		m_InWall->addItem(tr(InsideWallNames[k]), k);
	m_InWall->setCurrentIndex(inside.wall);
	m_InFloor = new QComboBox(insidePage);
	for(int k = 0; k < OldShip::InsideFloorCount; k++)
		m_InFloor->addItem(tr(InsideFloorNames[k]), k);
	m_InFloor->setCurrentIndex(inside.floor);
	m_InCeiling = new QComboBox(insidePage);
	for(int k = 0; k < OldShip::InsideCeilingCount; k++)
		m_InCeiling->addItem(tr(InsideCeilingNames[k]), k);
	m_InCeiling->setCurrentIndex(inside.ceiling);
	m_InLight = new QComboBox(insidePage);
	for(int k = 0; k < OldShip::InsideLightCount; k++)
		m_InLight->addItem(tr(InsideLightNames[k]), k);
	m_InLight->setCurrentIndex(inside.light);
	QString surfaceTip = tr("<html><b>Surface</b><br>Which tile of the ship's own texture sheet covers the walls, the "
				"floor or the ceiling of the room.</html>");
	m_InWall->setToolTip(surfaceTip);
	m_InFloor->setToolTip(surfaceTip);
	m_InCeiling->setToolTip(surfaceTip);
	m_InLight->setToolTip(tr("<html><b>Room Light</b><br>Bright, dim or dark lighting in the room when the ship is built.</html>"));
	const OldShip::PaintColor* insideColors[5] = { &inside.wallColor, &inside.wallSecond, &inside.floorColor,
			&inside.floorSecond, &inside.ceilingColor };
	for(int k = 0; k < 5; k++)
	{
		m_InSource[k] = new QComboBox(insidePage);
		m_InSource[k]->addItem(k == 1 || k == 3 ? tr("No Second Color") : tr("No Paint"), (int)OldShip::PAINT_None);
		m_InSource[k]->addItem(tr("A Color"), (int)OldShip::PAINT_Color);
		m_InSource[k]->addItem(tr("Empire Primary Color"), (int)OldShip::PAINT_EmpirePrimary);
		m_InSource[k]->addItem(tr("Empire Secondary Color"), (int)OldShip::PAINT_EmpireSecondary);
		m_InSource[k]->addItem(tr("Empire Tertiary Color"), (int)OldShip::PAINT_EmpireTertiary);
		m_InSource[k]->setCurrentIndex(MAX(m_InSource[k]->findData((int)insideColors[k]->source), 0));
		m_InSource[k]->setToolTip(tr("<html><b>Interior Paint</b><br>A color of your choice, or one of the interior colors of "
					"the empire that builds the ship.</html>"));
		m_InColor[k] = new AuColorButton(insidePage);
		m_InColor[k]->SetColor(QColor(insideColors[k]->r, insideColors[k]->g, insideColors[k]->b));
	}
	const int insideOpacity[3] = { inside.wallOpacity, inside.floorOpacity, inside.ceilingOpacity };
	for(int k = 0; k < 3; k++)
	{
		m_InOpacity[k] = new QSpinBox(insidePage);
		m_InOpacity[k]->setRange(10, 100);
		m_InOpacity[k]->setSuffix(tr("%"));
		m_InOpacity[k]->setValue(MAX(MIN(100, (int)lround(insideOpacity[k] / 2.55)), 10));
		m_InOpacity[k]->setToolTip(tr("<html><b>Paint Strength</b><br>How much the paint covers the surface's own "
					"texture.</html>"));
	}
	for(int k = 0; k < 2; k++)
	{
		m_InPattern[k] = new QComboBox(insidePage);
		for(int pattern = 0; pattern < OldShip::PATTERN_Count; pattern++)
			if(k == 0 || (pattern != OldShip::PATTERN_TwoTone && pattern != OldShip::PATTERN_Bands))
				m_InPattern[k]->addItem(tr(PatternNames[pattern]), pattern);
		m_InPattern[k]->setCurrentIndex(MAX(m_InPattern[k]->findData((int)(k ? inside.floorPattern : inside.wallPattern)), 0));
		m_InPattern[k]->setToolTip(tr("<html><b>Pattern</b><br>How the paint and the second color share the surface. A "
					"pattern needs a second color.</html>"));
		m_InPatternSize[k] = new QDoubleSpinBox(insidePage);
		m_InPatternSize[k]->setRange(0.5, 32);
		m_InPatternSize[k]->setSingleStep(0.5);
		m_InPatternSize[k]->setSuffix(tr(" ft"));
		m_InPatternSize[k]->setValue((k ? inside.floorSize : inside.wallSize) / 4.0);
		m_InPatternSize[k]->setToolTip(tr("<html><b>Pattern Size</b><br>The size of the pattern. For Two-Tone, the height "
					"over the deck where the second color starts.</html>"));
	}
	il->addWidget(new QLabel(tr("Walls"), insidePage), 0, 0);
	il->addWidget(m_InWall, 0, 1);
	il->addWidget(m_InSource[0], 0, 2);
	il->addWidget(m_InColor[0], 0, 3);
	il->addWidget(m_InOpacity[0], 0, 4);
	il->addWidget(m_InPattern[0], 1, 1);
	il->addWidget(m_InSource[1], 1, 2);
	il->addWidget(m_InColor[1], 1, 3);
	il->addWidget(m_InPatternSize[0], 1, 4);
	il->addWidget(new QLabel(tr("Floor"), insidePage), 2, 0);
	il->addWidget(m_InFloor, 2, 1);
	il->addWidget(m_InSource[2], 2, 2);
	il->addWidget(m_InColor[2], 2, 3);
	il->addWidget(m_InOpacity[1], 2, 4);
	il->addWidget(m_InPattern[1], 3, 1);
	il->addWidget(m_InSource[3], 3, 2);
	il->addWidget(m_InColor[3], 3, 3);
	il->addWidget(m_InPatternSize[1], 3, 4);
	il->addWidget(new QLabel(tr("Ceiling"), insidePage), 4, 0);
	il->addWidget(m_InCeiling, 4, 1);
	il->addWidget(m_InSource[4], 4, 2);
	il->addWidget(m_InColor[4], 4, 3);
	il->addWidget(m_InOpacity[2], 4, 4);
	il->addWidget(new QLabel(tr("Room light"), insidePage), 5, 0);
	il->addWidget(m_InLight, 5, 1);
	il->setRowStretch(6, 1);
	m_Tabs->addTab(insidePage, tr("Interior"));

	QGridLayout* where = new QGridLayout;
	where->addWidget(scopeShip, 0, 0);
	where->addWidget(scopeType, 1, 0);
	where->addWidget(m_Type, 1, 1);
	where->addWidget(scopeDeck, 2, 0);
	where->addWidget(scopeRoom, 3, 0);
	QHBoxLayout* buttons = new QHBoxLayout;
	buttons->addWidget(clearButton);
	buttons->addStretch(1);
	buttons->addWidget(okButton);
	buttons->addWidget(cancelButton);
	QVBoxLayout* lay = new QVBoxLayout;
	lay->setMargin(4);
	lay->setSpacing(4);
	lay->addWidget(m_Tabs, 1);
	lay->addLayout(where);
	lay->addLayout(buttons);
	setAuDlgLayout(lay);

	m_Remove = false;
	Fill(m_Style.WallOf(deck, roomType, 0));
}

void AuOldShipStyleDlg::Fill(int select)
{
	m_Walls->blockSignals(true);
	m_Walls->clear();
	for(int wall = 0; wall < OldShip::WallPresetCount(); wall++)
	{
		QListWidgetItem* item = new QListWidgetItem(QString::fromUtf8(OldShip::WallPresetName(wall)), m_Walls);
		item->setData(Qt::UserRole, wall);
	}
	for(size_t i = 0; i < m_Style.customWalls.size(); i++)
	{
		QListWidgetItem* item = new QListWidgetItem(QString::fromUtf8(m_Style.customWalls[i].name.c_str()), m_Walls);
		item->setData(Qt::UserRole, OldShip::WallCustomBase + (int)i);
	}
	int row = 0;
	for(int i = 0; i < m_Walls->count(); i++)
		if(m_Walls->item(i)->data(Qt::UserRole).toInt() == select)
			row = i;
	m_Walls->blockSignals(false);
	m_Walls->setCurrentRow(row);
	WallPicked(row);
}

int AuOldShipStyleDlg::Wall() const
{
	const QListWidgetItem* item = m_Walls->currentItem();
	return item ? item->data(Qt::UserRole).toInt() : OldShip::WallClassic;
}

int AuOldShipStyleDlg::Scope() const
{
	return m_Scope->checkedId();
}

int AuOldShipStyleDlg::RoomType() const
{
	return m_Type->currentData().toInt();
}

bool AuOldShipStyleDlg::FollowArmor() const
{
	return m_FollowArmor->isChecked();
}

int AuOldShipStyleDlg::ArmorLook() const
{
	return m_Armor->currentData().toInt();
}

OldShip::StyleInside AuOldShipStyleDlg::Inside() const
{
	OldShip::StyleInside inside;
	inside.wall = (uint8_t)m_InWall->currentData().toInt();
	inside.floor = (uint8_t)m_InFloor->currentData().toInt();
	inside.ceiling = (uint8_t)m_InCeiling->currentData().toInt();
	inside.light = (uint8_t)m_InLight->currentData().toInt();
	OldShip::PaintColor* colors[5] = { &inside.wallColor, &inside.wallSecond, &inside.floorColor, &inside.floorSecond,
			&inside.ceilingColor };
	for(int k = 0; k < 5; k++)
	{
		QColor picked = m_InColor[k]->Color();
		colors[k]->source = (uint8_t)m_InSource[k]->currentData().toInt();
		colors[k]->r = (uint8_t)picked.red();
		colors[k]->g = (uint8_t)picked.green();
		colors[k]->b = (uint8_t)picked.blue();
	}
	inside.wallOpacity = (uint8_t)MAX(MIN(255, (int)lround(m_InOpacity[0]->value() * 2.55)), 0);
	inside.floorOpacity = (uint8_t)MAX(MIN(255, (int)lround(m_InOpacity[1]->value() * 2.55)), 0);
	inside.ceilingOpacity = (uint8_t)MAX(MIN(255, (int)lround(m_InOpacity[2]->value() * 2.55)), 0);
	inside.wallPattern = (uint8_t)m_InPattern[0]->currentData().toInt();
	inside.floorPattern = (uint8_t)m_InPattern[1]->currentData().toInt();
	inside.wallSize = (uint8_t)MAX(MIN(255, (int)lround(m_InPatternSize[0]->value() * 4)), 1);
	inside.floorSize = (uint8_t)MAX(MIN(255, (int)lround(m_InPatternSize[1]->value() * 4)), 1);
	return inside;
}

OldShip::StyleCap AuOldShipStyleDlg::Cap(int which) const
{
	OldShip::StyleCap cap;
	cap.kind = (uint8_t)m_CapKind[which & 1]->currentData().toInt();
	cap.height = (float)m_CapHeight[which & 1]->value();
	cap.reach = (float)m_CapReach[which & 1]->value();
	return cap;
}

int AuOldShipStyleDlg::Subject() const
{
	const QWidget* page = m_Tabs->currentWidget();
	if(page == m_PaintPage)
		return 1;
	if(page == m_CapPage)
		return 2;
	if(page == m_InsidePage)
		return 3;
	return 0;
}

OldShip::PaintColor AuOldShipStyleDlg::GetColor(int which) const
{
	OldShip::PaintColor color;
	color.source = (uint8_t)m_Source[which]->currentData().toInt();
	QColor picked = m_Color[which]->Color();
	color.r = (uint8_t)picked.red();
	color.g = (uint8_t)picked.green();
	color.b = (uint8_t)picked.blue();
	return color;
}

OldShip::StylePaint AuOldShipStyleDlg::Paint() const
{
	OldShip::StylePaint paint;
	paint.first = GetColor(0);
	paint.second = GetColor(1);
	paint.opacity = (uint8_t)MAX(MIN(255, (int)lround(m_Opacity->value() * 2.55)), 0);
	paint.pattern = (uint8_t)m_Pattern->currentData().toInt();
	paint.size = (uint8_t)MAX(MIN(255, (int)lround(m_PatternSize->value() * 4)), 1);
	paint.third = GetColor(3);
	paint.angle = (uint8_t)m_PatternAngle->value();
	paint.soft = (uint8_t)m_PatternSoft->value();
	paint.wear = (uint8_t)m_Wear->value();
	return paint;
}

bool AuOldShipStyleDlg::HasGlass() const
{
	return m_Tint->isChecked() || m_Lit->isChecked();
}

OldShip::StyleGlass AuOldShipStyleDlg::Glass() const
{
	OldShip::StyleGlass glass;
	QColor picked = m_GlassColor->Color();
	glass.r = (uint8_t)picked.red();
	glass.g = (uint8_t)picked.green();
	glass.b = (uint8_t)picked.blue();
	glass.opacity = (uint8_t)MAX(MIN(255, (int)lround((m_Tint->isChecked() ? m_GlassOpacity->value() : 0) * 2.55)), 0);
	glass.lit = m_Lit->isChecked() ? (uint8_t)m_LitStyle->currentData().toInt() : (uint8_t)OldShip::WINDOW_Dark;
	return glass;
}

int AuOldShipStyleDlg::Finish() const
{
	return m_Finish->currentData().toInt();
}

OldShip::StyleTrim AuOldShipStyleDlg::Trim() const
{
	OldShip::StyleTrim trim;
	trim.color = GetColor(2);
	trim.low = (float)MIN(m_TrimLow->value(), m_TrimHigh->value());
	trim.high = (float)MAX(m_TrimHigh->value(), m_TrimLow->value());
	return trim;
}

void AuOldShipStyleDlg::WallPicked(int row)
{
	Q_UNUSED(row);
	int wall = Wall();
	m_EditButton->setEnabled(wall >= OldShip::WallCustomBase);
	if(wall >= OldShip::WallCustomBase)
	{
		int at = wall - OldShip::WallCustomBase;
		m_View->SetPoints(at < (int)m_Style.customWalls.size() ? m_Style.customWalls[at].points
				: std::vector<OldShip::WallPoint>());
	}
	else
		m_View->SetPoints(OldShip::WallPresetPoints(wall));
	m_Note->clear();
}

void AuOldShipStyleDlg::NewProfile()
{
	if((int)m_Style.customWalls.size() >= OldShip::CustomWallsMax)
	{
		m_Note->setText(AuOldShipRedText(tr("The design cannot hold any more custom profiles.")));
		return;
	}
	OldShip::CustomWall wall;
	wall.points = Wall() >= OldShip::WallCustomBase && Wall() - OldShip::WallCustomBase < (int)m_Style.customWalls.size()
			? m_Style.customWalls[Wall() - OldShip::WallCustomBase].points : OldShip::WallPresetPoints(Wall());
	if(wall.points.empty())
	{
		wall.points.push_back(OldShip::WallPoint(0, 0, false));
		wall.points.push_back(OldShip::WallPoint(1, 1, true));
		wall.points.push_back(OldShip::WallPoint(1, 6, false));
		wall.points.push_back(OldShip::WallPoint(0, 8, false));
	}
	AuOldShipProfileDlg dlg(wall, this);
	if(dlg.exec() != QDialog::Accepted)
		return;
	m_Style.customWalls.push_back(dlg.Wall());
	Fill(OldShip::WallCustomBase + (int)m_Style.customWalls.size() - 1);
}

void AuOldShipStyleDlg::EditProfile()
{
	int at = Wall() - OldShip::WallCustomBase;
	if(at < 0 || at >= (int)m_Style.customWalls.size())
		return;
	AuOldShipProfileDlg dlg(m_Style.customWalls[at], this);
	if(dlg.exec() != QDialog::Accepted)
		return;
	m_Style.customWalls[at] = dlg.Wall();
	Fill(OldShip::WallCustomBase + at);
}

void AuOldShipStyleDlg::RemoveStyle()
{
	m_Remove = true;
	accept();
}

void AuOldShipPanel::InitStyleState()
{
	m_StyleWall = OldShip::WallClassic;
	m_StyleArmor = -1;
	m_StyleRemove = false;
	m_StyleSubject = 0;
	m_StyleGlassOn = false;
	m_StyleFinish = OldShip::FINISH_Standard;
}

void AuOldShipPanel::ShipStyle()
{
	AuOldShipStyleDlg dlg(m_Design, m_Deck, m_Tool == TOOL_Room ? m_ToolArg : OldShip::ROOMTYPE_Hall, auApp->Frame());
	if(auApp->Frame()->ExecDialog(dlg) != QDialog::Accepted)
		return;
	m_Design.style.customWalls = dlg.Style().customWalls;
	m_Design.style.wallsFollowArmor = dlg.FollowArmor();
	m_StyleWall = dlg.Wall();
	m_StyleArmor = dlg.ArmorLook();
	m_StyleRemove = dlg.Remove();
	m_StyleSubject = dlg.Subject();
	m_StylePaint = dlg.Paint();
	m_StyleGlassOn = dlg.HasGlass();
	m_StyleGlass = dlg.Glass();
	m_StyleFinish = dlg.Finish();
	m_StyleCap[0] = dlg.Cap(0);
	m_StyleCap[1] = dlg.Cap(1);
	m_StyleInside = dlg.Inside();
	if(m_StyleSubject == 1 && !m_StyleRemove)
	{
		if(dlg.Trim().color.source == OldShip::PAINT_None)
			m_Design.style.Clear(OldShip::STYLE_Trim, OldShip::SCOPE_Ship, 0, 0, 0);
		else
			m_Design.style.SetTrim(dlg.Trim());
	}
	if(dlg.Scope() == OldShip::SCOPE_Room)
	{
		ClearTool();
		m_Tool = TOOL_Style;
		m_Status->setText(ToolHint());
		DesignChanged();
		return;
	}
	ApplyStyle(dlg.Scope(), m_Deck, dlg.RoomType(), 0);
	m_Status->setText(m_StyleRemove ? tr("Style removed.") : m_StyleSubject == 1 ? tr("Painted.")
			: m_StyleSubject == 2 ? tr("Roofs and keels shaped.") : m_StyleSubject == 3 ? tr("Interior styled.")
			: tr("%1 applied.").arg(WallName(m_Design.style, m_StyleWall)));
	DesignChanged();
}

void AuOldShipPanel::ApplyStyle(int scope, int deck, int type, int number)
{
	OldShip::Style& style = m_Design.style;
	if(m_StyleRemove && scope != OldShip::SCOPE_Room)
	{
		QList<int> parts;
		if(m_StyleSubject == 3)
			parts << OldShip::STYLE_Inside;
		else if(m_StyleSubject == 2)
			parts << OldShip::STYLE_Roof << OldShip::STYLE_Keel;
		else if(m_StyleSubject == 1)
			parts << OldShip::STYLE_Paint << OldShip::STYLE_Glass << OldShip::STYLE_Finish;
		else
			parts << OldShip::STYLE_Wall << OldShip::STYLE_Armor;
		for(int i = 0; i < parts.size(); i++)
			style.ClearUnder(parts[i], scope, deck, type);
	}
	if(m_StyleSubject == 3)
	{
		if(m_StyleRemove)
			style.Clear(OldShip::STYLE_Inside, scope, deck, type, number);
		else
			style.SetInside(scope, deck, type, number, m_StyleInside);
		return;
	}
	if(m_StyleSubject == 2)
	{
		for(int k = 0; k < 2; k++)
		{
			int part = k ? OldShip::STYLE_Keel : OldShip::STYLE_Roof;
			if(m_StyleRemove || m_StyleCap[k].kind == OldShip::CAP_Flat)
				style.Clear(part, scope, deck, type, number);
			else
				style.SetCap(part, scope, deck, type, number, m_StyleCap[k]);
		}
		return;
	}
	if(m_StyleSubject == 1)
	{
		if(m_StyleRemove || m_StylePaint.first.source == OldShip::PAINT_None)
			style.Clear(OldShip::STYLE_Paint, scope, deck, type, number);
		else
			style.SetPaint(scope, deck, type, number, m_StylePaint);
		if(m_StyleRemove || !m_StyleGlassOn)
			style.Clear(OldShip::STYLE_Glass, scope, deck, type, number);
		else
			style.SetGlass(scope, deck, type, number, m_StyleGlass);
		if(m_StyleRemove || m_StyleFinish == OldShip::FINISH_Standard)
			style.Clear(OldShip::STYLE_Finish, scope, deck, type, number);
		else
			style.SetFinish(scope, deck, type, number, m_StyleFinish);
		return;
	}
	if(m_StyleRemove)
	{
		style.Clear(OldShip::STYLE_Wall, scope, deck, type, number);
		style.Clear(OldShip::STYLE_Armor, scope, deck, type, number);
		return;
	}
	style.SetWall(scope, deck, type, number, m_StyleWall);
	if(m_StyleArmor >= 0)
		style.SetArmor(scope, deck, type, number, m_StyleArmor);
	else
		style.Clear(OldShip::STYLE_Armor, scope, deck, type, number);
}

void AuOldShipPanel::StyleClick(double gx, double gy, Qt::KeyboardModifiers mods)
{
	OldShip::Editor editor(m_Design, Rules());
	int at = editor.RoomAt(m_Deck, gx, gy);
	if(at < 0 || OldShip::IsRoofType(m_Design.rooms[at].type))
	{
		m_Status->setText(AuOldShipRedText(tr("There is no room there.")));
		return;
	}
	const OldShip::Room& room = m_Design.rooms[at];
	bool wasRemove = m_StyleRemove;
	if(mods & Qt::ShiftModifier)
		m_StyleRemove = true;
	ApplyStyle(OldShip::SCOPE_Room, room.deck, room.type, room.style);
	bool removed = m_StyleRemove;
	m_StyleRemove = wasRemove;
	int shown = OldShip::RoomNumberShown(room.style);
	m_Status->setText(removed ? tr("Style removed from %1 %2.").arg(RoomName(room.type)).arg(shown)
			: m_StyleSubject == 1 ? tr("%1 %2 painted.").arg(RoomName(room.type)).arg(shown)
			: m_StyleSubject == 2 ? tr("Roof and keel of %1 %2 shaped.").arg(RoomName(room.type)).arg(shown)
			: m_StyleSubject == 3 ? tr("Interior of %1 %2 styled.").arg(RoomName(room.type)).arg(shown)
			: tr("%1 applied to %2 %3.").arg(WallName(m_Design.style, m_StyleWall)).arg(RoomName(room.type)).arg(shown));
	DesignChanged();
}

QString AuOldShipPanel::StyleHint() const
{
	return m_StyleRemove ? tr("Click rooms to remove their style.")
			: m_StyleSubject == 1 ? tr("Click rooms to paint them. Shift-click removes paint from a room. "
					"Escape cancels.")
			: m_StyleSubject == 2 ? tr("Click rooms to shape the roof and keel. Shift-click removes the shapes "
					"from a room. Escape cancels.")
			: m_StyleSubject == 3 ? tr("Click rooms to apply this interior. Shift-click removes the interior "
					"from a room. Escape cancels.")
			: tr("Click rooms to apply %1. Shift-click removes the style from a room. Escape cancels.")
				.arg(WallName(m_Design.style, m_StyleWall));
}

void AuOldShipPanel::PruneStyle()
{
	std::vector<OldShip::StyleRule>& rules = m_Design.style.rules;
	for(size_t i = rules.size(); i-- > 0;)
	{
		if(rules[i].scope == OldShip::SCOPE_Deck)
		{
			bool used = false;
			for(size_t r = 0; r < m_Design.rooms.size() && !used; r++)
				used = m_Design.rooms[r].deck == rules[i].deck;
			if(!used)
				rules.erase(rules.begin() + i);
			continue;
		}
		if(rules[i].scope != OldShip::SCOPE_Room)
			continue;
		bool found = false;
		for(size_t r = 0; r < m_Design.rooms.size() && !found; r++)
			found = m_Design.rooms[r].deck == rules[i].deck && m_Design.rooms[r].type == rules[i].type
					&& (m_Design.rooms[r].style & 255) == rules[i].number;
		if(!found)
			rules.erase(rules.begin() + i);
	}
}
