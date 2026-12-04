// Copyright (c) 2026 OpenShores

#ifndef AuDesignerOldShip_H
#define AuDesignerOldShip_H

#include "audialog.h"
#include "audockwidget.h"
#include "oldbuilding.h"
#include "oldbuildingedit.h"
#include "oldship.h"
#include "oldshipconvert.h"
#include "oldshiptools.h"
#include "oldshipview.h"
#include <QHash>
#include <QImage>
#include <QList>
#include <QMap>
#include <QStringList>
#include <QVector>
#include <QWidget>

class AuColorButton;
class AuDesign;
class QAction;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLayout;
class QLineEdit;
class QListWidget;
class QPaintEvent;
class QTableWidget;
class QTabWidget;
class QMenu;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QTextBrowser;
class QToolButton;
class QUrl;

const int AuOldShipNameMax = 40;

QString AuOldShipRedText(const QString& text);
QString AuOldShipCounted(int count, const QString& one, const QString& many);

class AuOldShipPanel : public QWidget
{
	Q_OBJECT;
public:
	enum KIND
	{
		KIND_Spacecraft,
		KIND_Building
	};

	enum TOOL
	{
		TOOL_None,
		TOOL_Room,
		TOOL_EraseCells,
		TOOL_EraseRoom,
		TOOL_RoomNumber,
		TOOL_Detail,
		TOOL_EraseDetail,
		TOOL_EraseDetails,
		TOOL_Roof,
		TOOL_Select,
		TOOL_Stamp,
		TOOL_Pick,
		TOOL_Style
	};

	enum BRUSH
	{
		BRUSH_Cell,
		BRUSH_Box,
		BRUSH_Line
	};

private:
	struct ToolDef
	{
		TOOL							tool;
		int								arg;
		QString							icon;
		int								commodity;
	};

	KIND								m_Kind;
	OldShip::Design						m_Design;
	OldBuilding::Design					m_Building;
	OldShip::BuildingRules				m_Rules;
	int									m_Material;
	int									m_RoofClicks;
	OldShip::GridPoint					m_RoofPoint[2];
	QString								m_FileName;
	bool								m_Modified;
	int									m_Revision;
	int									m_ModelRevision;
	OldShip::Vec3						m_Origin;
	QString								m_ReportHtml;
	int									m_ReportRevision;
	QString								m_ReportShown;
	QList<OldShip::Problem>				m_Problems;

	QList<QToolButton*>				m_SpotButtons;
	QVector<ToolDef>					m_Tools;
	TOOL								m_Tool;
	int									m_ToolArg;
	int									m_ToolCommodity;
	QString								m_ToolIcon;
	int									m_Turn;
	int									m_Deck;
	bool								m_Solid;
	int									m_RoomNumber;
	int									m_BrushSize;
	bool								m_RetypeMode;

	QList<OldShip::Design>				m_UndoList;
	QList<OldShip::Design>				m_RedoList;
	OldShip::Design						m_Committed;
	bool								m_StrokeOpen;
	bool								m_StrokeRemembered;
	bool								m_StrokeFirst;
	bool								m_StrokeErase;
	bool								m_StrokeHasLast;
	double								m_StrokeLastX;
	double								m_StrokeLastY;
	OldShip::ToolState					m_ToolState;
	int									m_BrushShape;
	int									m_CornerCut;
	bool								m_BoxActive;
	int									m_BoxI0;
	int									m_BoxJ0;
	std::vector<OldShip::GridPoint>		m_BoxOutline;
	std::vector<OldShip::FootPoint>		m_Selection;
	int									m_SelectionDeck;
	bool								m_MoveActive;
	int									m_MoveI0;
	int									m_MoveJ0;
	int									m_MoveDx;
	int									m_MoveDy;
	bool								m_MoveFits;
	OldShip::Stamp						m_Stamp;
	int									m_StampTurn;
	QString								m_StampFitKey;
	bool								m_StampFits;
	QPushButton*						m_UndoButton;
	QPushButton*						m_RedoButton;
	QToolButton*						m_MirrorButton;
	QMenu*								m_SelectionMenu;
	QToolButton*						m_BrushButton[3];
	QSpinBox*							m_CornerCutBox;
	QCheckBox*							m_AutoNumber;

