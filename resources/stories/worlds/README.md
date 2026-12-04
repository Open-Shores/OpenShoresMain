# Custom worlds

`custom_worlds.json` turns individual planets and moons into hand-made worlds. The server and the game client both read it,
because it is compiled into the AuStoryRes library. After editing it (or adding a heightmap), rebuild the server **and** the
client and ship both.

## When it applies

- Only when a system is generated for the first time, that is, when someone first enters it. Worlds that already exist are
  never changed.
- System scans and the star map use the same file, so they show the custom world too.
- Home-world systems and ringworld systems are not customised.
- Gas giants, asteroid belts and ringworlds can't be customised. Planets, titans and moons can.

## Naming a world

Use the parts of the world's default in-game name. For `LSC'ABB'TJ'c Alpha IV b`:

| Field    | Value          | Notes                                                                  |
|----------|----------------|------------------------------------------------------------------------|
| `system` | `LSC'ABB'TJ'c` | The catalog name. It still works if players rename the system.         |
| `star`   | `Alpha`        | `Alpha`, `Beta` or `Gamma`. Leave it out for Alpha or single-star systems. |
| `planet` | `IV`           | Roman numeral or number, or `habitable` for the system's habitable world (see below). |
| `moon`   | `b`            | Leave it out for the planet itself.                                    |

`"planet": "habitable"` picks the world the game would choose for colonists in that system. If there is none, it takes the
rocky planet nearest the habitable zone and moves it into the zone, so it gets Earth-like temperatures. Use it when you don't
know the system's layout yet. Only a system with no rocky planets at all is left unchanged.

## Everything you can set (all optional except system and planet)

```json
{
	"worlds": [
		{
			"system": "LSC'ABB'TJ'c", "star": "Alpha", "planet": "IV",
			"name": "Verdance",
			"seed": 12345,
			"radiusKm": 6400,
			"atmosphere": { "density": 60, "type": "Standard" },
			"water": 55,
			"style": "Continental",
			"randomFeatures": true,
			"features": [
				{ "type": "landform", "kind": "GreatCrater", "lat": 20, "lon": -40, "scale": 1.5 },
				{ "type": "landform", "kind": "WorldRift", "lat": -5, "lon": 100, "angleDeg": 30 },
				{ "type": "crater", "lat": 10, "lon": 10, "radiusKm": 0.25, "heightM": 60, "floorM": -80 },
				{ "type": "mesa", "lat": 35, "lon": 60, "radiusKm": 0.08, "floorM": 150 },
				{ "type": "volcano", "lat": -30, "lon": -120, "radiusKm": 0.2, "heightM": 300 },
				{ "type": "vent", "lat": -31, "lon": -118, "radiusKm": 0.02, "heightM": 30 },
				{ "type": "valley", "lat": 5, "lon": 0, "toLat": 12, "toLon": 15, "widthKm": 0.04, "floorM": 20 }
			],
			"heightmap": { "file": "verdance.png", "lowM": -600, "highM": 500, "detail": 0.15 }
		}
	]
}
```

| Key | Meaning |
|---|---|
| `name` | The world's name instead of the default one. |
| `seed` | Any number; a different seed gives a different terrain. Without one, a fixed seed comes from the name fields. |
| `radiusKm` | Radius in km, in steps of 100. Earth-like is about 6,400. Moons are under 3,000. |
| `atmosphere.density` | 0 to 100. |
| `atmosphere.type` | `Standard`, `Tainted`, `Exotic`, `Corrosive` or `Insidious`. |
| `water` | Percentage of the surface covered by water, 0 to 100. |
| `style` | Terrain style: `Rolling`, `Ridged`, `Mesa`, `Archipelago`, `Continental` or `Canyon`. |
| `randomFeatures` | `false` leaves out the randomly placed landforms, so only your own appear. |
| `features` | Your landforms (see below). Latitude and longitude are in degrees; north and east are positive. |
| `heightmap` | A painted heightmap (see below). |

### Features

**Scale:** worlds are about 1000 times smaller in game than their nominal size. `"radiusKm": 6400` (Earth-sized) makes a
world 6,400 m in radius, so feature sizes and heights are in-game kilometres and meters: a crater with `"radiusKm": 0.25`
is 500 m across, which on that world looks like a 500 km crater on Earth.

| `type` | Fields |
|---|---|
| `landform` | `kind` (see the list below). `scale` multiplies its width (default 1). `angleDeg` turns long landforms, with east = 0 and north = 90. |
| `crater` | `radiusKm`, `heightM` (rim height), `floorM` (floor altitude). |
| `mesa` | `radiusKm`, `floorM` (top altitude). |
| `volcano` / `vent` | `radiusKm`, `heightM` (rise). |
| `valley` | From `lat`/`lon` to `toLat`/`toLon`, plus `widthKm` and `floorM` (start altitude). |

**Landform kinds:**
- **Normal:** CraterChain, Basin, Rille, Scarp, RayCrater, CalderaLake, ShieldVolcano, LavaChannel, CollapsePits, Lake, Atoll, Fjord, Delta, Sinkholes, Escarpment, DuneField, SaltFlat, Buttes, DryCanyon, GlacialValley, IceSheet, Cryovolcano, CrevasseField.
- **Wonders:** GreatCrater, WorldRift, TitanCaldera, StoneForest, ImpactTrain, InlandSea, RingMountains, DuneSea, GlacierThrone, ShatteredPlateau, SpiralMesa, BullseyeDome, ThousandLakes, Fjordland, ArchipelagoCrown, SkySteps, BlackGlassPlain, TheScar, TwinPeaks, SunkenForest, CraterGarden, CinderConeField, IceLabyrinth, CanyonDelta, ChasmPit, MountainWall, StairFallsGorge, PetrifiedGrove, StarfallField.

### Heightmaps

- **Format:** a greyscale PNG (16-bit is best), covering the whole planet like a world map. The left edge is longitude -180, the right edge +180, the top is the north pole and the bottom is the south pole. A 2:1 size such as 8192 × 4096 works well.
- **Altitude:** black is `lowM`, white is `highM`, in in-game meters. Sea level is 0, so anything painted below 0 m is sea.
  Worlds are small in game: an Earth-sized world is 6,400 m in radius, its tree line is about 450 m and its normal peaks
  about 500 m. Keep `highM` near 500 and `lowM` near -600 for an Earth-like look (the defaults).
- **Detail:** the normal terrain is added on top at `detail` strength (0 to 1, default 0.15), so the ground isn't smooth up close.
- **Resolution:** a pixel covers several kilometres, so paint continents, coasts, ranges and big valleys. Use features for anything smaller.
- **Adding the file:**
  1. Put the PNG in `heightmaps/`.
  2. Add a line for it to `resources/stories/AuStoryRes.qrc` inside `<qresource prefix="/worlds">`:
     `<file alias="heightmaps/verdance.png">worlds/heightmaps/verdance.png</file>`

## Checking

The server logs `custom worlds: applied <key> to world <id> ...` when it uses an entry. It also logs a warning for any
entry or field it can't read.
