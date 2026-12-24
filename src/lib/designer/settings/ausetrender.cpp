//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: ausetrender.cpp,v 1.23 2022/05/19 16:33:23 daveh Exp $
// Copyright (c) 2022 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#include "ausetrender.h"
//
#include "auapp.h"
#include "auclientglobal.h"
#include "aujoystick.h"
#include "auframe.h"
#include "augleffects.h"
#include "auglsl.h"
#include "auvolclouds.h"
#include <daperson.h>
#include <davehicle.h>
#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <QFrame>
#include <QGroupBox>
#include <QResizeEvent>
#include <QScrollBar>
#include <QToolButton>
#include <memory>

static int s_RenderStyle = 1;

class AuRenderBox : public QGroupBox
{
public:
	AuRenderBox(const QString& title, const QString& section, bool wide, QWidget* parent) : QGroupBox(title, parent),
			m_Wide(wide), m_Pairs(1), m_Style(0), m_Open(false), m_Any(true), m_Toggle(0), m_Grid(new QGridLayout(this)),
			m_Search(section.toLower() + " " + title.toLower())
	{
		m_Grid->setContentsMargins(8, 14, 8, 6);
		m_Grid->setHorizontalSpacing(8);
		m_Grid->setVerticalSpacing(4);
	}

	void Row(QWidget* label, QWidget* control=0, QWidget* value=0)
	{
		Item item;
		item.w[0] = label;
		item.w[1] = control;
		item.w[2] = value;
		item.style = m_Style;
		item.text = m_Search;
		for(int i=0; i<3; i++)
		{
			QWidget* w = item.w[i];
			if(!w)
				continue;
			w->setParent(this);
			if(QLabel* l = qobject_cast<QLabel*>(w))
				item.text += " " + l->text().toLower();
			else if(QAbstractButton* b = qobject_cast<QAbstractButton*>(w))
				item.text += " " + b->text().toLower();
			else if(QComboBox* c = qobject_cast<QComboBox*>(w))
				for(int ci=0; ci<c->count(); ci++)
					item.text += " " + c->itemText(ci).toLower();
		}
		if(value)
		{
			if(QLabel* l = qobject_cast<QLabel*>(value))
				l->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
			value->setMinimumWidth(64);
		}
		m_Items << item;
	}

	void Style(int style)
	{
		m_Style = style;
	}

	void Fold(const QString& text)
	{
		m_Toggle = new QToolButton(this);
		m_Toggle->setText(text);
		m_Toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		m_Toggle->setArrowType(Qt::RightArrow);
		m_Toggle->setAutoRaise(true);
		QObject::connect(m_Toggle, &QToolButton::clicked, this, [this]()
		{
			m_Open = !m_Open;
			m_Toggle->setArrowType(m_Open ? Qt::DownArrow : Qt::RightArrow);
			Relayout();
		});
	}

	bool Update(int pairs, const QString& query)
	{
		m_Pairs = pairs;
		m_Query = query;
		Relayout();
		return m_Any;
	}

	bool Wide() const
	{
		return m_Wide;
	}

private:
	struct Item
	{
		QWidget*						w[3];
		int								style;
		QString							text;
	};

	void Relayout()
	{
		while(QLayoutItem* li = m_Grid->takeAt(0))
			delete li;
		for(int c=0; c<6; c++)
			m_Grid->setColumnStretch(c, 0);
		int line = 0;
		int slot = 0;
		m_Any = false;
		bool open = !m_Toggle || m_Open || !m_Query.isEmpty();
		if(m_Toggle)
		{
			m_Grid->addWidget(m_Toggle, line++, 0, 1, 3*m_Pairs, Qt::AlignLeft);
			m_Toggle->show();
		}
		for(int ii = 0; ii < m_Items.size(); ii++)
		{
			const Item& item = m_Items[ii];
			bool match = item.style <= s_RenderStyle && (m_Query.isEmpty() || item.text.contains(m_Query));
			if(match)
				m_Any = true;
			if(!match || !open)
			{
				for(int i=0; i<3; i++)
					if(item.w[i])
						item.w[i]->hide();
				continue;
			}
			int col = slot*3;
			if(!item.w[1] && !item.w[2])
				m_Grid->addWidget(item.w[0], line, col, 1, 3);
			else
			{
				m_Grid->addWidget(item.w[0], line, col);
				if(item.w[1])
					m_Grid->addWidget(item.w[1], line, col + 1, 1, item.w[2] ? 1 : 2);
				if(item.w[2])
					m_Grid->addWidget(item.w[2], line, col + 2);
			}
			for(int i=0; i<3; i++)
				if(item.w[i])
					item.w[i]->show();
			if(++slot >= m_Pairs)
			{
				slot = 0;
				line++;
			}
		}
		for(int p=0; p<m_Pairs; p++)
			m_Grid->setColumnStretch(p*3 + 1, 1);
	}

	bool								m_Wide;
	int									m_Pairs;
	int									m_Style;
	bool								m_Open;
	bool								m_Any;
	QToolButton*						m_Toggle;
	QGridLayout*						m_Grid;
	QString								m_Search;
	QString								m_Query;
	QList<Item>							m_Items;
};

class AuRenderSection : public QWidget
{
public:
	AuRenderSection(const QString& title, QWidget* parent) : QWidget(parent), m_Title(title), m_Cols(2), m_Any(true),
			m_Grid(new QGridLayout(this))
	{
		m_Header = new QLabel(title, this);
		m_Header->setStyleSheet("QLabel { color: white; font-weight: bold; }");
		m_Grid->setContentsMargins(0, 0, 0, 0);
		m_Grid->setHorizontalSpacing(8);
		m_Grid->setVerticalSpacing(8);
	}

	AuRenderBox* Box(const QString& title, bool wide=false)
	{
		AuRenderBox* box = new AuRenderBox(title, m_Title, wide, this);
		m_Boxes << box;
		return box;
	}

	void SetQuery(const QString& query)
	{
		m_Query = query;
		Relayout();
	}

	void Relayout()
	{
		while(QLayoutItem* li = m_Grid->takeAt(0))
			delete li;
		m_Grid->setColumnStretch(0, 1);
		m_Grid->setColumnStretch(1, m_Cols == 2 ? 1 : 0);
		m_Grid->addWidget(m_Header, 0, 0, 1, m_Cols);
		int line = 1;
		int slot = 0;
		m_Any = false;
		for(int bi = 0; bi < m_Boxes.size(); bi++)
		{
			AuRenderBox* box = m_Boxes[bi];
			bool vis = box->Update(box->Wide() && m_Cols == 2 ? 2 : 1, m_Query);
			if(!vis)
			{
				box->hide();
				continue;
			}
			m_Any = true;
			if(box->Wide() || m_Cols == 1)
			{
				if(slot)
				{
					line++;
					slot = 0;
				}
				m_Grid->addWidget(box, line++, 0, 1, m_Cols);
			}
			else
			{
				m_Grid->addWidget(box, line, slot);
				if(++slot >= m_Cols)
				{
					slot = 0;
					line++;
				}
			}
			box->show();
		}
		m_Header->setVisible(m_Any);
		setVisible(m_Any);
	}

	bool Any() const
	{
		return m_Any;
	}

	const QString& Title() const
	{
		return m_Title;
	}

protected:
	virtual void resizeEvent(QResizeEvent* e)
	{
		QWidget::resizeEvent(e);
		int cols = e->size().width() >= 640 ? 2 : 1;
		if(cols != m_Cols)
		{
			m_Cols = cols;
			Relayout();
		}
	}

private:
	QString								m_Title;
	int									m_Cols;
	bool								m_Any;
	QGridLayout*						m_Grid;
	QLabel*								m_Header;
	QString								m_Query;
	QList<AuRenderBox*>					m_Boxes;
};

static AuRenderSection* AddRenderSection(const QString& title, QWidget* content, QVBoxLayout* lay,
		QList<AuRenderSection*>& sections)
{
	AuRenderSection* section = new AuRenderSection(title, content);
	lay->addWidget(section);
	sections << section;
	return section;
}

static void ApplyGraphicsStyle(bool classic)
{
	AuVolClouds::SetClassic(classic);
	AuGlobal::SetClassicGraphics(classic);
	AuVolClouds::SetWaterMode(g_Au.Settings().readNumEntry("/Settings/WaterMode", 1));
	AuVolClouds::SetGiantMode(g_Au.Settings().readNumEntry("/Settings/GiantMode", 1));
	AuVolClouds::SetAtmMode(g_Au.Settings().readNumEntry("/Settings/AtmosphereMode", 1));
	AuVolClouds::SetBeltMode(g_Au.Settings().readNumEntry("/Settings/BeltMode", 1));
	AuVolClouds::SetNebulaMode(g_Au.Settings().readNumEntry("/Settings/NebulaMode", 1));
	AuVolClouds::SetWormholeMode(g_Au.Settings().readNumEntry("/Settings/WormholeMode", 1));
	AuGLSLShader::SetPerPixelLighting(!classic && g_Au.PerPixelLighting());
	AuGLSLShader::SetShadows(!classic && g_Au.Shadows());
}