	QComboBox*							m_DeckBox;
	int									m_DeckBoxRevision;
	int									m_DeckBoxDeck;

	int									m_StyleWall;
	int									m_StyleArmor;
	bool								m_StyleRemove;
	int									m_StyleSubject;
	OldShip::StylePaint					m_StylePaint;
	bool								m_StyleGlassOn;
	OldShip::StyleGlass					m_StyleGlass;
	int									m_StyleFinish;
	OldShip::StyleCap					m_StyleCap[2];
	OldShip::StyleInside				m_StyleInside;

	QButtonGroup*						m_ToolGroup;
	QToolButton*						m_RenderMode;
	QToolButton*						m_Gravity;
	QToolButton*						m_GridButton[4];
	QToolButton*						m_RoomMode;
	QComboBox*							m_MaterialBox;
	QComboBox*							m_IndustryBox;
	QPushButton*						m_RoomNumberButton;
	QLabel*								m_BrushLabel;
	QLabel*								m_ArmorLabel;
	QLabel*								m_DeckLabel;
	QCheckBox*							m_Streamline;
	QSpinBox*							m_MinQuality;
	QToolButton*						m_SaveButton;
	QLabel*								m_Status;
	QTextBrowser*						m_Report;

public:
	AuOldShipPanel(KIND kind, QWidget* parent=0);
	virtual ~AuOldShipPanel();

	bool IsBuilding() const
	{
		return m_Kind == KIND_Building;
	}

	OldBuilding::Design Building() const;

	int Industry() const
	{
		return m_Building.industry;
	}

	int Material() const
	{
		return m_Material;
	}

	const OldShip::BuildingRules* Rules() const
	{
		return IsBuilding() ? &m_Rules : 0;
	}

	int ToolRoofType() const
	{
		return m_Tool == TOOL_Roof ? m_ToolArg : 0;
	}

	int RoofClicks() const
	{
		return m_RoofClicks;
	}

	const OldShip::GridPoint& RoofPoint(int which) const
	{
		return m_RoofPoint[which & 1];
	}

	bool ViewCancel();

	static QString BuildingFileFilter();
	static bool IsBuildingFileName(const QString& path);

	static bool LoadBuildingFile(const QString& path, OldBuilding::Design& building, QString& error);

	void SetBuilding(const OldBuilding::Design& building, const QString& fileName);

	bool ConfirmLoseChanges();
	bool ConfirmPathsForFinalize();
	QString RunPathCheck(OldShip::PathReportCounts& counts);

	bool IsModified() const
	{
		return m_Modified;
	}

	bool Save(bool askName);

	void UpdateTitle();

	const OldShip::Design& Design() const
	{
		return m_Design;
	}

	const QString& FileName() const
	{
		return m_FileName;
	}

	int BrushSize() const
	{
		return m_BrushSize;
	}

	int Deck() const
	{
		return m_Deck;
	}

	int GridLines() const;

	bool IsSolid() const
	{
		return m_Solid;
	}

	bool HasModel() const
	{
		return m_ModelRevision >= 0;
	}

	bool IsModelStale() const
	{
		return m_ModelRevision != m_Revision;
	}

	const QList<OldShip::Problem>& Problems() const
	{
		return m_Problems;
	}

	bool IsReportCurrent() const
	{
		return m_ReportRevision == m_Revision;
	}

	const OldShip::Vec3& Origin() const
	{
		return m_Origin;
	}

	int Revision() const
	{
		return m_Revision;
	}

	TOOL Tool() const
	{
		return m_Tool;
	}

	int ToolDetailType() const;

	int ToolCommodity() const
	{
		return m_Tool == TOOL_Detail ? m_ToolCommodity : 0;
	}

	const QString& ToolIcon() const
	{
		return m_ToolIcon;
	}

