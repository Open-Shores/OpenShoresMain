// Copyright (c) 2026 OpenShores

#ifndef OLDSHIPTYPES_H
#define OLDSHIPTYPES_H

namespace OldShip
{

const double Pi = 3.14159265358979323846;
const double MeterInFeet = 3.28083989501312;

struct RoomTypeInfo
{
	const char*	name;
	const char*	desc;
};

struct DetailTypeInfo
{
	const char*	name;
	const char*	desc;
	int			okOnBridge;
	int			crew;
	int			placement;
	int			techLevel;
	int			mass;
};

enum PLACEMENT
{
	PLACE_Berth = 65535,
	PLACE_HullWall = 65534,
	PLACE_InteriorWall = 65533,
	PLACE_Floor = 65532,
	PLACE_HullTopBottom = 65531,
	PLACE_Extents = 65530,
	PLACE_Anywhere = 65529,
	PLACE_OutsideDeck0 = 65528,
	PLACE_Stairs = 65527,
	PLACE_FloorOrOutside = 65526
};

enum OLDROOMTYPE
{
	ROOMTYPE_None = 0,
	ROOMTYPE_Barracks = 1,
	ROOMTYPE_Bridge = 2,
	ROOMTYPE_Brig = 3,
	ROOMTYPE_OfficerCabin = 4,
	ROOMTYPE_Hold = 5,
	ROOMTYPE_Hall = 6,
	ROOMTYPE_CrewCabin = 7,
	ROOMTYPE_EngineRoom = 8,
	ROOMTYPE_FuelCell = 9,
	ROOMTYPE_Galley = 10,
	ROOMTYPE_GravityWell = 11,
	ROOMTYPE_Unused12 = 12,
	ROOMTYPE_VehicleBay = 13,
	ROOMTYPE_Lounge = 14,
	ROOMTYPE_OpenToBelow = 15,
	ROOMTYPE_SensorRoom = 16,
	ROOMTYPE_ShieldRoom = 17,
	ROOMTYPE_Sickbay = 18,
	ROOMTYPE_Stateroom = 19,
	ROOMTYPE_TransporterRoom = 20,
	ROOMTYPE_WeaponBay = 21,
	ROOMTYPE_RoofGable = 22,
	ROOMTYPE_RoofHip = 23,
	ROOMTYPE_RoofRound = 24,
	ROOMTYPE_Count = 25,
	ROOMTYPE_FirstRoof = ROOMTYPE_RoofGable,
	ROOMTYPE_LastRoof = ROOMTYPE_RoofRound,
	ROOMTYPE_LastPainted = ROOMTYPE_WeaponBay
};

const int RoomNumberMax = 255;

inline int RoomNumberShown(int roomNumber)
{
	return roomNumber + 1;
}

inline bool IsRoofType(int roomType)
{
	return roomType >= ROOMTYPE_FirstRoof && roomType <= ROOMTYPE_LastRoof;
}

const int DetailTurns = 8;

enum OLDDETAILTYPE
{
	DETAILTYPE_None = 0,
	DETAILTYPE_NavigatorStation = 1,
	DETAILTYPE_DoubleBerth = 2,
	DETAILTYPE_LargeHullDoor = 3,
	DETAILTYPE_MedicStation = 4,
	DETAILTYPE_Door = 5,
	DETAILTYPE_EngineerStation = 6,
	DETAILTYPE_FireControlStation = 7,
	DETAILTYPE_Hatch = 8,
	DETAILTYPE_HullOpening = 9,
	DETAILTYPE_ManeuverDrive = 10,
	DETAILTYPE_SurgeryUnit = 11,
	DETAILTYPE_Helm = 12,
	DETAILTYPE_PowerRelayStation = 13,
	DETAILTYPE_PowerPlant = 14,
	DETAILTYPE_SensorStation = 15,
	DETAILTYPE_Sensors = 16,
	DETAILTYPE_ShieldStation = 17,
	DETAILTYPE_Shields = 18,
	DETAILTYPE_TransporterStation = 19,
	DETAILTYPE_TransporterPad = 20,
	DETAILTYPE_TurretSide = 21,
	DETAILTYPE_TurretTop = 22,
	DETAILTYPE_WeaponSystem = 23,
	DETAILTYPE_FtlDrive = 24,
	DETAILTYPE_DoubleBerthTurned = 25,
	DETAILTYPE_DoubleBerthLast = 31,
	DETAILTYPE_LifeSupport = 32,
	DETAILTYPE_TurretBottom = 33,
	DETAILTYPE_TurretSideTurned = 34,
	DETAILTYPE_TurretSideLast = 40,
	DETAILTYPE_SpaceFighterLoc = 41,
	DETAILTYPE_SpaceFighterLocLast = 48,
	DETAILTYPE_CrewDoor = 49,
	DETAILTYPE_HullDoor = 50,
	DETAILTYPE_CrewHatch = 51,
	DETAILTYPE_HullHatch = 52,
	DETAILTYPE_LargeDoor = 53,
	DETAILTYPE_LargeCrewDoor = 54,
	DETAILTYPE_WallOpening = 55,
	DETAILTYPE_Railing = 56,
	DETAILTYPE_VehicleLoc = 57,
	DETAILTYPE_VehicleLocLast = 64,
	DETAILTYPE_SingleBerth = 65,
	DETAILTYPE_SingleBerthLast = 72,
	DETAILTYPE_CaptainsChair = 73,
	DETAILTYPE_GameTable = 74,
	DETAILTYPE_GameTableTurned = 75,
	DETAILTYPE_PivotPoint = 76,
	DETAILTYPE_HatchTurned = 77,
	DETAILTYPE_HatchLast = 83,
	DETAILTYPE_CrewHatchTurned = 84,
	DETAILTYPE_CrewHatchLast = 90,
	DETAILTYPE_HullHatchTurned = 91,
	DETAILTYPE_HullHatchLast = 97,
	DETAILTYPE_ContrailEmitter = 98,
	DETAILTYPE_WeaponEmitter = 99,
	DETAILTYPE_FlagPole = 100,
	DETAILTYPE_StairsStraight = 101,
	DETAILTYPE_StairsStraightLast = 108,
	DETAILTYPE_StairsTurnLeft = 109,
	DETAILTYPE_StairsTurnLeftLast = 116,
	DETAILTYPE_StairsTurnRight = 117,
	DETAILTYPE_StairsTurnRightLast = 124,
	DETAILTYPE_StairsUTurnLeft = 125,
	DETAILTYPE_StairsUTurnLeftLast = 132,
	DETAILTYPE_StairsUTurnRight = 133,
	DETAILTYPE_StairsUTurnRightLast = 140,
	DETAILTYPE_TroopStation = 141,
	DETAILTYPE_LightPole = 142,
	DETAILTYPE_Count = 143,
	DETAILTYPE_FirstStairs = DETAILTYPE_StairsStraight,
	DETAILTYPE_LastStairs = DETAILTYPE_StairsUTurnRightLast
};

const int ContrailEmittersMax = 5;

enum INDUSTRY
{
	INDUSTRY_DesignStudio = 3,
	INDUSTRY_MilitaryFlag = 10,
	INDUSTRY_House = 20,
	INDUSTRY_Park = 114,
	INDUSTRY_StarFleetAcademy = 139
};

const RoomTypeInfo* RoomTypeInfoOf(int type);
const DetailTypeInfo* DetailTypeInfoOf(int type);

const char* RoomTypeBuildingName(int type);
const char* RoomTypeBuildingDesc(int type);
const char* DetailTypeBuildingName(int type);
const char* DetailTypeBuildingDesc(int type);

struct BuildingIndustryInfo
{
	int			id;
	const char*	name;
	int			buildRadius;
	int			stackLimit;
	int			hasProcess;
};
int BuildingIndustryCount();
const BuildingIndustryInfo& BuildingIndustryAt(int index);
const BuildingIndustryInfo* BuildingIndustryInfoOf(int industry);
bool BuildingIndustryHasDesigns(int industry);

}

#endif