AuSetRender::AuSetRender(bool glContextOk, QWidget *parent) : QWidget(parent)
{
	bool expRunning = AuGLSLShader::ExpGraphics();
	s_RenderStyle = g_Au.Settings().readNumEntry("/Settings/GraphicsStyle", -1);
	if(s_RenderStyle < 0 || s_RenderStyle > 2)
		s_RenderStyle = g_Au.Settings().readNumEntry("/Settings/ExpGraphics", 0) == 1 || expRunning ? 2 : 1;
	QPushButton* queryVers = new QPushButton(tr("OpenGL Versions"));
	if(glContextOk)
		queryVers->setToolTip(tr("<html><b>Query OpenGL Versions</b><br>"
					"Attempts to determine what OpenGL versions are supported by the video device, if any. "
					"<b>This program requires %1.</b>"
					"</html>").arg(GLFuncName));
	else
		queryVers->setToolTip(tr("<html><b>Query OpenGL Versions</b><br>"
					"Attempts to determine what OpenGL versions are supported by the video device, if any. "
					"<b>This program requires %1.</b><br>"
					"This button is disabled because OpenGL has not been initialized. "
					"To use this button, display this window after entering the game or designer. "
					"</html>").arg(GLFuncName));
	connect(queryVers, SIGNAL(clicked()), SLOT(QueryOpenGLVersions()));
	queryVers->setEnabled(glContextOk);

	m_OpenGLInfo = new QLabel(tr("Fragment shaders require 16 texture units."));
	m_OpenGLInfo->setAlignment(Qt::AlignRight|Qt::AlignVCenter);

	QPushButton* resetDefault = new QPushButton(tr("Default"));
	resetDefault->setToolTip(tr("<html><b>Default Configuration</b><br>"
				"Restores render slide controls to default values. "
				"</html>"));
	connect(resetDefault, SIGNAL(clicked()), SLOT(ResetDefault()));

	QPushButton* lowMemoryDefault = new QPushButton(tr("Low Memory"));
	lowMemoryDefault->setToolTip(tr("<html><b>Low Memory Configuration</b><br>"
				"Configures render slide controls to values that may be better for computers with low memory. "
				"</html>"));
	connect(lowMemoryDefault, SIGNAL(clicked()), SLOT(LowMemoryDefault()));

	QPushButton* maxGraphicsDefault = new QPushButton(tr("Max Graphics"));
	maxGraphicsDefault->setToolTip(tr("<html><b>Max Graphics Configuration</b><br>"
				"Configures render slide controls to values that are very demanding on graphics and memory. "
				"</html>"));
	connect(maxGraphicsDefault, SIGNAL(clicked()), SLOT(MaxGraphicsDefault()));

	cbdrawme = new QComboBox(this);
	cbdrawme->addItem(tr("Draw Full Body"), 1);
	cbdrawme->addItem(tr("Draw Headless Body"), 2);
	cbdrawme->addItem(tr("Draw No Body"), 0);
	cbdrawme->setToolTip(tr("<html>Choose how the 3D model of your body is drawn in your scene. "
				"With some DNA, it may be helpful to turn off some or all of your body, to remove parts that block your view. "
				"<br>"
				"This setting does not affect the way your body is drawn in other players' scenes. "
				"</html>"));
	int cur = cbdrawme->findData(g_Au.DrawBodyModel());
	cbdrawme->setCurrentIndex(cur);
	connect(cbdrawme, SIGNAL(currentIndexChanged(int)), SLOT(SetDrawBody(int)));

	ckdrawgun = new QCheckBox(tr("Draw Current Item Model"));
	ckdrawgun->setCheckState(g_Au.DrawGun()?Qt::Checked:Qt::Unchecked);
	ckdrawgun->setToolTip(tr("<html>When checked, the 3D model of your current item is drawn in the scene.<br>"
				"When unchecked, the 3D model of your current item is not drawn in the scene.</html>"));
	connect(ckdrawgun, SIGNAL(stateChanged(int)), SLOT(SetDrawGun(int)));

	ckdrawframedpics = new QCheckBox(tr("Draw Framed Pictures"));
	ckdrawframedpics->setCheckState(g_Au.DrawFramedPictures()?Qt::Checked:Qt::Unchecked);
	ckdrawframedpics->setToolTip(tr("<html>When checked, picture frame contents are downloaded from the Internet and shown "
				"in the frame.<br>"
				"When unchecked, picture frame contents are not download from the Internet; "
				"an internal image selected randomly is shown in the frame.<br>"
				"<b>Changes to this setting only affect pictures that have not yet appeared in your scene during this "
				"session.</b></html>"));
	connect(ckdrawframedpics, SIGNAL(stateChanged(int)), SLOT(SetDrawFramedPictures(int)));

	ckdrawsky = new QCheckBox(tr("Draw Sky Box (Galaxy and Nebula)"));
	ckdrawsky->setCheckState(g_Au.DrawSkyBox()?Qt::Checked:Qt::Unchecked);
	ckdrawsky->setToolTip(tr("<html>"
				"The sky box is generated based on your current sector's location in the universe. "
				"It is regenerated when you move from one sector to another. "
				"<br>"
				"When checked, the sky box of the galaxy is drawn in the scene. "
				"<br>"
				"When unchecked, the sky box of the galaxy is not drawn in the scene.</html>"));
	connect(ckdrawsky, SIGNAL(stateChanged(int)), SLOT(SetDrawSkyBox(int)));

	ckdrawneb = new QCheckBox(tr("Draw Nebula Cloud"));
	ckdrawneb->setCheckState(g_Au.DrawNebulaCloud()?Qt::Checked:Qt::Unchecked);
	ckdrawneb->setToolTip(tr("<html>When checked, a cloudy effect is painted in the scene when you are in a nebula. "
				"The color and density of the nebula cloud is based on your position in the galaxy relative to the nebula.<br>"
				"When unchecked, the nebula cloud is not painted in the scene.</html>"));
	connect(ckdrawneb, SIGNAL(stateChanged(int)), SLOT(SetDrawNebulaCloud(int)));

	ckdrawspecks = new QCheckBox(tr("Draw Small Rocks in Space"));
	ckdrawspecks->setCheckState(g_Au.DrawSpecks()?Qt::Checked:Qt::Unchecked);
	ckdrawspecks->setToolTip(tr("<html>When checked, small rocks are painted in the scene when you are in space. "
				"Small rocks help to provide a sense of motion in otherwise empty space.<br>"
				"When unchecked, the small rocks are not painted in the scene.</html>"));
	connect(ckdrawspecks, SIGNAL(stateChanged(int)), SLOT(SetDrawSpecks(int)));

	ckdrawprecip = new QCheckBox(tr("Draw Rain/Snow Effects"));
	ckdrawprecip->setCheckState(g_Au.DrawWeatherEffects()?Qt::Checked:Qt::Unchecked);
	ckdrawprecip->setToolTip(tr("<html>When checked, the rain/snow effects are drawn in the scene.<br>"
		"When unchecked, the rain/snow effects are not drawn in the scene.</html>"));
	connect(ckdrawprecip, SIGNAL(stateChanged(int)), SLOT(SetDrawWeatherEffects(int)));

	ckdrawhelmethud = new QCheckBox(tr("Draw Helmet HUD When Screen Elements Are Hidden"));
	ckdrawhelmethud->setCheckState(g_Au.DrawHelmetHUDAlways()?Qt::Checked:Qt::Unchecked);
	ckdrawhelmethud->setToolTip(tr("<html>When checked, the helmet HUD is drawn even if screen elements are hidden.<br>"
		"When unchecked, the helmet HUD is not drawn when scene elements are hidden.</html>"));
	connect(ckdrawhelmethud, SIGNAL(stateChanged(int)), SLOT(SetDrawHelmetHUDAlways(int)));

	QCheckBox* classicLoadingAnimation = new QCheckBox(tr("Use classic loading animation"));
	classicLoadingAnimation->setChecked(g_Au.Settings().readBoolEntry("/Settings/UseClassicLoadingAnimation", false));
	classicLoadingAnimation->setToolTip(tr("<html>Use the classic star animation during loading and warp travel.<br>"
			"Uncheck to use the modern tunnel animation. Wormhole travel keeps its own animation.</html>"));
	connect(classicLoadingAnimation, SIGNAL(stateChanged(int)), SLOT(SetUseClassicLoadingAnimation(int)));

	m_SkyBoxMipmap = new QCheckBox(tr("Mipmap Sky Box Texture"));
	m_SkyBoxMipmap->setCheckState(g_Au.SkyBoxMipMap()?Qt::Checked:Qt::Unchecked);
	m_SkyBoxMipmap->setToolTip(tr("<html>Mipmapping helps eliminate sparkling when a texture image gets reduced in size. "
				"<br>"
				"%1 If the sky box texture size is too high, mipmapping will blend stars away to faint grey dots or nothing at all."
				"<br>"
				"Mipmapping increases the amount of texture memory used by the sky box. "
				"<b>You must move to a different sector or the program must be restarted for this change to take effect.</b>"
				"</html>").arg(g_Au.MiddleDotSymbol()));
	connect(m_SkyBoxMipmap, SIGNAL(stateChanged(int)), SLOT(SetSkyBoxMipmap(int)));

	ckbumpmapseas = new QCheckBox(tr("Bump Map Sea Surfaces"));
	ckbumpmapseas->setCheckState(g_Au.BumpMapSeas()?Qt::Checked:Qt::Unchecked);
	ckbumpmapseas->setToolTip(tr("<html><p>Bump mapping makes shiny highlights of suns where they reflect off the sea. "
				"Bump mapping is applied to seas of water, lava and supercooled liquid when the viewer is within atmosphere range "
				"of a globe or ringworld.</p>"
				"<p>When checked, sea surfaces are bump mapped.</p>"
				"<p>When unchecked, sea surfaces are not bump mapped. "
				"Turn off bump mapping to reduce shader load and texture memory usage.</p>"
				"</html>"));
	connect(ckbumpmapseas, SIGNAL(stateChanged(int)), SLOT(SetBumpMapSeas(int)));

	// Max Lights
	QLabel* maxLightsLabel = new QLabel(tr("Light Sources"));

	m_MaxLightsLabel = new QLabel(QString("%1 Lights").arg(g_Au.MaxLights()));

	maxLightsSlider = new QSlider(Qt::Horizontal, this);
	maxLightsSlider->setRange(3, MAX_POINT_LIGHTS);
	maxLightsSlider->setSingleStep(1);
	maxLightsSlider->setPageStep(1);
	maxLightsSlider->setValue(g_Au.MaxLights());
	maxLightsSlider->setToolTip(tr("<html><b>Light Sources</b><br>"
				"Light sources illuminate objects in the scene. "
				"Dynamic lighting calculations consider brightness and distance, among many factors. "
				"A large number of light sources could significantly reduce frame rate, depending on the GPU. "
				"<br>"
				"%1 This setting does not affect light from suns. "
				"<br>"
				"%1 This setting does not affect things that glow. "
				"<br>"
				"<b>The program must be restarted for this change to take effect.</b>"
				"</html>").arg(g_Au.MiddleDotSymbol()));
	connect(maxLightsSlider, SIGNAL(valueChanged(int)), SLOT(SetMaxLights(int)));

	// Sky box size
	QLabel* skyboxsizelabel = new QLabel(tr("Sky Box Texture Size"));

	m_SkyBoxSizeLabel = new QLabel(tr("%1 pixels").arg(g_Au.SkyBoxPaneSize()));

	m_SkyBoxSizeSlider = new QSlider(Qt::Horizontal, this);
	m_SkyBoxSizeSlider->setRange(256, 4096);
	m_SkyBoxSizeSlider->setSingleStep(1);
	m_SkyBoxSizeSlider->setPageStep(1);
	m_SkyBoxSizeSlider->setValue(g_Au.SkyBoxPaneSize());
	m_SkyBoxSizeSlider->setToolTip(tr("<html><b>Sky Box Texture Size</b><br>"
				"The sky box texture is generated based on your current sector's location in the universe. "
				"It is regenerated when you move from one sector to another. "
				"<br>"
				"%1 1/2 the width of the view window is recommended, for best overall quality. "
				"<br>"
				"%1 As sky box size increases, background stars become tinier and fainter; "
				"the milky way becomes less dense and bright. "
				"<br>"
				"%1 If the texture is too large, stars will appear as tiny sparkles or they will not be visible at all. "
				"<br>"
				"%1 At high resolution, <i>mipmapping</i> may blur the stars away completely. "
				"<br>"
				"%1 The sky box texture is generated regardless of the <i>Draw Sky Box</i> setting. "
				"<br>"
				"Reduce sky box texture size to lower the amount of texture memory used by the sky box. "
				"<b>You must move to a different sector or the program must be restarted for this change to take effect.</b>"
				"</html>").arg(g_Au.MiddleDotSymbol()));
	connect(m_SkyBoxSizeSlider, SIGNAL(valueChanged(int)), SLOT(SetSkyBoxSize(int)));

	// Field of View
	QLabel* fovlabel = new QLabel(tr("Field of View Angle"));

	int fovAngle = (int)round(g_Au.FieldOfViewY() * RAD2DEG);
	m_FoVLabel = new QLabel(tr("%1%2").arg(fovAngle).arg(g_Au.DegreeSymbol()));

	m_FoVSlider = new QSlider(Qt::Horizontal, this);
	m_FoVSlider->setRange(40, 90);
	m_FoVSlider->setSingleStep(1);
	m_FoVSlider->setPageStep(1);
	m_FoVSlider->setValue(fovAngle);
	m_FoVSlider->setToolTip(tr("<html><b>Field of View Angle</b><br>"
				"Adjusts the vertical field of view angle of the eye camera. "
				"Horizontal angle is determined by view aspect ratio. "
				"</html>"));
	connect(m_FoVSlider, SIGNAL(valueChanged(int)), SLOT(FieldOfViewChanged(int)));

	// Clouds
	QLabel* cloudsLabel = new QLabel(tr("Atmospheric Clouds"));

	if(g_Au.DrawClouds() == 0)
		m_Clouds = new QLabel(tr("None"));
	else if(g_Au.DrawClouds() == 1)
		m_Clouds = new QLabel(tr("One Layer"));
	else if(g_Au.DrawClouds() == 2)
		m_Clouds = new QLabel(tr("Two Layers"));
	else
		m_Clouds = new QLabel(tr("Many Layers"));

	cloudsSlider = new QSlider(Qt::Horizontal, this);
	cloudsSlider->setRange(0, 3);
	cloudsSlider->setSingleStep(1);
	cloudsSlider->setPageStep(1);
	cloudsSlider->setValue(g_Au.DrawClouds());
	cloudsSlider->setToolTip(tr("<html><b>Atmospheric Clouds</b><br>"
				"Adjusts the quality of the clouds that appear in the atmospheres of worlds.<br>"
				"Gas giants are not affected by this setting."
				"</html>"));
	connect(cloudsSlider, SIGNAL(valueChanged(int)), SLOT(SetClouds(int)));

	QLabel* cloudModeLabel = new QLabel(tr("Clouds / Weather"));
	m_CloudMode = new QComboBox(this);
	m_CloudMode->addItem(tr("Old"));
	m_CloudMode->addItem(tr("New (Volumetric)"));
	int cloudModeChoice = g_Au.Settings().readNumEntry("/Settings/CloudMode", 1);
	if(cloudModeChoice < 0 || cloudModeChoice > 1)
		cloudModeChoice = 1;
	m_CloudMode->setCurrentIndex(cloudModeChoice);
	m_CloudMode->setToolTip(tr("<html><b>Clouds / Weather</b><br>"
				"New draws volumetric clouds and storms and needs a capable graphics card. "
				"Ringworlds, gas giants and the designer keep the old clouds."
				"</html>"));
	connect(m_CloudMode, SIGNAL(currentIndexChanged(int)), SLOT(SetCloudMode(int)));

	m_CloudVolumeScaleLabel = new QLabel(tr("Volume Scale"));
	m_CloudVolumeScale = new QComboBox(this);
	m_CloudVolumeScale->addItem(tr("100%"));
	m_CloudVolumeScale->addItem(tr("50%"));
	m_CloudVolumeScale->addItem(tr("25%"));
	m_CloudVolumeScale->setCurrentIndex(g_Au.CloudVolumeScale() == 100 ? 0 : g_Au.CloudVolumeScale() == 50 ? 1 : 2);
	m_CloudVolumeScale->setToolTip(tr("<html><b>Volume Scale</b><br>"
				"Resolution of the volumetric clouds relative to the screen. Lower is faster and softer."
				"</html>"));
	connect(m_CloudVolumeScale, SIGNAL(currentIndexChanged(int)), SLOT(SetCloudVolumeScale(int)));
	m_CloudVolumeScaleLabel->setEnabled(cloudModeChoice == 1);
	m_CloudVolumeScale->setEnabled(cloudModeChoice == 1);

	QLabel* waterModeLabel = new QLabel(tr("Water"));
	QComboBox* waterMode = new QComboBox(this);
	waterMode->addItem(tr("Old"));
	waterMode->addItem(tr("Low"));
	waterMode->addItem(tr("High"));
	waterMode->setCurrentIndex(MAX(MIN(2, g_Au.Settings().readNumEntry("/Settings/WaterMode", 1)), 0));
	waterMode->setToolTip(tr("<html><b>Water</b><br>"
				"Low adds depth color, shore foam, refraction, sky and cloud reflections and better waves. "
				"High also adds screen space reflections."
				"</html>"));
	connect(waterMode, SIGNAL(currentIndexChanged(int)), SLOT(SetWaterMode(int)));

	QLabel* giantModeLabel = new QLabel(tr("Gas Giants"));
	QComboBox* giantMode = new QComboBox(this);
	giantMode->addItem(tr("Old"));
	giantMode->addItem(tr("New"));
	giantMode->setCurrentIndex(MAX(MIN(1, g_Au.Settings().readNumEntry("/Settings/GiantMode", 1)), 0));
	giantMode->setToolTip(tr("<html><b>Gas Giants</b><br>"
				"New adds moving cloud bands, storms, an atmosphere rim and ring shadows."
				"</html>"));
	connect(giantMode, SIGNAL(currentIndexChanged(int)), SLOT(SetGiantMode(int)));

	QLabel* atmModeLabel = new QLabel(tr("Atmosphere"));
	QComboBox* atmMode = new QComboBox(this);
	atmMode->addItem(tr("Old"));
	atmMode->addItem(tr("New"));
	atmMode->setCurrentIndex(MAX(MIN(1, g_Au.Settings().readNumEntry("/Settings/AtmosphereMode", 1)), 0));
	atmMode->setToolTip(tr("<html><b>Atmosphere</b><br>"
				"New adds haze, colored sunsets and a glow around planets."
				"</html>"));
	connect(atmMode, SIGNAL(currentIndexChanged(int)), SLOT(SetAtmMode(int)));

	QLabel* beltModeLabel = new QLabel(tr("Asteroid Belts"));
	QComboBox* beltMode = new QComboBox(this);
	beltMode->addItem(tr("Old"));
	beltMode->addItem(tr("New"));
	beltMode->setCurrentIndex(MAX(MIN(1, g_Au.Settings().readNumEntry("/Settings/BeltMode", 1)), 0));
	beltMode->setToolTip(tr("<html><b>Asteroid Belts</b><br>"
				"New fills asteroid belts with rocks around you."
				"</html>"));
	connect(beltMode, SIGNAL(currentIndexChanged(int)), SLOT(SetBeltMode(int)));

	QLabel* nebulaModeLabel = new QLabel(tr("Nebulae"));
	QComboBox* nebulaMode = new QComboBox(this);
	nebulaMode->addItem(tr("Old"));
	nebulaMode->addItem(tr("New (Volumetric)"));
	int nebulaModeNow = MAX(MIN(1, g_Au.Settings().readNumEntry("/Settings/NebulaMode", 1)), 0);
	nebulaMode->setCurrentIndex(nebulaModeNow);
	nebulaMode->setToolTip(tr("<html><b>Nebulae</b><br>"
				"New draws nebulae as volumes of gas in the sky and around you. "
				"It needs a capable graphics card."
				"</html>"));
	connect(nebulaMode, SIGNAL(currentIndexChanged(int)), SLOT(SetNebulaMode(int)));

	m_NebulaQualityLabel = new QLabel(tr("Nebula Quality"));
	m_NebulaQuality = new QComboBox(this);
	m_NebulaQuality->addItem(tr("Low"));
	m_NebulaQuality->addItem(tr("Medium"));
	m_NebulaQuality->addItem(tr("High"));
	m_NebulaQuality->setCurrentIndex(MAX(MIN(2, g_Au.Settings().readNumEntry("/Settings/NebulaQuality", 1)), 0));
	m_NebulaQuality->setToolTip(tr("<html><b>Nebula Quality</b><br>"
				"Detail of the volumetric nebulae. Lower is faster and softer."
				"</html>"));
	connect(m_NebulaQuality, SIGNAL(currentIndexChanged(int)), SLOT(SetNebulaQuality(int)));
	m_NebulaQualityLabel->setEnabled(nebulaModeNow == 1);
	m_NebulaQuality->setEnabled(nebulaModeNow == 1);

	QLabel* wormholeModeLabel = new QLabel(tr("Wormholes"));
	QComboBox* wormholeMode = new QComboBox(this);
	wormholeMode->addItem(tr("Old"));
	wormholeMode->addItem(tr("New"));
	int wormholeModeNow = MAX(MIN(1, g_Au.Settings().readNumEntry("/Settings/WormholeMode", 1)), 0);
	wormholeMode->setCurrentIndex(wormholeModeNow);
	connect(wormholeMode, SIGNAL(currentIndexChanged(int)), SLOT(SetWormholeMode(int)));

	m_WormholeQualityLabel = new QLabel(tr("Wormhole Volume Quality"));
	m_WormholeQuality = new QComboBox(this);
	m_WormholeQuality->addItem(tr("Low"));
	m_WormholeQuality->addItem(tr("Medium"));
	m_WormholeQuality->addItem(tr("High"));
	m_WormholeQuality->setCurrentIndex(MAX(MIN(2, g_Au.Settings().readNumEntry("/Settings/WormholeQuality", 1)), 0));
	connect(m_WormholeQuality, SIGNAL(currentIndexChanged(int)), SLOT(SetWormholeQuality(int)));
	m_WormholeQualityLabel->setEnabled(wormholeModeNow == 1);
	m_WormholeQuality->setEnabled(wormholeModeNow == 1);

	QLabel* frameRateLabel = new QLabel(tr("Frame Rate"));
	QComboBox* frameRate = new QComboBox(this);
	frameRate->addItem(tr("Monitor Refresh"), -2);
	frameRate->addItem(tr("Vertical Sync (after restart)"), -1);
	const int frameRates[] = { 30, 60, 75, 90, 120, 144, 165, 240 };
	for(size_t i = 0; i < sizeof(frameRates) / sizeof(frameRates[0]); i++)
		frameRate->addItem(tr("%1 fps").arg(frameRates[i]), frameRates[i]);
	frameRate->addItem(tr("Uncapped"), 0);
	int frameRateAt = frameRate->findData(g_Au.Settings().readNumEntry("/Settings/FrameRateCap", -2));
	frameRate->setCurrentIndex(frameRateAt >= 0 ? frameRateAt : 0);
	frameRate->setToolTip(tr("<html><b>Frame Rate</b><br>"
				"Caps the frame rate at the monitor's refresh rate, at a fixed rate, or not at all. "
				"Vertical Sync stops tearing and needs a restart."
				"</html>"));
	connect(frameRate, SIGNAL(currentIndexChanged(int)), SLOT(SetFrameRateCap(int)));

	// Framed picture size.
	QLabel* framedPictureSizeLabel = new QLabel("Framed Picture Size");
	//framedPictureSizeLabel->setAlignment(Qt::AlignRight|Qt::AlignVCenter);

	m_FramedPictureSize = new QLabel(QString("%1 pixels").arg(g_Au.FramedPictureSize()));

	framedPictureSizeSlider = new QSlider(Qt::Horizontal, this);
	framedPictureSizeSlider->setRange(64, 2048);
	framedPictureSizeSlider->setSingleStep(1);
	framedPictureSizeSlider->setPageStep(64);
	framedPictureSizeSlider->setValue(g_Au.FramedPictureSize());
	framedPictureSizeSlider->setToolTip(tr("<html><b>Framed Picture Size</b><br>"
				"Restricts the largest size of texture image created for each picture frame.<br>"
				"<b>The program must be restarted for this change to take effect.</b></html>"));
	connect(framedPictureSizeSlider, SIGNAL(valueChanged(int)), SLOT(FramedPictureSizeChanged(int)));

	// Ground texture size.
	QLabel* groundTextureSizeLabel = new QLabel("Ground Texture Size");
	//groundTextureSizeLabel->setAlignment(Qt::AlignRight|Qt::AlignVCenter);

	m_GroundTextureSize = new QLabel(QString("%1 pixels").arg(g_Au.GroundTextureSize()));

	groundTextureSizeSlider = new QSlider(Qt::Horizontal, this);
	groundTextureSizeSlider->setRange(64, 256);
	groundTextureSizeSlider->setSingleStep(1);
	groundTextureSizeSlider->setPageStep(16);
	groundTextureSizeSlider->setValue(g_Au.GroundTextureSize());
	groundTextureSizeSlider->setToolTip(tr("<html><b>Ground Texture Size</b><br>"
				"Adjusts the size of texture image created for each soil type. "
				"At the high end, tiny individual pebbles can be seen. "
				"At the low end, the ground appears as diffuse blobs of color. "
				"<b>The program must be restarted for this change to take effect.</b></html>"));
	connect(groundTextureSizeSlider, SIGNAL(valueChanged(int)), SLOT(GroundTextureSizeChanged(int)));

	// Plant texture size.
	QLabel* plantTextureSizeLabel = new QLabel("Plant Texture Size");
	//plantTextureSizeLabel->setAlignment(Qt::AlignRight|Qt::AlignVCenter);

	m_PlantTextureSize = new QLabel(QString("%1 pixels").arg(g_Au.PlantTextureSize()));

	plantTextureSizeSlider = new QSlider(Qt::Horizontal, this);
	plantTextureSizeSlider->setRange(64, 512);
	plantTextureSizeSlider->setSingleStep(1);
	plantTextureSizeSlider->setPageStep(16);
	plantTextureSizeSlider->setValue(g_Au.PlantTextureSize());
	plantTextureSizeSlider->setToolTip(tr("<html><b>Plant Texture Size</b><br>"
				"Adjusts the size of texture image created for each plant specie. "
				"At the high end, tiny individual flowers can be seen. "
				"At the low end, most flowers appear as diffuse blobs of color. "
				"<b>The program must be restarted for this change to take effect.</b></html>"));
	connect(plantTextureSizeSlider, SIGNAL(valueChanged(int)), SLOT(PlantTextureSizeChanged(int)));

	QLabel* mapQualLabel = new QLabel(tr("World Map Quality"));

	if(g_Au.DivTexels() == 1)
		m_WorldMapQuality = new QLabel(tr("Low"));
	else if(g_Au.DivTexels() == 2)
		m_WorldMapQuality = new QLabel(tr("Medium"));
	else
		m_WorldMapQuality = new QLabel(tr("High"));

	mapQualSlider = new QSlider(Qt::Horizontal, this);
	mapQualSlider->setRange(1, 3);
	mapQualSlider->setSingleStep(1);
	mapQualSlider->setPageStep(1);
	mapQualSlider->setValue(g_Au.DivTexels());
	mapQualSlider->setToolTip(tr("<html><b>World Map Quality</b><br>"
				"Adjusts the quality of the world map created for planets, moons and ringworlds. "
				"World maps appear on the Locator window and on transporter stations. "
				"Gas giants are not affected by this setting.<br>"
				"This setting also affects the texture resolution on distant worlds.<br>"
				"<b>The program must be restarted for this change to take effect.</b></html>"));
	connect(mapQualSlider, SIGNAL(valueChanged(int)), SLOT(SetDivTexels(int)));

	QLabel* detailedTerrainRangeLabel = new QLabel(tr("Detailed Terrain Range"));

	m_DetailedTerrainRange = new QLabel(QString("%1m").arg(g_Au.DetailedTerrainRange()));

	detailedTerrainRangeSlider = new QSlider(Qt::Horizontal, this);
	detailedTerrainRangeSlider->setRange(200, 2000);	// meters
	detailedTerrainRangeSlider->setSingleStep(1);
	detailedTerrainRangeSlider->setPageStep(100);
	detailedTerrainRangeSlider->setValue(g_Au.DetailedTerrainRange());
	detailedTerrainRangeSlider->setToolTip(tr("<html><b>Detailed Terrain Range</b><br>"
				"Adjusts the distance to which detailed terrain is tessellated. "
				"Within this range the terrain conforms closely to the surface of the world at the expense of CPU time to "
				"generate the surface model. "
				"Outside this range the terrain is less tessellated, conforming only roughly to the surface of the world. "
				"This does not restrict the range at which plants and buildings appear."
				"</html>"));
	connect(detailedTerrainRangeSlider, SIGNAL(valueChanged(int)), SLOT(SetDetailedTerrainRange(int)));

	QLabel* rockViewRangeLabel = new QLabel(tr("Rock View Range"));

	m_RockViewRange = new QLabel(QString("%1m").arg(g_Au.RockViewRange()));

	rockViewRangeSlider = new QSlider(Qt::Horizontal, this);
	rockViewRangeSlider->setRange(10, 500);	// meters
	rockViewRangeSlider->setSingleStep(1);
	rockViewRangeSlider->setPageStep(10);
	rockViewRangeSlider->setValue(g_Au.RockViewRange());
	rockViewRangeSlider->setToolTip(tr("<html><b>Rock View Range</b><br>"
				"Adjusts the distance at which rocks are visible."
				"</html>"));
	connect(rockViewRangeSlider, SIGNAL(valueChanged(int)), SLOT(SetRockViewRange(int)));

	QLabel* grassLabel = new QLabel(tr("Grass Quantity"));

	m_GroundCoverQuantity = new QLabel(QString("%1%").arg(g_Au.GroundCoverQty()/10));

	grassSlider = new QSlider(Qt::Horizontal, this);
	grassSlider->setRange(0, 1000);
	grassSlider->setSingleStep(1);
	grassSlider->setPageStep(10);
	grassSlider->setValue(g_Au.GroundCoverQty());
	grassSlider->setToolTip(tr("<html><b>Grass Quantity</b><br>"
				"Adjusts the number of grass plants on the terrain.<br>"
				"%1 Large numbers of plants create a noticeable delay when a terrain model is added to the OpenGL scene. "
				"This includes terrain models restored from the model cache.<br>"
				"%1 Large number of plants create a delay when the terrain model changes during city construction "
				"and when terrain appears in the scene for the first time.<br>"
				"%1 <b>The maximum quantity setting for grass is extremely high.</b> "
				"Most computers will achieve a low frame rate with the grass quantity set to the maximum. "
				"This can exceed internal rendering limits on some video interfaces.<br>"
				"</html>").arg(g_Au.MiddleDotSymbol()));
	connect(grassSlider, SIGNAL(valueChanged(int)), SLOT(SetGroundCoverQty(int)));

	QLabel* grassViewRangeLabel = new QLabel(tr("Grass View Range"));

	m_GrassViewRange = new QLabel(QString("%1m").arg(g_Au.GrassViewRange()));

	grassViewRangeSlider = new QSlider(Qt::Horizontal, this);
	grassViewRangeSlider->setRange(10, 200);	// meters
	grassViewRangeSlider->setSingleStep(1);
	grassViewRangeSlider->setPageStep(10);
	grassViewRangeSlider->setValue(g_Au.GrassViewRange());
	grassViewRangeSlider->setToolTip(tr("<html><b>Grass View Range</b><br>"
				"Adjusts the distance at which grass is visible."
				"</html>"));
	connect(grassViewRangeSlider, SIGNAL(valueChanged(int)), SLOT(SetGrassViewRange(int)));

	QLabel* shrubViewRangeLabel = new QLabel(tr("Shrub View Range"));

	m_ShrubViewRange = new QLabel(QString("%1m").arg(g_Au.ShrubViewRange()));

	shrubViewRangeSlider = new QSlider(Qt::Horizontal, this);
	shrubViewRangeSlider->setRange(50, 500);	// meters
	shrubViewRangeSlider->setSingleStep(1);
	shrubViewRangeSlider->setPageStep(10);
	shrubViewRangeSlider->setValue(g_Au.ShrubViewRange());
	shrubViewRangeSlider->setToolTip(tr("<html><b>Shrub View Range</b><br>"
				"Adjusts the distance at which shrubbery is visible."
				"</html>"));
	connect(shrubViewRangeSlider, SIGNAL(valueChanged(int)), SLOT(SetShrubViewRange(int)));

	QLabel* treeViewRangeLabel = new QLabel(tr("Tree View Range"));

	m_TreeViewRange = new QLabel(QString("%1m").arg(g_Au.TreeViewRange()));

	treeViewRangeSlider = new QSlider(Qt::Horizontal, this);
	treeViewRangeSlider->setRange(100, 1000);	// meters
	treeViewRangeSlider->setSingleStep(1);
	treeViewRangeSlider->setPageStep(10);
	treeViewRangeSlider->setValue(g_Au.TreeViewRange());
	treeViewRangeSlider->setToolTip(tr("<html><b>Tree View Range</b><br>"
				"Adjusts the distance at which trees are visible."
				"</html>"));
	connect(treeViewRangeSlider, SIGNAL(valueChanged(int)), SLOT(SetTreeViewRange(int)));

	QLabel* buildingViewRangeLabel = new QLabel(tr("Building View Range"));

	m_BuildingViewRange = new QLabel(QString("%1m").arg(g_Au.BuildingViewRange()));

	buildingViewRangeSlider = new QSlider(Qt::Horizontal, this);
	buildingViewRangeSlider->setRange(200, 20000);	// meters
	buildingViewRangeSlider->setSingleStep(1);
	buildingViewRangeSlider->setPageStep(100);
	buildingViewRangeSlider->setValue(g_Au.BuildingViewRange());
	buildingViewRangeSlider->setToolTip(tr("<html><b>Building View Range</b><br>"
				"Adjusts the distance at which buildings are visible."
				"</html>"));
	connect(buildingViewRangeSlider, SIGNAL(valueChanged(int)), SLOT(SetBuildingViewRange(int)));


	QLabel* plantBranchMaxSegsLabel = new QLabel("Texture Branch Segment Limit");
	QSpinBox* plantBranchMaxSegsSpin = new QSpinBox;
	plantBranchMaxSegsSpin->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
	plantBranchMaxSegsSpin->setMinimum(1);
	plantBranchMaxSegsSpin->setMaximum(20);
	plantBranchMaxSegsSpin->setValue(g_Au.PlantBranchMaxSegs());
	connect(plantBranchMaxSegsSpin, SIGNAL(valueChanged(int)), SLOT(PlantBranchMaxSegsChanged(int)));

	QLabel* treeTrunkMinDiaLabel = new QLabel("Solid Branch Smallest Diameter");
	QLineEdit* treeTrunkMinDiaEdit = new QLineEdit;
	treeTrunkMinDiaEdit->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
	treeTrunkMinDiaEdit->setText(QVariant(g_Au.TreeTrunkMinDia()).toString());
	connect(treeTrunkMinDiaEdit, SIGNAL(textChanged(const QString&)), SLOT(TreeTrunkMinDiaChanged(const QString&)));

	QLabel* treeTrunkFacesLabel = new QLabel("Solid Branch Faces");
	QSpinBox* treeTrunkFacesSpin = new QSpinBox;
	treeTrunkFacesSpin->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
	treeTrunkFacesSpin->setMinimum(3);
	treeTrunkFacesSpin->setMaximum(32);
	treeTrunkFacesSpin->setValue(g_Au.TreeTrunkFaces());
	connect(treeTrunkFacesSpin, SIGNAL(valueChanged(int)), SLOT(TreeTrunkFacesChanged(int)));

	QLabel* treeTrunkMaxSegsLabel = new QLabel("Solid Branch Segment Limit");
	QSpinBox* treeTrunkMaxSegsSpin = new QSpinBox;
	treeTrunkMaxSegsSpin->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
	treeTrunkMaxSegsSpin->setMinimum(1);
	treeTrunkMaxSegsSpin->setMaximum(20);
	treeTrunkMaxSegsSpin->setValue(g_Au.TreeTrunkMaxSegs());
	connect(treeTrunkMaxSegsSpin, SIGNAL(valueChanged(int)), SLOT(TreeTrunkMaxSegsChanged(int)));

	QCheckBox* newFlora = new QCheckBox(tr("New Trees"));
	newFlora->setChecked(g_Au.Settings().readBoolEntry(AuGlobal::NewFloraKey(), false));
	newFlora->setToolTip(tr("<html><p><b>New Trees</b><br>"
				"</html>"));
	connect(newFlora, SIGNAL(stateChanged(int)), SLOT(SetNewFlora(int)));

	QCheckBox* terrainBlending = new QCheckBox(tr("Terrain Texture Blending"));
	terrainBlending->setChecked(g_Au.Settings().readBoolEntry(AuGlobal::TerrainBlendingKey(), true));
	terrainBlending->setToolTip(tr("<html><p><b>Terrain Texture Blending</b><br>"
				"Ground textures blend softly between altitude bands and slopes and do not repeat in a visible grid.</p>"
				"</html>"));
	connect(terrainBlending, SIGNAL(stateChanged(int)), SLOT(SetTerrainBlending(int)));

	QCheckBox* classicGroundTextures = new QCheckBox(tr("Use Classic Ground Textures"));
	classicGroundTextures->setChecked(g_Au.Settings().readBoolEntry(AuGlobal::ClassicGroundTexturesKey(), false));
	classicGroundTextures->setToolTip(tr("<html><p><b>Use Classic Ground Textures</b><br>"
				"Worlds use only the original ground textures, in their own colors. "
				"A world seen from space changes the next time it is loaded.</p></html>"));
	connect(classicGroundTextures, SIGNAL(stateChanged(int)), SLOT(SetClassicGroundTextures(int)));

	QCheckBox* mipmapGroundTextures = new QCheckBox(tr("Mipmap Ground Textures"));
	mipmapGroundTextures->setChecked(g_Au.MipmapGroundTextures());
	mipmapGroundTextures->setToolTip(tr("<html><p><b>Mipmap Ground Textures</b><br>"
				"Distant ground uses smaller, smoothed copies of its textures, which reduces shimmer.</p></html>"));
	connect(mipmapGroundTextures, SIGNAL(stateChanged(int)), SLOT(SetMipmapGroundTextures(int)));

	QCheckBox* perPixelLighting = new QCheckBox(tr("Per-Pixel Lighting"));
	perPixelLighting->setChecked(g_Au.PerPixelLighting());
	perPixelLighting->setToolTip(tr("<html><p><b>Per-Pixel Lighting</b><br>"
				"Lights every pixel of a surface instead of only its corners, so lamps light walls and decks properly. "
				"It needs a stronger graphics card, more so with more <i>Light Sources</i>.</p>"
				"</html>"));
	connect(perPixelLighting, SIGNAL(stateChanged(int)), SLOT(SetPerPixelLighting(int)));

	QCheckBox* shadows = new QCheckBox(tr("Shadows"));
	shadows->setChecked(g_Au.Shadows());
	shadows->setToolTip(tr("<html><p><b>Shadows</b><br>"
				"Planets and moons cast shadows on spacecraft, stations and the ground. Needs <i>Per-Pixel Lighting</i>.</p>"
				"</html>"));
	shadows->setEnabled(perPixelLighting->isChecked());
	connect(perPixelLighting, SIGNAL(toggled(bool)), shadows, SLOT(setEnabled(bool)));
	connect(shadows, SIGNAL(stateChanged(int)), SLOT(SetShadows(int)));
	m_PerPixelCheck = perPixelLighting;
	m_ShadowsCheck = shadows;

	m_ShadowMapsCheck = new QCheckBox(tr("Object Shadows"));
	m_ShadowMapsCheck->setChecked(g_Au.ShadowMaps());
	m_ShadowMapsCheck->setToolTip(tr("<html><p><b>Object Shadows</b><br>"
				"Things cast shadows in sunlight on the ground and on one another. This is the costly part of <i>Shadows</i>.</p>"
				"</html>"));
	connect(m_ShadowMapsCheck, SIGNAL(stateChanged(int)), SLOT(SetShadowMaps(int)));

	QComboBox* cbshadowsize = new QComboBox(this);
	const int shadowSizes[] = { 512, 1024, 2048, 4096, 8192 };
	for(size_t i = 0; i < sizeof(shadowSizes) / sizeof(shadowSizes[0]); i++)
		cbshadowsize->addItem(tr("Shadow Map %1").arg(shadowSizes[i]), shadowSizes[i]);
	{
		int sizeIndex = cbshadowsize->findData(g_Au.ShadowMapSize());
		cbshadowsize->setCurrentIndex(sizeIndex < 0 ? 2 : sizeIndex);
	}
	cbshadowsize->setToolTip(tr("<html><p><b>Shadow Map Size</b><br>"
				"Larger gives sharper shadows and uses more graphics memory, from 12 MB at 1024 to 768 MB at 8192.</p>"
				"</html>"));
	connect(cbshadowsize, SIGNAL(currentIndexChanged(int)), SLOT(SetShadowMapSize(int)));

	QComboBox* cbterraindetail = new QComboBox(this);
	cbterraindetail->addItem(tr("Full Terrain Detail"), 0);
	cbterraindetail->addItem(tr("Balanced Terrain Detail"), 1);
	cbterraindetail->addItem(tr("Performance Terrain Detail"), 2);
	cbterraindetail->setCurrentIndex(MAX(MIN(2, g_Au.Settings().readNumEntry("/Settings/TerrainDetail", 1)), 0));
	cbterraindetail->setToolTip(tr("<html><p><b>Terrain Detail</b><br>"
				"Balanced and Performance draw distant ground with fewer triangles. Full draws all of it at full detail.</p>"
				"</html>"));
	connect(cbterraindetail, SIGNAL(currentIndexChanged(int)), SLOT(SetTerrainDetail(int)));

	QComboBox* cbocclusion = new QComboBox(this);
	cbocclusion->addItem(tr("Draw Hidden Buildings"), 0);
	cbocclusion->addItem(tr("Skip Hidden Buildings"), 1);
	cbocclusion->setCurrentIndex(MAX(MIN(1, g_Au.Settings().readNumEntry("/Settings/OcclusionCulling", 1)), 0));
	cbocclusion->setToolTip(tr("<html><p><b>Occlusion Culling</b><br>"
				"Skip Hidden Buildings skips distant buildings hidden behind hills or other buildings.</p>"
				"</html>"));
	connect(cbocclusion, SIGNAL(currentIndexChanged(int)), SLOT(SetOcclusionCulling(int)));

	QComboBox* cbshadowterrain = new QComboBox(this);
	cbshadowterrain->addItem(tr("Full Terrain Shadows"), 0);
	cbshadowterrain->addItem(tr("Simplified Distant Terrain Shadows"), 1);
	cbshadowterrain->setCurrentIndex(MAX(MIN(1, g_Au.Settings().readNumEntry("/Settings/ShadowTerrainLod", 1)), 0));
	cbshadowterrain->setToolTip(tr("<html><p><b>Terrain Shadows</b><br>"
				"Simplified casts distant terrain shadows from a coarser ground shape, which is much faster.</p>"
				"</html>"));
	connect(cbshadowterrain, SIGNAL(currentIndexChanged(int)), SLOT(SetShadowTerrainLod(int)));

	QComboBox* cbshadowcache = new QComboBox(this);
	cbshadowcache->addItem(tr("Shadows Every Frame"), 0);
	cbshadowcache->addItem(tr("Reuse Distant Shadows"), 1);
	cbshadowcache->setCurrentIndex(MAX(MIN(1, g_Au.Settings().readNumEntry("/Settings/ShadowCache", 1)), 0));
	cbshadowcache->setToolTip(tr("<html><p><b>Shadow Updates</b><br>"
				"Reuse Distant Shadows redraws distant shadows only when the sun or you move, which is much faster.</p>"
				"</html>"));
	connect(cbshadowcache, SIGNAL(currentIndexChanged(int)), SLOT(SetShadowCache(int)));

	QComboBox* cbshadowsoft = new QComboBox(this);
	cbshadowsoft->addItem(tr("Hard Edges"), 0);
	cbshadowsoft->addItem(tr("Soft Edges"), 1);
	cbshadowsoft->addItem(tr("Softer Edges"), 2);
	cbshadowsoft->setCurrentIndex(MAX(MIN(2, g_Au.ShadowMapSoftness()), 0));
	cbshadowsoft->setToolTip(tr("<html><p><b>Shadow Softness</b><br>"
				"How much shadow edges are smoothed. Softer edges cost more.</p>"
				"</html>"));
	connect(cbshadowsoft, SIGNAL(currentIndexChanged(int)), SLOT(SetShadowMapSoftness(int)));

	QCheckBox* shadowsDebug = new QCheckBox(tr("Show Shadows in Color"));
	shadowsDebug->setChecked(g_Au.ShadowsDebug());
	shadowsDebug->setToolTip(tr("<html><p><b>Show Shadows in Color</b><br>"
				"A debugging aid. Shadows of planets and moons are tinted magenta, shadows of objects cyan.</p>"
				"</html>"));
	connect(shadowsDebug, SIGNAL(stateChanged(int)), SLOT(SetShadowsDebug(int)));

	QCheckBox* renderCounters = new QCheckBox(tr("Log Draw Counts"));
	renderCounters->setChecked(g_Au.RenderCounters());
	renderCounters->setToolTip(tr("<html><p><b>Log Draw Counts</b><br>"
				"A debugging aid. Writes frame rate, draw calls and triangles to <i>soh.txt</i> in %1 once a second.</p>"
				"</html>").arg(g_Au.CacheApp()));
	connect(renderCounters, SIGNAL(stateChanged(int)), SLOT(SetRenderCounters(int)));

	QLabel* shadowCasterTitle = 0;
	QCheckBox* secondSun = 0;
	{
		const int families[] = { SSF_Structures, SSF_Terrain, SSF_Creatures, SSF_Plants };
		const QString names[] = { tr("Ships and Buildings"), tr("Terrain"), tr("Characters"), tr("Plants") };
		const QString what[] = { tr("spacecraft, vehicles and buildings"), tr("hills and the ground itself"),
				tr("people and animals, including yourself, held items and loose objects"),
				tr("trees, shrubs and rocks, and grass if its own distance below is set,") };
		shadowCasterTitle = new QLabel(tr("Shadows from:"));
		m_ShadowMapWidgets << shadowCasterTitle;
		for(int f=0; f<4; f++)
		{
			QCheckBox* check = new QCheckBox(names[f]);
			check->setProperty("family", families[f]);
			check->setChecked((g_Au.ShadowCasters() >> families[f]) & 1);
			check->setToolTip(tr("<html><p><b>Shadows from %1</b><br>"
						"When checked, %2 cast shadows. Uncheck it if the frame rate drops with <i>Object Shadows</i> on.</p>"
						"</html>").arg(names[f]).arg(what[f]));
			connect(check, SIGNAL(stateChanged(int)), SLOT(SetShadowCasters()));
			m_ShadowCasterChecks << check;
			m_ShadowMapWidgets << check;
		}

		secondSun = new QCheckBox(tr("Second Sun"));
		secondSun->setChecked(g_Au.ShadowSecondSun());
		secondSun->setToolTip(tr("<html><p><b>Shadows from a Second Sun</b><br>"
					"Things also cast a shadow from the second brightest sun. "
					"It doubles the cost of <i>Object Shadows</i> while two suns are up.</p>"
					"</html>"));
		connect(secondSun, SIGNAL(stateChanged(int)), SLOT(SetShadowSecondSun(int)));
		m_ShadowMapWidgets << secondSun;
	}


	QLabel* shadowDistanceTitle = new QLabel(tr("Shadow Distance"));
	m_ShadowDistanceLabel = new QLabel(QString("%1m").arg(g_Au.ShadowMapRadius()));
	QSlider* shadowDistanceSlider = new QSlider(Qt::Horizontal, this);
	shadowDistanceSlider->setRange(5, 200);
	shadowDistanceSlider->setSingleStep(1);
	shadowDistanceSlider->setPageStep(5);
	shadowDistanceSlider->setValue(MAX(MIN(200, g_Au.ShadowMapRadius()/10), 5));
	shadowDistanceSlider->setToolTip(tr("<html><b>Shadow Distance</b><br>"
				"How far from you objects cast shadows. A longer distance makes every shadow coarser."
				"</html>"));
	connect(shadowDistanceSlider, SIGNAL(valueChanged(int)), SLOT(SetShadowDistance(int)));

	QLabel* shadowCreatureTitle = new QLabel(tr("Character Shadow Distance"));
	m_ShadowCreatureDistanceLabel = new QLabel(QString("%1m").arg(g_Au.ShadowCreatureDistance()));
	QSlider* shadowCreatureSlider = new QSlider(Qt::Horizontal, this);
	shadowCreatureSlider->setRange(10, 500);
	shadowCreatureSlider->setSingleStep(1);
	shadowCreatureSlider->setPageStep(10);
	shadowCreatureSlider->setValue(g_Au.ShadowCreatureDistance());
	shadowCreatureSlider->setToolTip(tr("<html><b>Character Shadow Distance</b><br>"
				"How far from you people and animals cast shadows. A shorter distance helps the frame rate in a crowd."
				"</html>"));
	connect(shadowCreatureSlider, SIGNAL(valueChanged(int)), SLOT(SetShadowCreatureDistance(int)));
	m_ShadowMapWidgets << shadowCreatureTitle << shadowCreatureSlider << m_ShadowCreatureDistanceLabel;

	QLabel* shadowPlantTitle = new QLabel(tr("Plant Shadow Distance"));
	m_ShadowPlantDistanceLabel = new QLabel(QString("%1m").arg(g_Au.ShadowPlantDistance()));
	QSlider* shadowPlantSlider = new QSlider(Qt::Horizontal, this);
	shadowPlantSlider->setRange(10, 1000);
	shadowPlantSlider->setSingleStep(1);
	shadowPlantSlider->setPageStep(10);
	shadowPlantSlider->setValue(g_Au.ShadowPlantDistance());
	shadowPlantSlider->setToolTip(tr("<html><b>Plant Shadow Distance</b><br>"
				"</html>"));
	connect(shadowPlantSlider, SIGNAL(valueChanged(int)), SLOT(SetShadowPlantDistance(int)));
	m_ShadowMapWidgets << shadowPlantTitle << shadowPlantSlider << m_ShadowPlantDistanceLabel;

	QLabel* shadowGrassTitle = new QLabel(tr("Grass Shadow Distance"));
	m_ShadowGrassDistanceLabel = new QLabel(g_Au.ShadowGrassDistance()
			? QString("%1m").arg(g_Au.ShadowGrassDistance()) : tr("Off"));
	QSlider* shadowGrassSlider = new QSlider(Qt::Horizontal, this);
	shadowGrassSlider->setRange(0, 100);
	shadowGrassSlider->setSingleStep(1);
	shadowGrassSlider->setPageStep(5);
	shadowGrassSlider->setValue(g_Au.ShadowGrassDistance());
	shadowGrassSlider->setToolTip(tr("<html><b>Grass Shadow Distance</b><br>"
				"</html>"));
	connect(shadowGrassSlider, SIGNAL(valueChanged(int)), SLOT(SetShadowGrassDistance(int)));
	m_ShadowMapWidgets << shadowGrassTitle << shadowGrassSlider << m_ShadowGrassDistanceLabel;

	QLabel* shadowLightsTitle = new QLabel(tr("Lamp Shadows"));
	m_ShadowLightsLabel = new QLabel(g_Au.ShadowLights() ? QString::number(g_Au.ShadowLights()) : tr("Off"));
	QSlider* shadowLightsSlider = new QSlider(Qt::Horizontal, this);
	shadowLightsSlider->setRange(0, 4);
	shadowLightsSlider->setSingleStep(1);
	shadowLightsSlider->setPageStep(1);
	shadowLightsSlider->setValue(g_Au.ShadowLights());
	shadowLightsSlider->setToolTip(tr("<html><p><b>Lamp Shadows</b><br>"
				"How many of the lamps nearest you cast shadows, your own first. "
				"Lamps that shine all round, like torches, cost the most.</p>"
				"</html>"));
	connect(shadowLightsSlider, SIGNAL(valueChanged(int)), SLOT(SetShadowLights(int)));
	m_ShadowMapWidgets << shadowLightsTitle << shadowLightsSlider << m_ShadowLightsLabel;

	QLabel* shadowBiasTitle = new QLabel(tr("Shadow Bias"));
	m_ShadowBiasLabel = new QLabel(QString::number(g_Au.ShadowMapBias(), 'f', 2));
	QSlider* shadowBiasSlider = new QSlider(Qt::Horizontal, this);
	shadowBiasSlider->setRange(0, 200);
	shadowBiasSlider->setSingleStep(1);
	shadowBiasSlider->setPageStep(10);
	shadowBiasSlider->setValue(MAX(MIN(200, (int)(g_Au.ShadowMapBias()*20 + .5)), 0));
	shadowBiasSlider->setToolTip(tr("<html><b>Shadow Bias</b><br>"
				"Raise it if lit surfaces show dark stripes. Lower it if shadows start away from what casts them."
				"</html>"));
	connect(shadowBiasSlider, SIGNAL(valueChanged(int)), SLOT(SetShadowBias(int)));

	QLabel* skinGlossTitle = new QLabel(tr("Skin Gloss"));
	QLabel* clothGlossTitle = new QLabel(tr("Clothing Gloss"));
	QLabel* hairGlossTitle = new QLabel(tr("Hair Gloss"));
	m_SkinGlossLabel = new QLabel(QString("%1%").arg(qRound(g_Au.PerPixelSkinGloss()*100)));
	m_ClothGlossLabel = new QLabel(QString("%1%").arg(qRound(g_Au.PerPixelClothGloss()*100)));
	m_HairGlossLabel = new QLabel(QString("%1%").arg(qRound(g_Au.PerPixelHairGloss()*100)));
	QSlider* glossSliders[3];
	QLabel* glossLabels[3] = { m_SkinGlossLabel, m_ClothGlossLabel, m_HairGlossLabel };
	double glossValues[3] = { g_Au.PerPixelSkinGloss(), g_Au.PerPixelClothGloss(), g_Au.PerPixelHairGloss() };
	const char* glossSlots[3] = { SLOT(SetSkinGloss(int)), SLOT(SetClothGloss(int)), SLOT(SetHairGloss(int)) };
	QString glossWhat[3] = { tr("skin"), tr("clothing"), tr("hair") };
	for(int g=0; g<3; g++)
	{
		QSlider* slider = new QSlider(Qt::Horizontal, this);
		slider->setRange(0, 100);
		slider->setSingleStep(1);
		slider->setPageStep(10);
		slider->setValue(qRound(glossValues[g]*100));
		slider->setTracking(false);
		slider->setToolTip(tr("<html><b>Gloss with Per-Pixel Lighting</b><br>"
					"How strongly %1 shows the highlight of a sun or a lamp. Takes effect when the slider is let go."
					"</html>").arg(glossWhat[g]));
		QLabel* label = glossLabels[g];
		connect(slider, &QSlider::sliderMoved, this, [label](int value) { label->setText(QString("%1%").arg(value)); });
		connect(slider, SIGNAL(valueChanged(int)), glossSlots[g]);
		glossSliders[g] = slider;
	}

	m_GlossWidgets << skinGlossTitle << clothGlossTitle << hairGlossTitle << m_SkinGlossLabel << m_ClothGlossLabel
			<< m_HairGlossLabel << glossSliders[0] << glossSliders[1] << glossSliders[2];
	m_ShadowWidgets << m_ShadowMapsCheck << shadowsDebug;
	m_ShadowMapWidgets << cbshadowsize << cbshadowsoft << shadowDistanceTitle << shadowDistanceSlider
			<< m_ShadowDistanceLabel << shadowBiasTitle << shadowBiasSlider << m_ShadowBiasLabel;
	connect(perPixelLighting, SIGNAL(toggled(bool)), SLOT(UpdateShadowControls()));
	connect(shadows, SIGNAL(toggled(bool)), SLOT(UpdateShadowControls()));
	connect(m_ShadowMapsCheck, SIGNAL(toggled(bool)), SLOT(UpdateShadowControls()));
	UpdateShadowControls();

	cbocclusion->hide();
	shadowsDebug->setParent(this);
	shadowsDebug->hide();
	renderCounters->setParent(this);
	renderCounters->hide();

	QLabel* expBloomTitle = new QLabel(tr("Bloom"));
	int expBloomNow = MAX(MIN(100, g_Au.Settings().readNumEntry("/Settings/ExpBloom", 100)), 0);
	QLabel* expBloomLabel = new QLabel(QString("%1%").arg(expBloomNow));
	QSlider* expBloom = new QSlider(Qt::Horizontal, this);
	expBloom->setRange(0, 100);
	expBloom->setSingleStep(5);
	expBloom->setPageStep(10);
	expBloom->setValue(expBloomNow);
	expBloom->setTracking(false);
	expBloom->setToolTip(tr("<html><b>Bloom</b><br>"
				"How much very bright light, such as suns and sunlit clouds, glows into its surroundings. "
				"0% turns the glow off.</html>"));
	connect(expBloom, &QSlider::sliderMoved, this, [expBloomLabel](int value)
	{
		expBloomLabel->setText(QString("%1%").arg(value));
	});
	connect(expBloom, &QSlider::valueChanged, this, [expBloomLabel](int value)
	{
		expBloomLabel->setText(QString("%1%").arg(value));
		g_Au.Settings().writeEntry("/Settings/ExpBloom", value);
	});
	auto expCheck = [this](const QString& text, const QString& key, int def, const QString& tip)
	{
		QCheckBox* check = new QCheckBox(text, this);
		check->setChecked(g_Au.Settings().readNumEntry(key, def) != 0);
		check->setToolTip(tip);
		connect(check, &QCheckBox::toggled, this, [key](bool on)
		{
			g_Au.Settings().writeEntry(key, on ? 1 : 0);
		});
		return check;
	};
	auto expCombo = [this](const QString& key, int def, const QStringList& names, const QList<int>& values,
			const QString& tip)
	{
		QComboBox* combo = new QComboBox(this);
		for(int i=0; i<names.size() && i<values.size(); i++)
			combo->addItem(names[i], values[i]);
		int at = combo->findData(g_Au.Settings().readNumEntry(key, def));
		combo->setCurrentIndex(at >= 0 ? at : MAX(0, combo->findData(def)));
		combo->setToolTip(tip);
		connect(combo, static_cast<void(QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this,
				[combo, key](int index)
		{
			if(index >= 0)
				g_Au.Settings().writeEntry(key, combo->itemData(index).toInt());
		});
		return combo;
	};
	QStringList offNormalHigh;
	offNormalHigh << tr("Off") << tr("Normal") << tr("High");
	QCheckBox* expAutoExposure = expCheck(tr("Auto Exposure"), "/Settings/ExpAutoExposure", 1,
			tr("<html><b>Auto Exposure</b><br>When checked, the view adjusts its brightness the way an eye does: "
			"darker when looking at a sun, brighter in shadow and at night.</html>"));
	QCheckBox* expGrain = expCheck(tr("Film Grain"), "/Settings/ExpGrain", 1,
			tr("<html><b>Film Grain</b><br>When checked, a faint grain is added to the picture. "
			"It hides colour banding in dark skies.</html>"));
	QCheckBox* expFlare = expCheck(tr("Lens Flare"), "/Settings/ExpFlare", 0,
			tr("<html><b>Lens Flare</b><br>When checked, bright suns throw flare reflections across the view.</html>"));
	QLabel* expToneMapLabel = new QLabel(tr("Tone Mapping"));
	QComboBox* expToneMap = expCombo("/Settings/ExpToneMap", 0, QStringList() << tr("AgX") << tr("ACES"),
			QList<int>() << 0 << 1,
			tr("<html><b>Tone Mapping</b><br>How bright light is turned into screen colours. "
			"AgX keeps bright colours natural and soft. "
			"ACES gives stronger contrast and more saturated highlights.</html>"));
	QLabel* expSkyLabel = new QLabel(tr("Sky Detail"));
	QComboBox* expSky = expCombo("/Settings/ExpSkySize", 1024, QStringList() << tr("Normal") << tr("High"),
			QList<int>() << 1024 << 2048,
			tr("<html><b>Sky Detail</b><br>Detail of the star sky and galaxy, made when you enter a sector. "
			"High is sharper and takes longer to make.<br>Normal: 1024 pixels. High: 2048 pixels.</html>"));
	QLabel* expParticlesLabel = new QLabel(tr("Space Particles"));
	QComboBox* expParticles = expCombo("/Settings/ExpParticles", 2,
			QStringList() << tr("Off") << tr("Low") << tr("High"), QList<int>() << 0 << 1 << 2,
			tr("<html><b>Space Particles</b><br>"
			"Dust, sunlit motes and gas wisps that drift past while you fly in space.</html>"));
	QLabel* expSurfaceLabel = new QLabel(tr("Planet Surfaces"));
	QComboBox* expSurface = expCombo("/Settings/ExpSurface", 1, offNormalHigh, QList<int>() << 0 << 1 << 2,
			tr("<html><b>Planet Surfaces</b><br>Detailed surfaces for planets and moons seen from space. "
			"High uses more video memory.<br>Off: the game's own far textures.</html>"));
	QLabel* expShellLabel = new QLabel(tr("Clouds Seen from Orbit"));
	QComboBox* expShell = expCombo("/Settings/ExpCloudShell", 1, offNormalHigh, QList<int>() << 0 << 1 << 2,
			tr("<html><b>Clouds Seen from Orbit</b><br>Cloud cover drawn from the planet's real weather when you "
			"look down from space. High uses more video memory.</html>"));
	QLabel* expAtmLabel = new QLabel(tr("Atmospheres"));
	QComboBox* expAtm = expCombo("/Settings/ExpAtmosphere", 2,
			QStringList() << tr("Off") << tr("Half Resolution") << tr("Full Resolution"), QList<int>() << 0 << 2 << 1,
			tr("<html><b>Atmospheres</b><br>Light scattering in the air, from the ground and from space. "
			"Half Resolution is faster inside an atmosphere.</html>"));
	QCheckBox* expRingLight = expCheck(tr("Ringworld Sky Lighting"), "/Settings/ExpRingLight", 1,
			tr("<html><b>Ringworld Sky Lighting</b><br>When checked, the ground of a ringworld is lit by its own sky "
			"as well as by the sun.</html>"));

	QLabel* ownBodyLabel = new QLabel(tr("Own Body"));
	QLabel* terrainDetailLabel = new QLabel(tr("Terrain Detail"));
	QLabel* shadowSizeLabel = new QLabel(tr("Shadow Map"));
	QLabel* shadowSoftLabel = new QLabel(tr("Edges"));
	QLabel* shadowCacheLabel = new QLabel(tr("Updates"));
	QLabel* shadowTerrainLabel = new QLabel(tr("Terrain Shadows"));
	m_ShadowMapWidgets << shadowSizeLabel << shadowSoftLabel;
	UpdateShadowControls();

	QScrollArea* scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll->setFrameShape(QFrame::NoFrame);
	QWidget* content = new QWidget;
	QVBoxLayout* contentLay = new QVBoxLayout(content);
	contentLay->setContentsMargins(6, 4, 6, 12);
	contentLay->setSpacing(10);
	QList<AuRenderSection*> sections;

	{
		AuRenderSection* sec = AddRenderSection(tr("Display"), content, contentLay, sections);
		AuRenderBox* box = sec->Box(tr("Screen"));
		box->Row(frameRateLabel, frameRate);
		box->Row(fovlabel, m_FoVSlider, m_FoVLabel);
		box->Style(1);
		box->Row(classicLoadingAnimation);
		box = sec->Box(tr("First Person View"));
		box->Row(ownBodyLabel, cbdrawme);
		box->Row(ckdrawgun);
		box->Row(ckdrawhelmethud);
	}
	{
		AuRenderSection* sec = AddRenderSection(tr("Experimental"), content, contentLay, sections);
		AuRenderBox* box = sec->Box(tr("Camera"));
		box->Style(2);
		box->Row(expBloomTitle, expBloom, expBloomLabel);
		box->Row(expAutoExposure);
		box->Row(expGrain);
		box->Row(expFlare);
		box->Row(expToneMapLabel, expToneMap);
		box = sec->Box(tr("Space and Planets"));
		box->Style(2);
		box->Row(expSkyLabel, expSky);
		box->Row(expParticlesLabel, expParticles);
		box->Row(expSurfaceLabel, expSurface);
		box->Row(expShellLabel, expShell);
		box->Row(expAtmLabel, expAtm);
		box->Row(expRingLight);
	}
	{
		AuRenderSection* sec = AddRenderSection(tr("Sky & Space"), content, contentLay, sections);
		AuRenderBox* box = sec->Box(tr("Sky Box"));
		box->Row(ckdrawsky);
		box->Row(ckdrawneb);
		box->Style(1);
		box->Row(nebulaModeLabel, nebulaMode);
		box->Row(m_NebulaQualityLabel, m_NebulaQuality);
		box->Style(0);
		box->Row(m_SkyBoxMipmap);
		box->Row(skyboxsizelabel, m_SkyBoxSizeSlider, m_SkyBoxSizeLabel);
		box = sec->Box(tr("Space"));
		box->Row(ckdrawspecks);
		box->Style(1);
		box->Row(giantModeLabel, giantMode);
		box->Row(beltModeLabel, beltMode);
		box->Row(wormholeModeLabel, wormholeMode);
		box->Row(m_WormholeQualityLabel, m_WormholeQuality);
	}
	{
		AuRenderSection* sec = AddRenderSection(tr("Planets & Weather"), content, contentLay, sections);
		AuRenderBox* box = sec->Box(tr("Atmosphere"));
		box->Style(1);
		box->Row(atmModeLabel, atmMode);
		box->Row(cloudModeLabel, m_CloudMode);
		box->Row(m_CloudVolumeScaleLabel, m_CloudVolumeScale);
		box->Style(0);
		box->Row(cloudsLabel, cloudsSlider, m_Clouds);
		box->Row(ckdrawprecip);
		box = sec->Box(tr("Water"));
		box->Style(1);
		box->Row(waterModeLabel, waterMode);
		box->Style(0);
		box->Row(ckbumpmapseas);
		box = sec->Box(tr("World Map"));
		box->Row(mapQualLabel, mapQualSlider, m_WorldMapQuality);
	}
	{
		AuRenderSection* sec = AddRenderSection(tr("Terrain"), content, contentLay, sections);
		AuRenderBox* box = sec->Box(tr("Ground"));
		box->Style(1);
		box->Row(terrainDetailLabel, cbterraindetail);
		box->Style(0);
		box->Row(detailedTerrainRangeLabel, detailedTerrainRangeSlider, m_DetailedTerrainRange);
		box->Row(groundTextureSizeLabel, groundTextureSizeSlider, m_GroundTextureSize);
		box->Style(1);
		box->Row(terrainBlending);
		box->Row(classicGroundTextures);
		box->Style(0);
		box->Row(mipmapGroundTextures);
		box = sec->Box(tr("View Ranges"));
		box->Row(rockViewRangeLabel, rockViewRangeSlider, m_RockViewRange);
		box->Row(buildingViewRangeLabel, buildingViewRangeSlider, m_BuildingViewRange);
	}
	{
		AuRenderSection* sec = AddRenderSection(tr("Plants"), content, contentLay, sections);
		AuRenderBox* box = sec->Box(tr("Plants"));
		box->Style(1);
		box->Row(newFlora);
		box->Style(0);
		box->Row(grassLabel, grassSlider, m_GroundCoverQuantity);
		box->Row(grassViewRangeLabel, grassViewRangeSlider, m_GrassViewRange);
		box->Row(shrubViewRangeLabel, shrubViewRangeSlider, m_ShrubViewRange);
		box->Row(treeViewRangeLabel, treeViewRangeSlider, m_TreeViewRange);
		box->Row(plantTextureSizeLabel, plantTextureSizeSlider, m_PlantTextureSize);
	}
	{
		AuRenderSection* sec = AddRenderSection(tr("Lighting & Shadows"), content, contentLay, sections);
		AuRenderBox* box = sec->Box(tr("Lighting"));
		box->Style(1);
		box->Row(perPixelLighting);
		box->Style(0);
		box->Row(maxLightsLabel, maxLightsSlider, m_MaxLightsLabel);
		box->Style(1);
		box->Row(skinGlossTitle, glossSliders[0], m_SkinGlossLabel);
		box->Row(clothGlossTitle, glossSliders[1], m_ClothGlossLabel);
		box->Row(hairGlossTitle, glossSliders[2], m_HairGlossLabel);
		box = sec->Box(tr("Shadows"));
		box->Style(1);
		box->Row(shadows);
		box->Row(m_ShadowMapsCheck);
		box->Row(shadowCasterTitle);
		for(int ci = 0; ci < m_ShadowCasterChecks.size(); ci++)
			box->Row(m_ShadowCasterChecks[ci]);
		box->Row(secondSun);
		box = sec->Box(tr("Shadow Quality"), true);
		box->Style(1);
		box->Row(shadowSizeLabel, cbshadowsize);
		box->Row(shadowSoftLabel, cbshadowsoft);
		box->Row(shadowCacheLabel, cbshadowcache);
		box->Row(shadowTerrainLabel, cbshadowterrain);
		box->Row(shadowDistanceTitle, shadowDistanceSlider, m_ShadowDistanceLabel);
		box->Row(shadowCreatureTitle, shadowCreatureSlider, m_ShadowCreatureDistanceLabel);
		box->Row(shadowPlantTitle, shadowPlantSlider, m_ShadowPlantDistanceLabel);
		box->Row(shadowGrassTitle, shadowGrassSlider, m_ShadowGrassDistanceLabel);
		box->Row(shadowLightsTitle, shadowLightsSlider, m_ShadowLightsLabel);
		box->Row(shadowBiasTitle, shadowBiasSlider, m_ShadowBiasLabel);
	}
	{
		AuRenderSection* sec = AddRenderSection(tr("Objects"), content, contentLay, sections);
		AuRenderBox* box = sec->Box(tr("Pictures"));
		box->Row(ckdrawframedpics);
		box->Row(framedPictureSizeLabel, framedPictureSizeSlider, m_FramedPictureSize);
	}
	{
		AuRenderSection* sec = AddRenderSection(tr("Plant Model Generator"), content, contentLay, sections);
		AuRenderBox* box = sec->Box(tr("Plant Model Generator"), true);
		box->Fold(tr("Tree and Branch Detail"));
		box->Row(treeTrunkFacesLabel, treeTrunkFacesSpin);
		box->Row(treeTrunkMaxSegsLabel, treeTrunkMaxSegsSpin);
		box->Row(treeTrunkMinDiaLabel, treeTrunkMinDiaEdit);
		box->Row(plantBranchMaxSegsLabel, plantBranchMaxSegsSpin);
	}
	contentLay->addStretch(1);
	scroll->setWidget(content);
	for(int si = 0; si < sections.size(); si++)
		sections[si]->Relayout();

	QLabel* presetsLabel = new QLabel(tr("Presets:"));
	QLineEdit* find = new QLineEdit;
	find->setPlaceholderText(tr("Find a setting..."));
	find->setClearButtonEnabled(true);
	find->setMinimumWidth(120);
	find->setMaximumWidth(220);
	m_OpenGLInfo->setWordWrap(true);
	QHBoxLayout* topLay = new QHBoxLayout;
	topLay->setSpacing(6);
	topLay->addWidget(presetsLabel);
	topLay->addWidget(lowMemoryDefault);
	topLay->addWidget(resetDefault);
	topLay->addWidget(maxGraphicsDefault);
	topLay->addWidget(find);
	topLay->addWidget(m_OpenGLInfo, 1);
	if(queryVers)
		topLay->addWidget(queryVers);

	QLabel* links = new QLabel;
	links->setWordWrap(true);
	links->setTextFormat(Qt::RichText);
	std::shared_ptr<int> current = std::make_shared<int>(0);
	auto drawLinks = [links, sections, current]()
	{
		QString html;
		for(int i=0; i<sections.size(); i++)
		{
			if(!sections[i]->Any())
				continue;
			if(!html.isEmpty())
				html += "&nbsp;&nbsp;&nbsp; ";
			QString style = i == *current
					? "color:#ffffff; text-decoration:underline;" : "color:#55aaff; text-decoration:none;";
			html += QString("<a href=\"%1\" style=\"%2\"><span style=\"%2\">%3</span></a>").arg(i).arg(style)
					.arg(sections[i]->Title().toHtmlEscaped().replace(" ", "&nbsp;"));
		}
		links->setText(html);
	};
	auto spy = [scroll, sections, current, drawLinks]()
	{
		QScrollBar* bar = scroll->verticalScrollBar();
		int at = -1;
		for(int i=0; i<sections.size(); i++)
		{
			if(!sections[i]->Any())
				continue;
			if(at < 0 || sections[i]->y() - 24 <= bar->value())
				at = i;
		}
		if(bar->maximum() > 0 && bar->value() >= bar->maximum())
			for(int i=sections.size() - 1; i>=0; i--)
				if(sections[i]->Any())
				{
					at = i;
					break;
				}
		if(at != *current)
		{
			*current = at;
			drawLinks();
		}
	};
	connect(scroll->verticalScrollBar(), &QScrollBar::valueChanged, this, spy);
	connect(links, &QLabel::linkActivated, this, [scroll, sections](const QString& link)
	{
		int i = link.toInt();
		if(i >= 0 && i < sections.size())
			scroll->verticalScrollBar()->setValue(sections[i]->y());
	});
	auto refilter = [this, find, scroll, sections, current, drawLinks, spy]()
	{
		QString query = find->text().trimmed().toLower();
		for(int si = 0; si < sections.size(); si++)
			sections[si]->SetQuery(query);
		scroll->verticalScrollBar()->setValue(0);
		*current = -1;
		drawLinks();
		QTimer::singleShot(0, this, spy);
	};
	connect(find, &QLineEdit::textChanged, this, refilter);
	drawLinks();

	QLabel* styleLabel = new QLabel(tr("Graphics:"));
	QLabel* styleDesc = new QLabel;
	styleDesc->setWordWrap(true);
	QLabel* styleRestart = new QLabel;
	styleRestart->setWordWrap(true);
	styleRestart->setStyleSheet("QLabel { color: rgb(216,178,74); }");
	QStringList styleDescs;
	styleDescs << tr("The original game look and settings. Newer effects are off, and your Enhanced choices are kept "
			"for when you switch back.")
			<< tr("Adds volumetric clouds, nebulae and wormholes, new water, atmospheres, gas giants and asteroid "
			"belts, shadows and per-pixel lighting.")
			<< tr("Enhanced plus HDR lighting, a new star sky, and planets, clouds and atmospheres seen from space. "
			"Still in testing.");
	QString restartOn = tr("Experimental graphics start after you restart the game.");
	QString restartOff = tr("Experimental graphics stay on until you restart the game.");
	auto showStyle = [styleDesc, styleRestart, styleDescs, restartOn, restartOff, expRunning](int style)
	{
		styleDesc->setText(styleDescs.value(style));
		styleRestart->setText(style == 2 ? restartOn : restartOff);
		styleRestart->setVisible((style == 2) != expRunning);
	};
	QHBoxLayout* styleLay = new QHBoxLayout;
	styleLay->setSpacing(6);
	styleLay->addWidget(styleLabel);
	QList<QPushButton*> styleButtons;
	const QString styleNames[3] = { tr("Classic"), tr("Enhanced"), tr("Experimental") };
	for(int i=0; i<3; i++)
	{
		QPushButton* button = new QPushButton(styleNames[i]);
		button->setCheckable(true);
		button->setChecked(i == s_RenderStyle);
		button->setStyleSheet("QPushButton:checked { color: white; border-image: none; "
				"border: 2px solid rgb(216,178,74); border-radius: 4px; background-color: rgb(15,32,80); }");
		styleLay->addWidget(button);
		styleButtons << button;
	}
	styleLay->addWidget(styleDesc, 1);
	for(int i=0; i<3; i++)
		connect(styleButtons[i], &QPushButton::clicked, this, [i, styleButtons, showStyle, refilter, expRunning]()
		{
			for(int b=0; b<3; b++)
				styleButtons[b]->setChecked(b == i);
			s_RenderStyle = i;
			g_Au.Settings().writeEntry("/Settings/GraphicsStyle", i);
			if(!expRunning)
				ApplyGraphicsStyle(i == 0);
			showStyle(i);
			refilter();
		});
	showStyle(s_RenderStyle);

	QVBoxLayout* lay = new QVBoxLayout;
	lay->setMargin(2);
	lay->setSpacing(4);
	lay->addLayout(styleLay);
	lay->addWidget(styleRestart);
	lay->addLayout(topLay);
	lay->addWidget(links);
	lay->addWidget(scroll, 1);
	setLayout(lay);
}

AuSetRender::~AuSetRender()
{
}

void AuSetRender::SetPerPixelLighting(int value)
{
	g_Au.SetPerPixelLighting(value ? true : false);
	AuGLSLShader::SetPerPixelLighting(g_Au.PerPixelLighting());
}

void AuSetRender::SetShadows(int value)
{
	g_Au.SetShadows(value ? true : false);
	AuGLSLShader::SetShadows(g_Au.Shadows());
}

void AuSetRender::UpdateShadowControls()
{
	bool perPixel = m_PerPixelCheck->isChecked();
	bool shadows = perPixel && m_ShadowsCheck->isChecked();
	bool maps = shadows && m_ShadowMapsCheck->isChecked();
	for(QList<QWidget*>::const_iterator wi = m_GlossWidgets.cbegin(); wi != m_GlossWidgets.cend(); wi++)
		(*wi)->setEnabled(perPixel);
	for(QList<QWidget*>::const_iterator wi = m_ShadowWidgets.cbegin(); wi != m_ShadowWidgets.cend(); wi++)
		(*wi)->setEnabled(shadows);
	for(QList<QWidget*>::const_iterator wi = m_ShadowMapWidgets.cbegin(); wi != m_ShadowMapWidgets.cend(); wi++)
		(*wi)->setEnabled(maps);
}

void AuSetRender::SetShadowMaps(int value)
{
	g_Au.SetShadowMaps(value ? true : false);
	AuGLSLShader::SetShadowMaps(g_Au.ShadowMaps());
}

void AuSetRender::SetShadowMapSize(int index)
{
	QComboBox* combo = qobject_cast<QComboBox*>(sender());
	if(!combo || index < 0)
		return;
	g_Au.SetShadowMapSize(combo->itemData(index).toInt());
	AuGLSLShader::SetShadowMapSize(g_Au.ShadowMapSize());
}

void AuSetRender::SetTerrainDetail(int index)
{
	QComboBox* combo = qobject_cast<QComboBox*>(sender());
	if(!combo || index < 0)
		return;
	g_Au.Settings().writeEntry("/Settings/TerrainDetail", combo->itemData(index).toInt());
}

void AuSetRender::SetOcclusionCulling(int index)
{
	QComboBox* combo = qobject_cast<QComboBox*>(sender());
	if(!combo || index < 0)
		return;
	g_Au.Settings().writeEntry("/Settings/OcclusionCulling", combo->itemData(index).toInt());
}

void AuSetRender::SetShadowTerrainLod(int index)
{
	QComboBox* combo = qobject_cast<QComboBox*>(sender());
	if(!combo || index < 0)
		return;
	g_Au.Settings().writeEntry("/Settings/ShadowTerrainLod", combo->itemData(index).toInt());
}

void AuSetRender::SetShadowCache(int index)
{
	QComboBox* combo = qobject_cast<QComboBox*>(sender());
	if(!combo || index < 0)
		return;
	g_Au.Settings().writeEntry("/Settings/ShadowCache", combo->itemData(index).toInt());
}

void AuSetRender::SetShadowMapSoftness(int index)
{
	QComboBox* combo = qobject_cast<QComboBox*>(sender());
	if(!combo || index < 0)
		return;
	g_Au.SetShadowMapSoftness(combo->itemData(index).toInt());
	AuGLSLShader::SetShadowMapSoftness(g_Au.ShadowMapSoftness());
}

void AuSetRender::SetShadowDistance(int value)
{
	g_Au.SetShadowMapRadius(value*10);
	m_ShadowDistanceLabel->setText(QString("%1m").arg(g_Au.ShadowMapRadius()));
	AuGLSLShader::SetShadowMapRadiusMeters(g_Au.ShadowMapRadius());
}

void AuSetRender::SetShadowBias(int value)
{
	g_Au.SetShadowMapBias(value/20.);
	m_ShadowBiasLabel->setText(QString::number(g_Au.ShadowMapBias(), 'f', 2));
	AuGLSLShader::SetShadowMapBias(g_Au.ShadowMapBias());
}

void AuSetRender::SetShadowsDebug(int value)
{
	g_Au.SetShadowsDebug(value ? true : false);
	AuGLSLShader::SetShadowsDebug(g_Au.ShadowsDebug());
}

void AuSetRender::SetShadowCreatureDistance(int value)
{
	g_Au.SetShadowCreatureDistance(value);
	m_ShadowCreatureDistanceLabel->setText(QString("%1m").arg(g_Au.ShadowCreatureDistance()));
	AuGLSLShader::SetShadowCasterLimitMeters(SSF_Creatures, g_Au.ShadowCreatureDistance());
}

void AuSetRender::SetShadowPlantDistance(int value)
{
	g_Au.SetShadowPlantDistance(value);
	m_ShadowPlantDistanceLabel->setText(QString("%1m").arg(g_Au.ShadowPlantDistance()));
	AuGLSLShader::SetShadowCasterLimitMeters(SSF_Plants, g_Au.ShadowPlantDistance());
}

void AuSetRender::SetShadowGrassDistance(int value)
{
	g_Au.SetShadowGrassDistance(value);
	m_ShadowGrassDistanceLabel->setText(g_Au.ShadowGrassDistance() ? QString("%1m").arg(g_Au.ShadowGrassDistance()) : tr("Off"));
}

void AuSetRender::SetNewFlora(int value)
{
	g_Au.SetNewFlora(value ? true : false);
}

void AuSetRender::SetTerrainBlending(int value)
{
	g_Au.SetTerrainBlending(value ? true : false);
}

void AuSetRender::SetClassicGroundTextures(int value)
{
	g_Au.SetClassicGroundTextures(value ? true : false);
}

void AuSetRender::SetMipmapGroundTextures(int value)
{
	g_Au.SetMipmapGroundTextures(value ? true : false);
}

void AuSetRender::SetShadowCasters()
{
	unsigned int families = g_Au.ShadowCasters();
	for(QList<QCheckBox*>::const_iterator ci = m_ShadowCasterChecks.cbegin(); ci != m_ShadowCasterChecks.cend(); ci++)
	{
		unsigned int bit = 1u << (*ci)->property("family").toInt();
		families = (*ci)->isChecked() ? (families | bit) : (families & ~bit);
	}
	g_Au.SetShadowCasters(families);
	AuGLSLShader::SetShadowCasters(g_Au.ShadowCasters());
}

void AuSetRender::SetShadowLights(int value)
{
	g_Au.SetShadowLights(value);
	m_ShadowLightsLabel->setText(g_Au.ShadowLights() ? QString::number(g_Au.ShadowLights()) : tr("Off"));
	AuGLSLShader::SetShadowLights(g_Au.ShadowLights());
}

void AuSetRender::SetShadowSecondSun(int value)
{
	g_Au.SetShadowSecondSun(value ? true : false);
	AuGLSLShader::SetShadowSecondSun(g_Au.ShadowSecondSun());
}

void AuSetRender::SetRenderCounters(int value)
{
	g_Au.SetRenderCounters(value ? true : false);
	AuRenderCounters::s_On = g_Au.RenderCounters();
}

void AuSetRender::SetSkinGloss(int value)
{
	g_Au.SetPerPixelSkinGloss(value/100.);
	m_SkinGlossLabel->setText(QString("%1%").arg(value));
	AuGLSLShader::SetPerPixelSkinGloss((float)g_Au.PerPixelSkinGloss());
}

void AuSetRender::SetClothGloss(int value)
{
	g_Au.SetPerPixelClothGloss(value/100.);
	m_ClothGlossLabel->setText(QString("%1%").arg(value));
	AuGLSLShader::SetPerPixelClothGloss((float)g_Au.PerPixelClothGloss());
}

void AuSetRender::SetHairGloss(int value)
{
	g_Au.SetPerPixelHairGloss(value/100.);
	m_HairGlossLabel->setText(QString("%1%").arg(value));
	AuGLSLShader::SetPerPixelHairGloss((float)g_Au.PerPixelHairGloss());
}

void AuSetRender::SetDrawBody(int index)
{
	int drawBody = cbdrawme->itemData(index).toInt();
	g_Au.SetDrawBodyModel(drawBody);
}

void AuSetRender::SetDrawFramedPictures(int value)
{
	g_Au.SetDrawFramedPictures(value ? true : false);
}

void AuSetRender::SetDrawGun(int value)
{
	g_Au.SetDrawGun(value ? true : false);
}

void AuSetRender::SetDrawNebulaCloud(int value)
{
	g_Au.SetDrawNebulaCloud(value ? true : false);
}

void AuSetRender::SetDrawSpecks(int value)
{
	g_Au.SetDrawSpecks(value ? true : false);
}

void AuSetRender::SetDrawSkyBox(int value)
{
	g_Au.SetDrawSkyBox(value ? true : false);
}

void AuSetRender::SetBumpMapSeas(int value)
{
	g_Au.SetBumpMapSeas(value ? true : false);
}

void AuSetRender::SetDrawWeatherEffects(int value)
{
	g_Au.SetDrawWeatherEffects(value ? true : false);
}

void AuSetRender::SetDrawHelmetHUDAlways(int value)
{
	g_Au.SetDrawHelmetHUDAlways(value ? true : false);
}

void AuSetRender::SetUseClassicLoadingAnimation(int value)
{
	g_Au.SetUseClassicLoadingAnimation(value ? true : false);
}

void AuSetRender::GroundTextureSizeChanged(int value)
{
	g_Au.SetGroundTextureSize(value);
	m_GroundTextureSize->setText(QString("%1 pixels").arg(g_Au.GroundTextureSize()));
}

void AuSetRender::FramedPictureSizeChanged(int value)
{
	g_Au.SetFramedPictureSize(value);
	m_FramedPictureSize->setText(QString("%1 pixels").arg(g_Au.FramedPictureSize()));
}

void AuSetRender::PlantBranchMaxSegsChanged(int value)
{
	g_Au.SetPlantBranchMaxSegs(value);
}

void AuSetRender::PlantTextureSizeChanged(int value)
{
	g_Au.SetPlantTextureSize(value);
	m_PlantTextureSize->setText(QString("%1 pixels").arg(g_Au.PlantTextureSize()));
}

void AuSetRender::TreeTrunkMinDiaChanged(const QString& value)
{
	float minDia = QVariant(value).toFloat();
	g_Au.SetTreeTrunkMinDia(minDia);
}

void AuSetRender::TreeTrunkFacesChanged(int value)
{
	g_Au.SetTreeTrunkFaces(value);
}

void AuSetRender::TreeTrunkMaxSegsChanged(int value)
{
	g_Au.SetTreeTrunkMaxSegs(value);
}

void AuSetRender::SetGroundCoverQty(int value)
{
	g_Au.SetGroundCoverQty(value);
	m_GroundCoverQuantity->setText(QString("%1%").arg(value/10));
}

void AuSetRender::SetDivTexels(int value)
{
	g_Au.SetDivTexels(value);

	if(g_Au.DivTexels() == 1)
		m_WorldMapQuality->setText(tr("Low"));
	else if(g_Au.DivTexels() == 2)
		m_WorldMapQuality->setText(tr("Medium"));
	else
		m_WorldMapQuality->setText(tr("High"));
}

void AuSetRender::SetDetailedTerrainRange(int value)
{
	g_Au.SetDetailedTerrainRange(value);
	m_DetailedTerrainRange->setText(QString("%1m").arg(value));
}

void AuSetRender::SetGrassViewRange(int value)
{
	g_Au.SetGrassViewRange(value);
	m_GrassViewRange->setText(QString("%1m").arg(value));
}

void AuSetRender::SetRockViewRange(int value)
{
	g_Au.SetRockViewRange(value);
	m_RockViewRange->setText(QString("%1m").arg(value));
}

void AuSetRender::SetShrubViewRange(int value)
{
	g_Au.SetShrubViewRange(value);
	m_ShrubViewRange->setText(QString("%1m").arg(value));
}

void AuSetRender::SetBuildingViewRange(int value)
{
	g_Au.SetBuildingViewRange(value);
	m_BuildingViewRange->setText(QString("%1m").arg(value));
}

void AuSetRender::SetTreeViewRange(int value)
{
	g_Au.SetTreeViewRange(value);
	m_TreeViewRange->setText(QString("%1m").arg(value));
}

void AuSetRender::ResetDefault()
{
	//ckdrawgun->setChecked(true);
	//ckdrawminime->setChecked(true);
	//ckdrawframedpics->setChecked(true);
	//ckdrawsky->setChecked(true);
	//ckdrawprecip->setChecked(true);

	maxLightsSlider->setValue(8);
	cloudsSlider->setValue(1);
	framedPictureSizeSlider->setValue(512);
	groundTextureSizeSlider->setValue(128);
	plantTextureSizeSlider->setValue(256);
	mapQualSlider->setValue(2);
	detailedTerrainRangeSlider->setValue(800);
	rockViewRangeSlider->setValue(150);
	grassSlider->setValue(200);
	grassViewRangeSlider->setValue(100);
	shrubViewRangeSlider->setValue(200);
	treeViewRangeSlider->setValue(400);
	buildingViewRangeSlider->setValue(12000);
	m_SkyBoxSizeSlider->setValue(1024);
	m_SkyBoxMipmap->setChecked(true);

	m_FoVSlider->setValue(60);
}

void AuSetRender::LowMemoryDefault()
{
	maxLightsSlider->setValue(4);
	cloudsSlider->setValue(0);
	framedPictureSizeSlider->setValue(64);
	groundTextureSizeSlider->setValue(64);
	plantTextureSizeSlider->setValue(64);
	mapQualSlider->setValue(0);
	detailedTerrainRangeSlider->setValue(500);
	rockViewRangeSlider->setValue(150);
	grassSlider->setValue(100);
	grassViewRangeSlider->setValue(100);
	shrubViewRangeSlider->setValue(150);
	treeViewRangeSlider->setValue(300);
	buildingViewRangeSlider->setValue(6000);
	m_SkyBoxSizeSlider->setValue(512);
	m_SkyBoxMipmap->setChecked(false);
}

void AuSetRender::MaxGraphicsDefault()
{
	maxLightsSlider->setValue(MAX_POINT_LIGHTS);
	cloudsSlider->setValue(3);
	framedPictureSizeSlider->setValue(2048);
	groundTextureSizeSlider->setValue(256);
	plantTextureSizeSlider->setValue(512);
	mapQualSlider->setValue(3);
	detailedTerrainRangeSlider->setValue(1000);
	rockViewRangeSlider->setValue(500);
	grassSlider->setValue(1000);
	grassViewRangeSlider->setValue(200);
	shrubViewRangeSlider->setValue(500);
	treeViewRangeSlider->setValue(1000);
	buildingViewRangeSlider->setValue(20000);
	m_SkyBoxSizeSlider->setValue(1024);
	m_SkyBoxMipmap->setChecked(true);
}

void AuSetRender::SetOpenGLInfo(int textureUnits, int uniformLocs)
{
	if(!m_OpenGLInfo)
		return;

	QString tumsg;
	if(textureUnits < 0)
		tumsg = tr("<html>Fragment shaders require 16 texture units.</html>");
	else if(textureUnits < 16)
		tumsg = tr("<html>Fragment shaders require 16 texture units.<br>"
				"<b>OpenGL driver supports only %1 texture units.<br>"
				"This is insufficient to run <i>%3</i>.</b>"
				"<br>"
				"OpenGL driver supports %L2 uniform locations."
				"</html>").arg(textureUnits).arg(uniformLocs).arg(g_Au.ApplicationName());
	else
		tumsg = tr("<html>Fragment shaders require 16 texture units.<br>"
				"OpenGL driver supports %1 texture units."
				"<br>"
				"OpenGL driver supports %L2 uniform locations."
				"</html>").arg(textureUnits).arg(uniformLocs);

	m_OpenGLInfo->setText(tumsg);
	if(textureUnits < 16)
	{
		QPalette pal;
		pal.setColor(QPalette::WindowText, QColor(255,32,32));
		m_OpenGLInfo->setPalette(pal);
	}
}

void AuSetRender::QueryOpenGLVersions()
{
	QStringList glVers;
	AuGLEffects::OpenGLVersions(glVers);

	QString msg = QObject::tr("<html><p>The current video device says it supports the following OpenGL versions:</p>");

	if(glVers.isEmpty())
		msg += "<b>None</b><br>";
	else
		for(QStringList::const_iterator si = glVers.cbegin(); si != glVers.cend(); si++)
			msg += "<b>" + (*si) + "</b><br>";

	QMessageBox::information(0, "OpenGL Versions", msg, QMessageBox::Ok, QMessageBox::NoButton, QMessageBox::NoButton);
}

void AuSetRender::SetCloudMode(int index)
{
	g_Au.SetCloudMode(index);
	m_CloudVolumeScaleLabel->setEnabled(index == 1);
	m_CloudVolumeScale->setEnabled(index == 1);
}

void AuSetRender::SetNebulaMode(int index)
{
	AuVolClouds::SetNebulaMode(index);
	g_Au.Settings().writeEntry("/Settings/NebulaMode", AuVolClouds::NebulaMode());
	m_NebulaQualityLabel->setEnabled(index == 1);
	m_NebulaQuality->setEnabled(index == 1);
}

void AuSetRender::SetNebulaQuality(int index)
{
	AuVolClouds::SetNebulaQuality(index);
	g_Au.Settings().writeEntry("/Settings/NebulaQuality", AuVolClouds::NebulaQuality());
}

void AuSetRender::SetWormholeMode(int index)
{
	AuVolClouds::SetWormholeMode(index);
	g_Au.Settings().writeEntry("/Settings/WormholeMode", AuVolClouds::WormholeMode());
	m_WormholeQualityLabel->setEnabled(index == 1);
	m_WormholeQuality->setEnabled(index == 1);
}

void AuSetRender::SetWormholeQuality(int index)
{
	AuVolClouds::SetWormholeQuality(index);
	g_Au.Settings().writeEntry("/Settings/WormholeQuality", AuVolClouds::WormholeQuality());
}

void AuSetRender::SetBeltMode(int index)
{
	AuVolClouds::SetBeltMode(index);
	g_Au.Settings().writeEntry("/Settings/BeltMode", AuVolClouds::BeltMode());
}

void AuSetRender::SetFrameRateCap(int index)
{
	QComboBox* combo = qobject_cast<QComboBox*>(sender());
	if(!combo || index < 0)
		return;
	g_Au.Settings().writeEntry("/Settings/FrameRateCap", combo->itemData(index).toInt());
}

void AuSetRender::SetAtmMode(int index)
{
	AuVolClouds::SetAtmMode(index);
	g_Au.Settings().writeEntry("/Settings/AtmosphereMode", AuVolClouds::AtmMode());
}

void AuSetRender::SetGiantMode(int index)
{
	AuVolClouds::SetGiantMode(index);
	g_Au.Settings().writeEntry("/Settings/GiantMode", AuVolClouds::GiantMode());
}

void AuSetRender::SetWaterMode(int index)
{
	AuVolClouds::SetWaterMode(index);
	g_Au.Settings().writeEntry("/Settings/WaterMode", AuVolClouds::WaterMode());
}

void AuSetRender::SetCloudVolumeScale(int index)
{
	g_Au.SetCloudVolumeScale(index == 0 ? 100 : index == 1 ? 50 : 25);
}

void AuSetRender::SetClouds(int value)
{
	g_Au.SetDrawClouds(value);

	if(g_Au.DrawClouds() == 0)
		m_Clouds->setText(tr("None"));
	else if(g_Au.DrawClouds() == 1)
		m_Clouds->setText(tr("One Layer"));
	else if(g_Au.DrawClouds() == 2)
		m_Clouds->setText(tr("Two Layers"));
	else
		m_Clouds->setText(tr("Many Layers"));
}

void AuSetRender::SetMaxLights(int value)
{
	g_Au.SetMaxLights(value);
	m_MaxLightsLabel->setText(QString("%1 Lights").arg(g_Au.MaxLights()));
}

void AuSetRender::SetSkyBoxMipmap(int value)
{
	g_Au.SetSkyBoxMipMap(value ? true : false);
}

void AuSetRender::SetSkyBoxSize(int value)
{
	g_Au.SetSkyBoxPaneSize(value);
	m_SkyBoxSizeLabel->setText(QString("%1 pixels").arg(g_Au.SkyBoxPaneSize()));
}

void AuSetRender::FieldOfViewChanged(int value)
{
	double fovy = (double)value * DEG2RAD;
	g_Au.SetFieldOfViewY(fovy);
	m_FoVLabel->setText(QString("%1%2").arg(g_Au.FieldOfViewY()*RAD2DEG, 0,'f',0).arg(g_Au.DegreeSymbol()));
}