	void ViewHover(double gx, double gy);
	void ViewStroke(double gx, double gy, bool pressed, Qt::KeyboardModifiers mods=Qt::NoModifier);
	void ViewStrokeEnd(bool cancel);
	void ViewIdle();
	bool ViewKey(int key, Qt::KeyboardModifiers mods);
	void ViewGhost(double gx, double gy, bool hasMouse, std::vector<OldShip::Vec3>& yellow, std::vector<OldShip::Vec3>& green,
			std::vector<OldShip::Vec3>& red);

	void Undo();
	void Redo();

	bool SaveSelectionAsStamp(const QString& name, QString& msg);
	void UseStamp(const OldShip::Stamp& stamp);

	static QList<OldShip::Stamp> SavedStamps();
	static void KeepStamps(const QList<OldShip::Stamp>& stamps);
	static QString StampCode(const OldShip::Stamp& stamp);
	static bool StampFromCode(const QString& code, OldShip::Stamp& stamp);
	bool ViewTurn(int step);

	static bool IsLogLineNoteworthy(const QString& line);

	static bool LoadShipFile(const QString& path, OldShip::Design& ship, QString& error);

	void NewDesign();

	void SetModelMade(bool made, const OldShip::Vec3& origin);

	void SetModelGone();

	void SetReport(const QString& html, int revision, const QList<OldShip::Problem>& problems=QList<OldShip::Problem>());

	void SetGravityShown(bool on);

	void ShowLines();

	void SetDesign(const OldShip::Design& design, const QString& fileName);

protected:
	QToolButton* AddTool(TOOL tool, int arg, const QString& icon, const QString& toolTip, int commodity=0);
	bool Apply(double gx, double gy, QString& error);
	bool ApplyTool(double gx, double gy, std::string& reason);
	QToolButton* Button(const QString& icon, const QString& toolTip, bool available=true);
	QWidget* CreateEquipmentGroup();
	QWidget* CreateRoomsGroup();
	QString DeckWord(bool capital) const;
	QString DetailName(int detailType) const;
	int DetailVariant(int baseType, int turn) const;
	QString FileFilter() const;
	QString RoomName(int roomType) const;
	void RoofClick(double gx, double gy);
	void SelectIndustry(int industry);
	void UpdateSpotTools();
	void SetIndustry(int industry);
	void DesignChanged();
	void SelectTool(TOOL tool, int arg, const QString& icon, int commodity=0);
	void UpdateApplied(int numberBefore, int detailsBefore);
	void UpdateControls();
	void UpdateReport();

	void ClearTool();
	void CopySelectionToDeck(int decks);
	QLayout* CreateBrushRow(QWidget* parent);
	QWidget* CreateEditRow();
	void HistoryApplied(const QString& msg);
	void HistoryRemember();
	void InitEditState();
	bool MoveSelection(int dx, int dy, bool flip, bool keep, const QString& done);
	void PickUp(double gx, double gy);
	void ResetEditState();
	std::vector<int> SelectedRooms();
	void SelectStroke(double gx, double gy, bool pressed, Qt::KeyboardModifiers mods);
	void SetSelection(const std::vector<int>& rooms);
	void TurnSelection(int quarterTurns);
	void StampClick(double gx, double gy);
	QString ToolHint();
	bool ToolStroke(double gx, double gy, bool pressed, Qt::KeyboardModifiers mods);
	void UpdateEditControls();
	void UseTool(TOOL tool);

	void InitViewState();
	void UpdateViewControls();

	void ApplyStyle(int scope, int deck, int type, int number);
	void InitStyleState();
	void PruneStyle();
	void StyleClick(double gx, double gy, Qt::KeyboardModifiers mods);
	QString StyleHint() const;

protected slots:
	void ArmorDecrease();
	void ArmorIncrease();
	void CheckPaths();
	void BrushDown();
	void BrushUp();
	void DeckAbove();
	void DeckBelow();
	void EraseDeck();
	void GravityClicked(bool on);
	void GridToggled();
	void IndustryChanged(int index);
	void MaterialChanged(int index);
	void MinQualityChanged(int quality);
	void MoveCopy();
	void RenderModeClicked(bool solid);
	void ReportLinkClicked(const QUrl& link);
	void RoomModeToggled(bool on);
	void RoomNumberDown();
	void RoomNumberPressed();
	void RoomNumberUp();
	void SaveShip();
	void StreamlineClicked(bool on);
	void SystemModules();
	void ToolPicked(int id);
	void AutoNumberClicked(bool on);
	void BrushShapePicked(int shape);
	void CopySelectionAcross();
	void CopySelectionDown();
	void CopySelectionUp();
	void CornerCutChanged(int cells);
	void EraseSelection();
	void FlipSelection();
	void TurnSelectionLeft();
	void TurnSelectionRight();
	void MirrorClicked(bool on);
	void RedoClicked();
	void SelectAll();
	void SelectLopsided();
	void Stamps();
	void UndoClicked();
	void DeckPicked(int index);
	void ShipStyle();

signals:
	void DesignEdited();
	void FinalizeRequested();
	void GravityToggled(bool on);
	void LoadRequested();
	void LookRequested(double x, double y, int deck);
	void NewRequested();
	void RenderModeToggled(bool solid);
};

class AuOldShipDock : public AuDockWidget
{
	Q_OBJECT;
	AuOldShipPanel*						m_Panel;

public:
	AuOldShipDock(QWidget* parent, AuOldShipPanel::KIND kind=AuOldShipPanel::KIND_Spacecraft);

	AuOldShipPanel* Panel() const
	{
		return m_Panel;
	}

	virtual void SetAllowedAreas(Qt::DockWidgetAreas areas);
};

class AuOldShipMoveDlg : public AuDialog
{
	Q_OBJECT;
	QRadioButton*						m_MoveDesign;
	QRadioButton*						m_MoveDeck;
	QRadioButton*						m_CopyDeck;
	QSpinBox*							m_X;
	QSpinBox*							m_Y;
	QSpinBox*							m_Decks;
	QSpinBox*							m_Repeat;

public:
	enum WHAT
	{
		MoveDesign,
		MoveDeck,
		CopyDeck
	};

	AuOldShipMoveDlg(int deck, QWidget* parent=0, bool building=false);

	WHAT What() const;
	int X() const;
	int Y() const;
	int Decks() const;
	int Repeat() const;
};

class AuOldShipStampsDlg : public AuDialog
{
	Q_OBJECT;
	AuOldShipPanel*						m_Panel;
	QList<OldShip::Stamp>				m_Stamps;
	int									m_Standard;
	OldShip::Stamp						m_Chosen;
	bool								m_HasChosen;
	QListWidget*						m_List;
	QLineEdit*							m_Name;
	QLineEdit*							m_Code;
	QLabel*								m_Message;
	QPushButton*						m_UseButton;
	QPushButton*						m_DeleteButton;
	QPushButton*						m_CodeButton;

public:
	AuOldShipStampsDlg(AuOldShipPanel* panel, QWidget* parent=0);

	bool HasChosen() const
	{
		return m_HasChosen;
	}

	const OldShip::Stamp& Chosen() const
	{
		return m_Chosen;
	}

protected:
	void Fill(const QString& select);

protected slots:
	void AddCode();
	void CopyCode();
	void Delete();
	void RowChanged(int row);
	void SaveSelection();
	void Use();
};

class AuOldShipProfileView : public QWidget
{
	std::vector<OldShip::WallPoint>		m_Points;

public:
	AuOldShipProfileView(QWidget* parent=0);

	void SetPoints(const std::vector<OldShip::WallPoint>& points);

protected:
	virtual void paintEvent(QPaintEvent* e);
};

class AuOldShipProfileDlg : public AuDialog
{
	Q_OBJECT;
	QLineEdit*							m_Name;
	QTableWidget*						m_Table;
	AuOldShipProfileView*				m_View;
	QLabel*								m_Message;

public:
	AuOldShipProfileDlg(const OldShip::CustomWall& wall, QWidget* parent=0);

	OldShip::CustomWall Wall() const;

protected:
	void AddRow(int row, const OldShip::WallPoint& point);
	std::vector<OldShip::WallPoint> Points() const;

protected slots:
	void Accept();
	void AddPoint();
	void Changed();
	void RemovePoint();
};

class AuOldShipStyleDlg : public AuDialog
{
	Q_OBJECT;
	OldShip::Style						m_Style;
	int									m_Deck;
	bool								m_Remove;
	QListWidget*						m_Walls;
	AuOldShipProfileView*				m_View;
	QLabel*								m_Note;
	QButtonGroup*						m_Scope;
	QComboBox*							m_Type;
	QComboBox*							m_Armor;
	QCheckBox*							m_FollowArmor;
	QPushButton*						m_EditButton;
	QTabWidget*							m_Tabs;
	QWidget*							m_PaintPage;
	QWidget*							m_CapPage;
	QWidget*							m_InsidePage;
	QComboBox*							m_Source[4];
	AuColorButton*						m_Color[4];
	QSpinBox*							m_Opacity;
	QComboBox*							m_Pattern;
	QDoubleSpinBox*						m_PatternSize;
	QSpinBox*							m_PatternAngle;
	QSpinBox*							m_PatternSoft;
	QSpinBox*							m_Wear;
	QComboBox*							m_LitStyle;
	QCheckBox*							m_Tint;
	AuColorButton*						m_GlassColor;
	QSpinBox*							m_GlassOpacity;
	QCheckBox*							m_Lit;
	QComboBox*							m_Finish;
	QDoubleSpinBox*						m_TrimLow;
	QDoubleSpinBox*						m_TrimHigh;
	QComboBox*							m_CapKind[2];
	QDoubleSpinBox*						m_CapHeight[2];
	QDoubleSpinBox*						m_CapReach[2];
	QComboBox*							m_InWall;
	QComboBox*							m_InFloor;
	QComboBox*							m_InCeiling;
	QComboBox*							m_InLight;
	QComboBox*							m_InSource[5];
	AuColorButton*						m_InColor[5];
	QSpinBox*							m_InOpacity[3];
	QComboBox*							m_InPattern[2];
	QDoubleSpinBox*						m_InPatternSize[2];

public:
	AuOldShipStyleDlg(const OldShip::Design& design, int deck, int roomType, QWidget* parent=0);

	int ArmorLook() const;

	OldShip::StyleCap Cap(int which) const;

	int Finish() const;

	bool FollowArmor() const;

	OldShip::StyleGlass Glass() const;

	bool HasGlass() const;

	OldShip::StyleInside Inside() const;

	OldShip::StylePaint Paint() const;

	int Subject() const;

	OldShip::StyleTrim Trim() const;

	bool Remove() const
	{
		return m_Remove;
	}

	int RoomType() const;
	int Scope() const;

	const OldShip::Style& Style() const
	{
		return m_Style;
	}

	int Wall() const;

protected:
	OldShip::PaintColor GetColor(int which) const;
	void Fill(int select);

protected slots:
	void EditProfile();
	void NewProfile();
	void RemoveStyle();
	void WallPicked(int row);
};

class AuOldShipModulesDlg : public AuDialog
{
	Q_OBJECT;
	QComboBox*							m_Ftl;
	QComboBox*							m_Sensor;
	QComboBox*							m_Shield;
	QMap<int, QComboBox*>				m_Bays;
	QMap<int, QComboBox*>				m_Transporters;
	QMap<int, QComboBox*>				m_Surgery;

public:
	AuOldShipModulesDlg(const OldShip::Design& design, QWidget* parent=0);

	bool Apply(OldShip::Design& design) const;
};

class AuOldShipReportDlg : public AuDialog
{
	Q_OBJECT;
public:
	AuOldShipReportDlg(const QString& title, const QString& html, QWidget* parent=0);
};

class AuOldShipLogDlg : public AuDialog
{
	Q_OBJECT;
public:
	AuOldShipLogDlg(const QString& headline, const QStringList& log, QWidget* parent=0, bool building=false);

	static QString LogHtml(const QStringList& log);
};

#endif
