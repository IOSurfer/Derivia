export type Vec = [number, number, number];
export const stacks = ["crust", "mantle", "melt", "fluid"] as const;
export type Stack = (typeof stacks)[number];
export type Material = { kg: Vec; elements_kg?: number[] };
export type Layer = Material & {
  sourceParcel?: number;
  origin: number;
  time_myr: number;
};
export type Parcel = Record<Stack, Layer[]> & {
  plate: number;
  normal: Vec;
  field_nT: Vec;
};
export type Movement = Material & {
  id: number;
  parent: number;
  from: number;
  to: number;
  source: Stack;
  destination: Stack;
  time_myr: number;
  source_myr: number;
  process: string;
  target_cell?: number;
  speed_cm_yr: number;
};
export interface Snapshot {
  format: string;
  elapsed_myr: number;
  configuration: {
    rings?: number;
    mesh_level?: number;
    radius_km: number;
    seed: number;
    step_myr: number;
    steps: number;
  };
  mesh?: {
    type: string;
    overlaps?: [number, number, number][][];
    centers: Vec[];
    solid_angles: number[];
    edges: [number, number, Vec, Vec][];
  };
  omega_rad_myr: Vec[];
  element_order: string[];
  elements: Record<
    string,
    {
      fractions: Vec;
      known: Vec;
      initial_kg: number;
      final_kg: number;
      coverage: number;
    }
  >;
  parcels: Parcel[];
  events: Movement[];
  eras?: {
    planet: {
      obliquity_deg: number;
      solar_constant_w_m2: number;
      moon_period_days: number;
      tidal_factor: number;
      regime_state: string;
    };
    biosphere: {
      elapsed_kyr: number;
      regime_state: string;
      cells: {
        biome_id: string;
        biome_name: string;
        mean_temp_c: number;
        mean_precip_m_yr: number;
        npp: number;
        biomass: number;
        soil_depth_m: number;
        vegetation_cover: number;
      }[];
      events: {
        time_kyr: number;
        cell: number;
        type: string;
        summary: string;
      }[];
      custom_events: {
        rule_id: string;
        era: string;
        category: string;
        time: number;
        cell: number;
        faction_id: number;
        summary: string;
      }[];
      final_year?: {
        month_of_year: number;
        solar_declination_deg: number;
        orbital_radius_au: number;
        orbital_angle_rad: number;
        moon_phase_rad: number;
        tidal_factor: number;
        itcz_shift_deg: number;
        mean_temp_c: number;
        mean_precip_m_yr: number;
        mean_soil_moisture: number;
        mean_land_soil_moisture?: number;
        global_runoff_m3_s: number;
        global_npp: number;
        economic_balance: number;
        temp_c: number[];
        precip_m_yr: number[];
        soil_moisture: number[];
        runoff_m3_s: number[];
        vertical_wind_m_s: number[];
        wind_scale: number[];
        ocean_current_scale: number[];
        wind_east_m_s?: number[];
        wind_north_m_s?: number[];
        ocean_east_m_s?: number[];
        ocean_north_m_s?: number[];
        harvest: number[];
      }[];
    };
    civilization: {
      elapsed_years: number;
      settled_land_fraction: number;
      factions: {
        id: number;
        name: string;
        archetype_id: string;
        era_id: string;
        scale_id?: string;
        capital_cell: number;
        population: number;
        treasury: number;
        culture: number;
        explored_count?: number;
        discovered_techs?: string[];
      }[];
      diplomacy: string[][];
      owner_faction: number[];
      wildness_index?: number[];
      civilization_index?: number[];
      settlements: {
        id: number;
        cell: number;
        faction_id: number;
        tier: number;
        name: string;
      }[];
      roads: {
        from_cell: number;
        to_cell: number;
        faction_id: number;
        maritime: boolean;
        traffic: number;
      }[];
      artifact_field: { cell: number; density: number }[];
      events: {
        year: number;
        faction_id: number;
        cell: number;
        type: string;
        summary: string;
      }[];
      discoveries?: {
        year: number;
        faction_id: number;
        cell: number;
        category: string;
        summary: string;
      }[];
      history?: {
        year: number;
        step_index: number;
        settled_land_fraction: number;
        owner_faction: number[];
        faction_scales: string[];
        faction_eras: string[];
        faction_populations: number[];
        settlement_count: number;
        road_count: number;
      }[];
      custom_events: {
        rule_id: string;
        era: string;
        category: string;
        time: number;
        cell: number;
        faction_id: number;
        summary: string;
      }[];
      final_year?: {
        month_of_year: number;
        solar_declination_deg: number;
        orbital_radius_au: number;
        orbital_angle_rad: number;
        moon_phase_rad: number;
        tidal_factor: number;
        itcz_shift_deg: number;
        mean_temp_c: number;
        mean_precip_m_yr: number;
        mean_soil_moisture: number;
        mean_land_soil_moisture?: number;
        global_runoff_m3_s: number;
        global_npp: number;
        economic_balance: number;
        temp_c: number[];
        precip_m_yr: number[];
        soil_moisture: number[];
        runoff_m3_s: number[];
        vertical_wind_m_s: number[];
        wind_scale: number[];
        ocean_current_scale: number[];
        wind_east_m_s?: number[];
        wind_north_m_s?: number[];
        ocean_east_m_s?: number[];
        ocean_north_m_s?: number[];
        harvest: number[];
      }[];
    };
    equilibrium: {
      months_simulated: number;
      is_bounded_stable: boolean;
      max_year_to_year_temp_drift_c: number;
      mean_economic_balance: number;
      monthly: {
        month: number;
        mean_temp_c: number;
        mean_precip_m_yr: number;
        mean_soil_moisture: number;
        mean_land_soil_moisture?: number;
        global_npp: number;
        economic_balance: number;
        temp_drift_c: number;
      }[];
      events: { month: number; cell: number; type: string; summary: string }[];
      custom_events: {
        rule_id: string;
        era: string;
        category: string;
        time: number;
        cell: number;
        faction_id: number;
        summary: string;
      }[];
      final_year?: {
        month_of_year: number;
        solar_declination_deg: number;
        orbital_radius_au: number;
        orbital_angle_rad: number;
        moon_phase_rad: number;
        tidal_factor: number;
        itcz_shift_deg: number;
        mean_temp_c: number;
        mean_precip_m_yr: number;
        mean_soil_moisture: number;
        mean_land_soil_moisture?: number;
        global_runoff_m3_s: number;
        global_npp: number;
        economic_balance: number;
        temp_c: number[];
        precip_m_yr: number[];
        soil_moisture: number[];
        runoff_m3_s: number[];
        vertical_wind_m_s: number[];
        wind_scale: number[];
        ocean_current_scale: number[];
        wind_east_m_s?: number[];
        wind_north_m_s?: number[];
        ocean_east_m_s?: number[];
        ocean_north_m_s?: number[];
        harvest: number[];
        surface_pressure_hpa?: number[];
        snow_depth_m?: number[];
        snowline_elev_m?: number[];
        groundwater_m?: number[];
        baseflow_m3_s?: number[];
        lake_depth_m?: number[];
      }[];
    };
  };
  chunk_store?: {
    directory: string;
    chunk_count: number;
    total_bytes: number;
    delta_count: number;
    resolution: number;
  };
}
export type LocalStratum = {
  layer: Layer;
  parcel: number;
  plate: number;
  thicknessKm: number;
  topDepthKm: number;
  bottomDepthKm: number;
};
export type LocalSubcell = {
  eastIndex: number;
  northIndex: number;
  eastKm: number;
  northKm: number;
  polygonKm: [number, number][];
  areaM2: number;
  dominantParcel: number;
  dominantPlate: number;
  plateBoundary: boolean;
  thicknessKm: number;
  surfaceKm: number;
  parcel: Parcel;
  strata: LocalStratum[];
};
export type LocalCellView = {
  cell: number;
  resolution: number;
  areaM2: number;
  minSurfaceKm: number;
  maxSurfaceKm: number;
  subcells: LocalSubcell[];
};
export type LocalLandscapeOptions = {
  steps: number;
  dtMyr: number;
  diffusivityKm2Myr: number;
  streamPowerMyr: number;
  incisionCapMetersMyr: number;
  upliftMetersMyr: number;
  precipitationMetersYr: number;
  seaLevelMeters: number;
  erodibility: Vec;
};
export type LocalSubcellMetric = {
  baseElevationKm: number;
  drainageAreaM2: number;
  netElevationChangeKm: number;
  netThicknessChangeKm: number;
  downstreamIndex: number;
  newlyExposedOutcrop: boolean;
};
export type LocalLandscapeView = {
  chunk: LocalCellView;
  metrics: LocalSubcellMetric[];
  elapsedMyr: number;
  totalTransportedKg: number;
  exposedOutcropCount: number;
};
export type CellSurfaceView = {
  airLoadedElevationMeters: number;
  elevationMeters: number;
  waterDepthMeters: number;
  thermalSubsidenceMeters: number;
  crustalAgeMyr: number;
  oceanFraction: number;
  radiativeTempC: number;
  temperatureC: number;
  temperatureAnomalyC: number;
  surfaceWindMS: Vec;
  upperWindMS: Vec;
  verticalWindMS: number;
  oceanStreamfunction: number;
  oceanCurrentMS: Vec;
  precipitationMetersYr: number;
  iceThicknessMeters: number;
  filledElevationMeters: number;
  lakeDepthMeters: number;
  downstreamCell: number;
  drainageAreaM2: number;
  dischargeM3S: number;
};
export type DrillCoreInterval = {
  topDepthMeters: number;
  bottomDepthMeters: number;
  temperatureC: number;
  pressureGPa: number;
  facies:
    | "Unmetamorphosed"
    | "Zeolite"
    | "Greenschist"
    | "Amphibolite"
    | "Granulite"
    | "Blueschist"
    | "Eclogite";
  lithology:
    | "SedimentaryFelsic"
    | "Granitic"
    | "MetamorphicGneiss"
    | "Basaltic"
    | "Gabbroic"
    | "HydrothermalVeinRock";
  deposit:
    | "UnenrichedHost"
    | "PorphyryCu"
    | "HydrothermalVein"
    | "MagmaticNiCu"
    | "PegmatiteRareMetal"
    | "PlacerConcentration";
  enrichmentFactor: number;
  rockName: string;
  minerals: string[];
  depositName: string;
  oreMinerals: string[];
};
export type LowPolyVertex = {
  eastMeters: number;
  northMeters: number;
  elevationMeters: number;
  boundary: boolean;
};
export type LowPolyTriangle = {
  v0: number;
  v1: number;
  v2: number;
  normal: Vec;
  slopeRadians: number;
  rockName: string;
  lithology: DrillCoreInterval["lithology"];
  facies: DrillCoreInterval["facies"];
  deposit: DrillCoreInterval["deposit"];
  depositName: string;
  biomeId: number;
  soilDepthMeters: number;
  isWater: boolean;
  isIce: boolean;
  isOutcrop: boolean;
  isPlateBoundary: boolean;
  isRiver: boolean;
  isWaterfall: boolean;
  isAlluvialFan: boolean;
  isCoastalCliff: boolean;
  isBeach: boolean;
};
export type LowPolyTerrainView = {
  cell: number;
  resolution: number;
  minElevationMeters: number;
  maxElevationMeters: number;
  meanSlopeRadians: number;
  dominantRock: string;
  riverCount: number;
  coastalCount: number;
  vertices: LowPolyVertex[];
  triangles: LowPolyTriangle[];
};
export type SeasonalMonthView = {
  monthOfYear: number;
  solarDeclinationDeg: number;
  orbitalRadiusAU: number;
  orbitalAngleRad: number;
  moonPhaseRad: number;
  tidalFactor: number;
  itczShiftDeg: number;
  meanTempC: number;
  meanPrecipMYr: number;
  meanSoilMoisture: number;
  meanLandSoilMoisture?: number;
  globalRunoffM3S: number;
  globalNpp: number;
  economicBalance: number;
  tempC: Float64Array;
  precipMYr: Float64Array;
  soilMoisture: Float64Array;
  runoffM3S: Float64Array;
  verticalWindMS: Float64Array;
  windScale: Float64Array;
  oceanCurrentScale: Float64Array;
  windEastMS?: Float64Array;
  windNorthMS?: Float64Array;
  oceanEastMS?: Float64Array;
  oceanNorthMS?: Float64Array;
  harvest: Float64Array;
  surfacePressureHPa?: Float64Array;
  snowDepthM?: Float64Array;
  snowlineElevM?: Float64Array;
  groundwaterM?: Float64Array;
  baseflowM3S?: Float64Array;
  lakeDepthM?: Float64Array;
};
export type PlanetaryErasView = {
  source: "cpp" | "preview";
  biomeIds: Int32Array;
  biomeKeys: string[];
  biomeNames: string[];
  nppKgCM2Yr: Float64Array;
  biomassKgCM2: Float64Array;
  soilDepthMeters: Float64Array;
  ownerFaction: Int32Array;
  wildnessIndex: Float64Array;
  civilizationIndex: Float64Array;
  factionNames: string[];
  planet: {
    obliquityDeg: number;
    solarConstantWM2: number;
    tidalFactor: number;
    regimeState: string;
  };
  factions: {
    id: number;
    name: string;
    archetypeId: string;
    eraId: string;
    scaleId?: string;
    capitalCell: number;
    population: number;
    treasury: number;
    culture: number;
    exploredCount?: number;
    discoveredTechs?: string[];
  }[];
  diplomacy: string[][];
  equilibriumMonthly: {
    month: number;
    meanTempC: number;
    meanPrecipMYr: number;
    meanSoilMoisture: number;
    meanLandSoilMoisture?: number;
    globalNpp: number;
    economicBalance: number;
  }[];
  finalYear: SeasonalMonthView[];
  eraEvents: {
    era: string;
    category: string;
    timeLabel: string;
    cell: number;
    summary: string;
  }[];
  discoveries: {
    year: number;
    factionId: number;
    cell: number;
    category: string;
    summary: string;
  }[];
  civHistory: {
    year: number;
    stepIndex: number;
    settledLandFraction: number;
    ownerFaction: Int32Array;
    factionScales: string[];
    factionEras: string[];
    factionPopulations: number[];
    settlementCount: number;
    roadCount: number;
  }[];
  chunkStore?: {
    directory: string;
    chunkCount: number;
    totalBytes: number;
    deltaCount: number;
    resolution: number;
  };
  settlements: {
    id: number;
    cell: number;
    factionId: number;
    tier: number;
    site: [number, number];
  }[];
  roads: { a: [number, number]; b: [number, number] }[];
  artifactDensity: Float64Array;
  settledLandFraction: number;
  distinctBiomes: number;
  monthsSimulated: number;
  isBoundedStable: boolean;
  maxYearDriftC: number;
  meanEconBalance: number;
};
export type SubsurfaceVolumeView = {
  cell: number;
  caveChamberCount: number;
  oreBodyCount: number;
  vertices: {
    eastMeters: number;
    northMeters: number;
    elevationMeters: number;
  }[];
  triangles: {
    v0: number;
    v1: number;
    v2: number;
    normal: Vec;
    isCave: boolean;
  }[];
};
export type PlanetarySurfaceView = {
  timeMyr: number;
  seaLevelMeters: number;
  oceanVolumeM3: number;
  iceVolumeM3: number;
  landFraction: number;
  meanLandElevationMeters: number;
  meanOceanDepthMeters: number;
  meanPrecipitationMetersYr: number;
  continentalModeMeters: number;
  oceanicModeMeters: number;
  bimodalSeparationMeters: number;
  cells: CellSurfaceView[];
};
export const dot = (v: Vec, w: Vec) => v[0] * w[0] + v[1] * w[1] + v[2] * w[2];
export const sum = (v: Vec) => v[0] + v[1] + v[2];
export function add(a: Vec, b: Vec): Vec {
  return [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
}
function cross(a: Vec, b: Vec): Vec {
  return [
    a[1] * b[2] - a[2] * b[1],
    a[2] * b[0] - a[0] * b[2],
    a[0] * b[1] - a[1] * b[0],
  ];
}
function normalize(v: Vec): Vec {
  const len = Math.hypot(...v);
  return len > 0 ? [v[0] / len, v[1] / len, v[2] / len] : [0, 0, 0];
}
export function localFrame(direction: Vec) {
  const up = normalize(direction);
  const rawEast: Vec = [-up[1], up[0], 0];
  const east =
    Math.hypot(...rawEast) > 1e-12 ? normalize(rawEast) : ([0, 1, 0] as Vec);
  const north = normalize(cross(up, east));
  return { east, north, up };
}
function tangentOffset(
  frame: { east: Vec; north: Vec; up: Vec },
  direction: Vec,
  scale = 1,
): [number, number] {
  const denom = dot(direction, frame.up);
  return [
    (scale * dot(direction, frame.east)) / denom,
    (scale * dot(direction, frame.north)) / denom,
  ];
}
function deduplicate(poly: Vec[]) {
  const out: Vec[] = [];
  for (const v of poly) {
    const prev = out.at(-1);
    if (
      !prev ||
      (v[0] - prev[0]) ** 2 + (v[1] - prev[1]) ** 2 + (v[2] - prev[2]) ** 2 >
        1e-24
    )
      out.push(v);
  }
  while (out.length >= 2) {
    const a = out[0],
      b = out.at(-1)!;
    if ((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2 > 1e-24)
      break;
    out.pop();
  }
  return out;
}
function clipPolygon(poly: Vec[], normal: Vec) {
  if (!poly.length) return [];
  const out: Vec[] = [];
  let a = poly.at(-1)!;
  let x = dot(a, normal);
  for (const b of poly) {
    const y = dot(b, normal);
    if ((x < 0 && y > 0) || (x > 0 && y < 0)) {
      const s = Math.abs(y),
        t = Math.abs(x);
      out.push(
        normalize([
          s * a[0] + t * b[0],
          s * a[1] + t * b[1],
          s * a[2] + t * b[2],
        ]),
      );
    }
    if (y >= 0) out.push(b);
    a = b;
    x = y;
  }
  return deduplicate(out);
}
function triangleArea(a: Vec, b: Vec, c: Vec) {
  const ab: Vec = [b[0] - a[0], b[1] - a[1], b[2] - a[2]];
  const ac: Vec = [c[0] - a[0], c[1] - a[1], c[2] - a[2]];
  return (
    2 *
    Math.atan2(
      Math.abs(dot(a, cross(ab, ac))),
      1 + dot(a, b) + dot(b, c) + dot(c, a),
    )
  );
}
function polygonArea(poly: Vec[]) {
  let area = 0;
  for (let i = 2; i < poly.length; i++)
    area += triangleArea(poly[0], poly[i - 1], poly[i]);
  return area;
}
function polygonCentroid(poly: Vec[]) {
  let accum: Vec = [0, 0, 0];
  for (let i = 2; i < poly.length; i++) {
    const w = triangleArea(poly[0], poly[i - 1], poly[i]);
    const tri = normalize(add(add(poly[0], poly[i - 1]), poly[i]));
    accum = [
      accum[0] + w * tri[0],
      accum[1] + w * tri[1],
      accum[2] + w * tri[2],
    ];
  }
  if (dot(accum, accum) <= 1e-30) for (const v of poly) accum = add(accum, v);
  return normalize(accum);
}
export function center(id: number, rings: number): Vec {
  const width = 2 * rings,
    z = 1 - (2 * (Math.floor(id / width) + 0.5)) / rings,
    r = Math.sqrt(1 - z * z),
    lon = 2 * Math.PI * (((id % width) + 0.5) / width - 0.5);
  return [r * Math.cos(lon), r * Math.sin(lon), z];
}
function rotate(p: Vec, omega: Vec, dt: number): Vec {
  const speed = Math.hypot(...omega);
  if (speed === 0) return p;
  const [x, y, z] = omega,
    c = Math.cos(dt * speed),
    s = Math.sin(dt * speed) / speed,
    t = (dot(omega, p) * (1 - c)) / (speed * speed);
  return [
    p[0] * c + (y * p[2] - z * p[1]) * s + x * t,
    p[1] * c + (z * p[0] - x * p[2]) * s + y * t,
    p[2] * c + (x * p[1] - y * p[0]) * s + z * t,
  ];
}
export function coordinates([x, y, z]: Vec): [number, number] {
  return [
    (Math.atan2(y, x) * 180) / Math.PI,
    (Math.atan2(z, Math.hypot(x, y)) * 180) / Math.PI,
  ];
}
function valid(condition: unknown, reason: string): asserts condition {
  if (!condition) throw Error(reason);
}
const vector = (v: number[], n = 3) =>
  Array.isArray(v) && v.length === n && v.every(Number.isFinite);
export class Run {
  data: Snapshot;
  areas: number[];
  byId = new Map<number, Movement>();
  activity: Movement[][];
  byStep: Movement[][];
  private cachedSurface?: PlanetarySurfaceView;
  private cachedEras?: PlanetaryErasView;
  constructor(data: Snapshot) {
    valid(
      data?.format === "derivia.crust.v2" ||
        data?.format === "derivia.crust.v3",
      "Open a v2 or v3 crust snapshot from DeriviaSim.",
    );
    const { rings, steps, step_myr, radius_km } = data.configuration;
    const count = data.parcels.length;
    const scale = (radius_km * 1000) ** 2;
    if (data.format === "derivia.crust.v2") {
      valid(
        !data.mesh &&
          rings !== undefined &&
          Number.isInteger(rings) &&
          rings >= 2 &&
          rings <= 256 &&
          count === 2 * rings * rings,
        "Invalid ring grid.",
      );
      this.areas = Array(count).fill((4 * Math.PI * scale) / count);
    } else {
      const level = data.configuration.mesh_level,
        mesh = data.mesh;
      const unit = (p: Vec) => vector(p) && Math.abs(dot(p, p) - 1) < 1e-10;
      valid(
        mesh?.type === "icosphere-voronoi" &&
          level !== undefined &&
          Number.isInteger(level) &&
          level >= 0 &&
          level <= 7 &&
          count === 10 * 4 ** level + 2 &&
          mesh.centers.length === count &&
          mesh.centers.every(unit) &&
          vector(mesh.solid_angles, count) &&
          mesh.solid_angles.every((x) => x > 0) &&
          Math.abs(mesh.solid_angles.reduce((a, b) => a + b, 0) - 4 * Math.PI) <
            1e-9 &&
          mesh.edges.length === 3 * count - 6,
        "Invalid spherical mesh.",
      );
      const seen = new Set<number>();
      const degree = new Uint8Array(count);
      for (const [a, b, u, v] of mesh.edges) {
        const key = a * count + b;
        valid(
          Number.isInteger(a) &&
            Number.isInteger(b) &&
            a >= 0 &&
            a < b &&
            b < count &&
            !seen.has(key) &&
            unit(u) &&
            unit(v) &&
            dot(u, v) < 1 &&
            ++degree[a] <= 6 &&
            ++degree[b] <= 6,
          "Invalid shared edge.",
        );
        seen.add(key);
      }
      valid(
        degree.every((n) => n >= 5),
        "Incomplete cell boundary.",
      );
      if (mesh.overlaps !== undefined) {
        valid(
          Array.isArray(mesh.overlaps) && mesh.overlaps.length === count,
          "Invalid overlap count.",
        );
        const sums = new Float64Array(count),
          areas = new Float64Array(count);
        mesh.overlaps.forEach((row, i) => {
          let area = 0;
          const sources = new Set<number>();
          for (const [j, a, w] of row) {
            valid(
              Number.isInteger(j) &&
                j >= 0 &&
                j < count &&
                !sources.has(j) &&
                Number.isFinite(a) &&
                a > 0 &&
                Number.isFinite(w) &&
                w > 0 &&
                w <= 1,
              "Invalid overlap.",
            );
            sources.add(j);
            area += a;
            sums[j] += w;
            areas[j] += a;
          }
          valid(
            Math.abs(area / mesh.solid_angles[i] - 1) < 1e-9,
            "Incomplete cell coverage.",
          );
        });
        valid(
          sums.every((x) => Math.abs(x - 1) < 1e-10) &&
            mesh.overlaps.every((row) =>
              row.every(([j, a, w]) => Math.abs(w - a / areas[j]) < 1e-12),
            ),
          "Nonconservative weights.",
        );
      }
      this.areas = mesh.solid_angles.map((x) => x * scale);
    }
    valid(
      Number.isInteger(steps) &&
        steps >= 0 &&
        steps <= 10000 &&
        step_myr > 0 &&
        Number.isFinite(step_myr) &&
        Number.isFinite(radius_km) &&
        radius_km > 0 &&
        Math.abs(data.elapsed_myr - steps * step_myr) < 1e-6,
      "Invalid grid or clock.",
    );
    this.data = data;

    this.activity = Array.from({ length: count }, () => []);
    this.byStep = Array.from({ length: steps + 1 }, () => []);
    const names = data.element_order;
    valid(
      names.length > 0 &&
        new Set(names).size === names.length &&
        names.every(
          (n) =>
            /^[A-Z][a-z]?$/.test(n) &&
            vector(data.elements[n]?.fractions) &&
            vector(data.elements[n]?.known),
        ),
      "Invalid element table.",
    );
    for (const name of names) {
      const entry = data.elements[name];
      valid(
        [entry.initial_kg, entry.final_kg, entry.coverage].every(
          (v) => Number.isFinite(v) && v >= 0,
        ) && entry.coverage <= 1.00000001,
        "Invalid elemental budget.",
      );
    }
    const check = (m: Material) =>
      valid(
        vector(m.kg) &&
          m.kg.every((v) => v >= 0) &&
          (!m.elements_kg ||
            (vector(m.elements_kg, names.length) &&
              m.elements_kg.every((v) => v >= 0))),
        "Invalid layer inventory.",
      );
    const origins = new Map<number, string>();
    const register = (id: number, loc: string) => {
      valid(
        Number.isSafeInteger(id) &&
          id > 0 &&
          (!origins.has(id) || origins.get(id) === loc),
        "Inconsistent layer origin.",
      );
      origins.set(id, loc);
    };
    data.parcels.forEach((p, i) => {
      valid(
        Number.isInteger(p.plate) &&
          p.plate >= 0 &&
          vector(data.omega_rad_myr[p.plate]) &&
          vector(p.normal) &&
          Math.abs(Math.hypot(...p.normal) - 1) < 1e-6 &&
          vector(p.field_nT),
        "Invalid parcel geometry.",
      );
      for (const r of stacks)
        for (const l of p[r]) {
          check(l);
          valid(
            l.time_myr >= 0 &&
              l.time_myr <= data.elapsed_myr &&
              !origins.has(l.origin),
            "Invalid layer age or duplicate ID.",
          );
          register(l.origin, [i, r, l.time_myr].join("/"));
        }
    });
    let last = 0;
    for (const e of data.events) {
      check(e);
      const step = Math.round(e.time_myr / step_myr);
      valid(
        typeof e.process === "string" &&
          Number.isFinite(e.speed_cm_yr) &&
          Number.isSafeInteger(e.id) &&
          e.id > last &&
          Number.isSafeInteger(e.parent) &&
          e.parent >= 0 &&
          e.parent < e.id &&
          step >= 1 &&
          step <= steps &&
          Math.abs(step * step_myr - e.time_myr) < 1e-6 &&
          [e.from, e.to].every(
            (i) => Number.isInteger(i) && i >= 0 && i < count,
          ) &&
          stacks.includes(e.source) &&
          stacks.includes(e.destination) &&
          /^[a-z_]+$/.test(e.process),
        "Inconsistent event history.",
      );
      if (e.parent) {
        valid(
          e.source_myr >= 0 &&
            e.source_myr < e.time_myr &&
            (!e.source_myr || this.byId.has(e.parent)),
          "Missing parent event.",
        );
        register(e.parent, [e.from, e.source, e.source_myr].join("/"));
        register(e.id, [e.to, e.destination, e.time_myr].join("/"));
      } else
        valid(
          sum(e.kg) === 0 &&
            (e.process === "transform" ||
              (e.process === "relocation" &&
                Number.isInteger(e.target_cell) &&
                e.target_cell! >= 0 &&
                e.target_cell! < count)),
          "Invalid geometry event.",
        );
      last = e.id;
      this.byId.set(e.id, e);
      this.byStep[step].push(e);
      this.activity[e.from].push(e);
      if (e.from !== e.to) this.activity[e.to].push(e);
    }
    for (const p of data.parcels)
      for (const r of stacks)
        for (const l of p[r])
          valid(
            !l.time_myr || this.byId.get(l.origin)?.parent,
            "Missing deposit event.",
          );
  }
  amount(m: Material, index: number) {
    return (
      m.elements_kg?.[index] ??
      dot(m.kg, this.data.elements[this.data.element_order[index]].fractions)
    );
  }
  fixedFrame(): Parcel[] {
    const mesh = this.data.mesh;
    if (!mesh?.overlaps) throw Error("Missing final remap.");
    return mesh.overlaps.map((row, i) => {
      const dominant = row.reduce((a, b) => (b[1] > a[1] ? b : a))[0];
      const cell: Parcel = {
        ...this.data.parcels[dominant],
        normal: mesh.centers[i],
        crust: [],
        mantle: [],
        melt: [],
        fluid: [],
      };
      for (const key of stacks) {
        for (const [sourceParcel, , w] of row) {
          for (const l of this.data.parcels[sourceParcel][key])
            cell[key].push({
              ...l,
              sourceParcel,
              kg: l.kg.map((x) => x * w) as Vec,
              elements_kg: l.elements_kg?.map((x) => x * w),
            });
        }
        cell[key].sort((a, b) => a.origin - b.origin);
      }
      return cell;
    });
  }
  subdivideCell(cell: number, resolution = 4): LocalCellView {
    const mesh = this.data.mesh;
    if (!mesh?.overlaps) throw Error("Missing final remap.");
    valid(
      Number.isInteger(cell) && cell >= 0 && cell < this.data.parcels.length,
      "Invalid cell index.",
    );
    valid(
      Number.isInteger(resolution) && resolution >= 1 && resolution <= 32,
      "Invalid subcell resolution.",
    );
    const frame = localFrame(mesh.centers[cell]);
    const vertices: Vec[] = [];
    for (const [a, b, u, v] of mesh.edges) {
      if (a === cell || b === cell) {
        vertices.push(u, v);
      }
    }
    vertices.sort(
      (p, q) =>
        Math.atan2(dot(frame.north, p), dot(frame.east, p)) -
        Math.atan2(dot(frame.north, q), dot(frame.east, q)),
    );
    const boundary = deduplicate(vertices);
    valid(boundary.length >= 3, "Invalid cell polygon.");
    const pts = boundary.map((v) => tangentOffset(frame, v, 1));
    const minX = Math.min(...pts.map((p) => p[0])),
      maxX = Math.max(...pts.map((p) => p[0])),
      minY = Math.min(...pts.map((p) => p[1])),
      maxY = Math.max(...pts.map((p) => p[1]));
    const cellSolid = mesh.solid_angles[cell];
    const tiles: {
      eastIndex: number;
      northIndex: number;
      center: Vec;
      solidAngle: number;
      boundary: Vec[];
    }[] = [];
    for (let northIndex = 0; northIndex < resolution; northIndex++) {
      const y0 = minY + ((maxY - minY) * northIndex) / resolution,
        y1 = minY + ((maxY - minY) * (northIndex + 1)) / resolution;
      for (let eastIndex = 0; eastIndex < resolution; eastIndex++) {
        let tile = boundary;
        if (resolution > 1) {
          const x0 = minX + ((maxX - minX) * eastIndex) / resolution,
            x1 = minX + ((maxX - minX) * (eastIndex + 1)) / resolution;
          tile = clipPolygon(tile, [
            frame.east[0] - x0 * frame.up[0],
            frame.east[1] - x0 * frame.up[1],
            frame.east[2] - x0 * frame.up[2],
          ]);
          if (tile.length < 3) continue;
          tile = clipPolygon(tile, [
            x1 * frame.up[0] - frame.east[0],
            x1 * frame.up[1] - frame.east[1],
            x1 * frame.up[2] - frame.east[2],
          ]);
          if (tile.length < 3) continue;
          tile = clipPolygon(tile, [
            frame.north[0] - y0 * frame.up[0],
            frame.north[1] - y0 * frame.up[1],
            frame.north[2] - y0 * frame.up[2],
          ]);
          if (tile.length < 3) continue;
          tile = clipPolygon(tile, [
            y1 * frame.up[0] - frame.north[0],
            y1 * frame.up[1] - frame.north[1],
            y1 * frame.up[2] - frame.north[2],
          ]);
          if (tile.length < 3) continue;
        }
        const solidAngle = polygonArea(tile);
        if (solidAngle <= cellSolid * 1e-13) continue;
        tiles.push({
          eastIndex,
          northIndex,
          center: polygonCentroid(tile),
          solidAngle,
          boundary: tile,
        });
      }
    }
    const row = mesh.overlaps[cell];
    const rawAreas = tiles.map(() => new Float64Array(row.length));
    const sourceSums = new Float64Array(row.length);
    for (let m = 0; m < row.length; m++) {
      const j = row[m][0];
      const pj = this.data.parcels[j].normal;
      let bestQ = 0,
        bestArea = -1;
      for (let q = 0; q < tiles.length; q++) {
        let piece = tiles[q].boundary,
          copies = 1;
        for (let other = 0; other < row.length; other++) {
          const k = row[other][0];
          if (j === k) continue;
          const pk = this.data.parcels[k].normal;
          const n: Vec = [pj[0] - pk[0], pj[1] - pk[1], pj[2] - pk[2]];
          if (n[0] === 0 && n[1] === 0 && n[2] === 0) {
            copies++;
            continue;
          }
          piece = clipPolygon(piece, n);
          if (piece.length < 3) break;
        }
        const a = piece.length >= 3 ? polygonArea(piece) / copies : 0;
        if (a > bestArea) {
          bestArea = a;
          bestQ = q;
        }
        if (a > tiles[q].solidAngle * 1e-13) {
          rawAreas[q][m] = a;
          sourceSums[m] += a;
        }
      }
      if (!(sourceSums[m] > 0) && bestArea > 0) {
        rawAreas[bestQ][m] = bestArea;
        sourceSums[m] = bestArea;
      }
    }
    const radiusKm = this.data.configuration.radius_km;
    const scale = (radiusKm * 1000) ** 2;
    let minSurfaceKm = Infinity,
      maxSurfaceKm = -Infinity;
    const subcells: LocalSubcell[] = tiles.map((tile, q) => {
      const overlaps: { parcel: number; area: number; weight: number }[] = [];
      for (let m = 0; m < row.length; m++) {
        const a = rawAreas[q][m];
        if (a > 0)
          overlaps.push({
            parcel: row[m][0],
            area: a,
            weight: row[m][2] * (a / sourceSums[m]),
          });
      }
      const dominant = overlaps.reduce((best, cur) =>
        cur.area > best.area ||
        (cur.area === best.area && cur.parcel < best.parcel)
          ? cur
          : best,
      );
      const dominantParcel = dominant.parcel;
      const dominantPlate = this.data.parcels[dominantParcel].plate;
      const plateBoundary =
        new Set(overlaps.map((ov) => this.data.parcels[ov.parcel].plate)).size >
        1;
      const parcel: Parcel = {
        ...this.data.parcels[dominantParcel],
        normal: tile.center,
        crust: [],
        mantle: [],
        melt: [],
        fluid: [],
      };
      const rawStrata: { layer: Layer; parcel: number; plate: number }[] = [];
      for (const key of stacks) {
        for (const ov of overlaps) {
          const src = this.data.parcels[ov.parcel];
          for (const l of src[key]) {
            const scaled: Layer = {
              ...l,
              sourceParcel: ov.parcel,
              kg: l.kg.map((x) => x * ov.weight) as Vec,
              elements_kg: l.elements_kg?.map((x) => x * ov.weight),
            };
            parcel[key].push(scaled);
            if (key === "crust")
              rawStrata.push({
                layer: scaled,
                parcel: ov.parcel,
                plate: src.plate,
              });
          }
        }
        parcel[key].sort((a, b) => a.origin - b.origin);
      }
      rawStrata.sort((a, b) =>
        a.layer.origin !== b.layer.origin
          ? a.layer.origin - b.layer.origin
          : a.parcel - b.parcel,
      );
      const areaM2 = tile.solidAngle * scale;
      let depthKm = 0;
      const strata: LocalStratum[] = rawStrata.map((s) => ({
        ...s,
        thicknessKm:
          dot(s.layer.kg, [1 / 2700, 1 / 2900, 1 / 3000]) / areaM2 / 1000,
        topDepthKm: 0,
        bottomDepthKm: 0,
      }));
      for (let i = strata.length - 1; i >= 0; i--) {
        strata[i].topDepthKm = depthKm;
        depthKm += strata[i].thicknessKm;
        strata[i].bottomDepthKm = depthKm;
      }
      const surfaceKm = depthKm - 12;
      minSurfaceKm = Math.min(minSurfaceKm, surfaceKm);
      maxSurfaceKm = Math.max(maxSurfaceKm, surfaceKm);
      const [eastKm, northKm] = tangentOffset(frame, tile.center, radiusKm);
      return {
        eastIndex: tile.eastIndex,
        northIndex: tile.northIndex,
        eastKm,
        northKm,
        polygonKm: tile.boundary.map((v) => tangentOffset(frame, v, radiusKm)),
        areaM2,
        dominantParcel,
        dominantPlate,
        plateBoundary,
        thicknessKm: depthKm,
        surfaceKm,
        parcel,
        strata,
      };
    });
    return {
      cell,
      resolution,
      areaM2: this.areas[cell],
      minSurfaceKm,
      maxSurfaceKm,
      subcells,
    };
  }
  trace(id: number) {
    const chain: Movement[] = [];
    while (this.byId.has(id)) {
      const event = this.byId.get(id)!;
      chain.push(event);
      id = event.parent;
    }
    return chain;
  }
  surface(): PlanetarySurfaceView {
    if (this.cachedSurface) return this.cachedSurface;
    const mesh = this.data.mesh;
    if (!mesh?.overlaps) throw Error("Missing final remap.");
    const n = this.data.parcels.length;
    const radiusMeters = this.data.configuration.radius_km * 1000;
    const areaScale = radiusMeters * radiusMeters;
    const mantleDensity = 3330,
      waterDensity = 1030,
      iceDensity = 917;
    const loadFactor = mantleDensity / (mantleDensity - waterDensity);
    const zRef =
      (7000 * (mantleDensity - 3000)) / mantleDensity + 2500 / loadFactor;
    const tauMyr = (95000 * 95000) / (Math.PI * Math.PI * 1e-6 * 3.15576e13);
    const gdh1 = (age: number) => {
      if (age <= 0) return 0;
      let sumSeries = 0;
      for (let k = 0; k < 16; k++) {
        const m = 2 * k + 1;
        sumSeries += Math.exp((-m * m * age) / tauMyr) / (m * m);
      }
      return (
        3151 *
        Math.min(1, Math.max(0, 1 - (8 / (Math.PI * Math.PI)) * sumSeries))
      );
    };
    const area = new Float64Array(n),
      airElev = new Float64Array(n),
      oceanFrac = new Float64Array(n),
      crustalAge = new Float64Array(n),
      thermalSub = new Float64Array(n);
    let totalArea = 0;
    for (let i = 0; i < n; i++) {
      area[i] = mesh.solid_angles[i] * areaScale;
      totalArea += area[i];
      let k0 = 0,
        k1 = 0,
        k2 = 0,
        ageSum = 0;
      for (const [j, , w] of mesh.overlaps[i]) {
        for (const layer of this.data.parcels[j].crust) {
          k0 += layer.kg[0] * w;
          k1 += layer.kg[1] * w;
          k2 += layer.kg[2] * w;
          const m = (layer.kg[0] + layer.kg[1] + layer.kg[2]) * w;
          const age =
            Math.max(0, this.data.elapsed_myr - layer.time_myr) +
            (layer.time_myr === 0 ? 45 : 0);
          ageSum += m * age;
        }
      }
      const totalMass = k0 + k1 + k2;
      const H = (k0 / 2700 + k1 / 2900 + k2 / 3000) / area[i];
      const rhoC = H > 0 ? totalMass / (H * area[i]) : 3000;
      oceanFrac[i] = totalMass > 0 ? k2 / totalMass : 1;
      crustalAge[i] = totalMass > 0 ? ageSum / totalMass : 0;
      thermalSub[i] = oceanFrac[i] * gdh1(crustalAge[i]);
      airElev[i] =
        (H * (mantleDensity - rhoC)) / mantleDensity -
        zRef -
        thermalSub[i] / loadFactor;
    }

    const solveSeaLevel = (targetVol: number) => {
      if (!(targetVol > 0)) return Math.min(...airElev) - 1;
      const order = Array.from({ length: n }, (_, i) => i).sort(
        (a, b) => airElev[a] - airElev[b],
      );
      let submerged = 0,
        cumVol = 0;
      for (let k = 0; k < n; k++) {
        const i = order[k];
        submerged += area[i];
        if (k + 1 < n) {
          const dz = airElev[order[k + 1]] - airElev[i];
          const nextVol = cumVol + loadFactor * submerged * dz;
          if (nextVol >= targetVol)
            return airElev[i] + (targetVol - cumVol) / (loadFactor * submerged);
          cumVol = nextVol;
        }
      }
      return (
        airElev[order[n - 1]] + (targetVol - cumVol) / (loadFactor * submerged)
      );
    };

    const kOmegaRadS = 7.292115e-5;
    const kOmegaScaleMS = 0.02;
    const kGyreDepthMeters = 400;
    const kAirDragFactor = 1.225 * 1.5e-3;
    const sampleAtmosphere = (c: Vec) => {
      const f = localFrame(c);
      const latVal = Math.asin(Math.max(-1, Math.min(1, c[2])));
      const absLat = Math.abs(latVal),
        signLat = latVal >= 0 ? 1 : -1;
      const d30 = Math.PI / 6,
        d60 = Math.PI / 3;
      const jetW = (12 * Math.PI) / 180;
      const polarLat = (56 * Math.PI) / 180;
      let uE = 0,
        uN = 0;
      if (absLat < d30) {
        uE = -10 * Math.cos(3 * absLat);
        uN = -3 * signLat * Math.sin(6 * absLat);
      } else if (absLat < d60) {
        const u = (absLat - d30) / d30;
        uE = 11 * Math.sin(Math.PI * u);
        uN = 2.6 * signLat * Math.sin(Math.PI * u);
      } else {
        const u = (absLat - d60) / d30;
        uE = -6.5 * Math.sin(Math.PI * u);
        uN = -2 * signLat * Math.sin(Math.PI * u);
      }
      const subJet = 34 * Math.exp(-(((absLat - d30) / jetW) ** 2));
      const polarJet = 24 * Math.exp(-(((absLat - polarLat) / jetW) ** 2));
      const uUpperE = subJet + polarJet - 3.5 * Math.cos(3 * absLat);
      const uUpperN = -uN;
      return {
        surfaceWindMS: [
          uE * f.east[0] + uN * f.north[0],
          uE * f.east[1] + uN * f.north[1],
          uE * f.east[2] + uN * f.north[2],
        ] as Vec,
        upperWindMS: [
          uUpperE * f.east[0] + uUpperN * f.north[0],
          uUpperE * f.east[1] + uUpperN * f.north[1],
          uUpperE * f.east[2] + uUpperN * f.north[2],
        ] as Vec,
        verticalRawMS: kOmegaScaleMS * Math.cos(6 * absLat),
      };
    };
    const windStressAt = (c: Vec): Vec => {
      const w = sampleAtmosphere(c).surfaceWindMS;
      const coeff = kAirDragFactor * Math.hypot(...w);
      return [coeff * w[0], coeff * w[1], coeff * w[2]];
    };

    const surfaceWind: Vec[] = new Array(n);
    const upperWind: Vec[] = new Array(n);
    const verticalWind = new Float64Array(n);
    const windCurl = new Float64Array(n);
    let verticalMean = 0;
    for (let i = 0; i < n; i++) {
      const atm = sampleAtmosphere(mesh.centers[i]);
      surfaceWind[i] = atm.surfaceWindMS;
      upperWind[i] = atm.upperWindMS;
      verticalWind[i] = atm.verticalRawMS;
      verticalMean += area[i] * atm.verticalRawMS;
    }
    if (totalArea > 0) {
      verticalMean /= totalArea;
      for (let i = 0; i < n; i++) verticalWind[i] -= verticalMean;
    }

    const adj: { cell: number; width: number; distance: number }[][] =
      Array.from({ length: n }, () => []);
    const neighbors: number[][] = Array.from({ length: n }, () => []);
    const upwind: { from: number; weight: number }[][] = Array.from(
      { length: n },
      () => [],
    );
    const upwindSum = new Float64Array(n);
    for (const [a, b, u, v] of mesh.edges) {
      const cA = mesh.centers[a],
        cB = mesh.centers[b];
      const arc = Math.atan2(Math.hypot(...cross(u, v)), dot(u, v));
      const edgeDist = Math.atan2(Math.hypot(...cross(cA, cB)), dot(cA, cB));
      neighbors[a].push(b);
      neighbors[b].push(a);
      if (edgeDist > 0) {
        adj[a].push({ cell: b, width: arc, distance: edgeDist });
        adj[b].push({ cell: a, width: arc, distance: edgeDist });
      }
      const mid = normalize(add(cA, cB));
      const tau = windStressAt(mid);
      const dVec: Vec = [v[0] - u[0], v[1] - u[1], v[2] - u[2]];
      const orient =
        dot(
          cross(
            [u[0] - cA[0], u[1] - cA[1], u[2] - cA[2]],
            [v[0] - cA[0], v[1] - cA[1], v[2] - cA[2]],
          ),
          cA,
        ) >= 0
          ? 1
          : -1;
      const circ = orient * dot(tau, dVec) * radiusMeters;
      windCurl[a] += circ;
      windCurl[b] -= circ;

      const d = dot(cB, mid);
      const tang = normalize([
        cB[0] - d * mid[0],
        cB[1] - d * mid[1],
        cB[2] - d * mid[2],
      ]);
      const flux =
        dot(sampleAtmosphere(mid).surfaceWindMS, tang) * arc * radiusMeters;
      if (flux > 0) {
        upwind[b].push({ from: a, weight: flux });
        upwindSum[b] += flux;
      } else if (flux < 0) {
        upwind[a].push({ from: b, weight: -flux });
        upwindSum[a] += -flux;
      }
    }
    for (let i = 0; i < n; i++)
      windCurl[i] = area[i] > 0 ? windCurl[i] / area[i] : 0;

    const satQ = (tC: number) => {
      const t = Math.max(-60, Math.min(60, tC));
      return (
        Math.exp((17.67 * t) / (t + 243.5)) / Math.exp((17.67 * 15) / 258.5)
      );
    };
    const lat = mesh.centers.map((c) =>
      Math.asin(Math.max(-1, Math.min(1, c[2]))),
    );
    const elevRelSL = new Float64Array(n),
      waterDepth = new Float64Array(n),
      radTemp = new Float64Array(n),
      tempC = new Float64Array(n),
      tempAnomaly = new Float64Array(n),
      oceanPsi = new Float64Array(n),
      precip = new Float64Array(n),
      ice = new Float64Array(n);
    const oceanCurrent: Vec[] = Array.from({ length: n }, () => [0, 0, 0]);

    const solveOceanGyres = () => {
      oceanPsi.fill(0);
      for (let i = 0; i < n; i++) oceanCurrent[i] = [0, 0, 0];
      let oceanCount = 0;
      for (let i = 0; i < n; i++) if (waterDepth[i] > 0) oceanCount++;
      if (oceanCount === 0) return;

      const deltaS = 0.08;
      const rhsScale =
        -(1e-6 * radiusMeters * radiusMeters) / (2 * kOmegaRadS * waterDensity);
      const rows: { diag: number; rhs: number; off: [number, number][] }[] =
        new Array(n);
      for (let i = 0; i < n; i++) {
        if (waterDepth[i] <= 0) {
          rows[i] = { diag: 1, rhs: 0, off: [] };
          continue;
        }
        const cI = mesh.centers[i];
        const f = localFrame(cI);
        const solidAngle = mesh.solid_angles[i];
        const cosLat = Math.max(0.05, Math.hypot(cI[0], cI[1]));
        let diag = oceanCount === n ? 0.05 : 1e-4;
        let denomX = 0;
        const eastTerms: [number, number][] = [];
        const off = new Map<number, number>();
        for (const nb of adj[i]) {
          const cJ = mesh.centers[nb.cell];
          const dc: Vec = [cJ[0] - cI[0], cJ[1] - cI[1], cJ[2] - cI[2]];
          const dx = dot(dc, f.east);
          const proj = dot(dc, cI);
          const dir: Vec = [
            dc[0] - proj * cI[0],
            dc[1] - proj * cI[1],
            dc[2] - proj * cI[2],
          ];
          const dNorm = Math.hypot(...dir);
          const eComp = dNorm > 0 ? dot(dir, f.east) / dNorm : 0;
          if (eComp > 0 && dx > 0) {
            const w = eComp * nb.width;
            eastTerms.push([nb.cell, w]);
            denomX += w * dx;
          }
          const diffCoeff = (deltaS * nb.width) / (solidAngle * nb.distance);
          diag += diffCoeff;
          if (waterDepth[nb.cell] > 0)
            off.set(nb.cell, (off.get(nb.cell) ?? 0) + diffCoeff);
        }
        if (denomX > 0) {
          for (const [cell, w] of eastTerms) {
            const betaCoeff = cosLat * (w / denomX);
            diag += betaCoeff;
            if (waterDepth[cell] > 0)
              off.set(cell, (off.get(cell) ?? 0) + betaCoeff);
          }
        }
        rows[i] = {
          diag,
          rhs: rhsScale * windCurl[i],
          off: Array.from(off.entries()),
        };
      }

      const omega = 1.3;
      for (let sweep = 0; sweep < 90; sweep++) {
        for (let i = 0; i < n; i++) {
          if (waterDepth[i] <= 0) continue;
          const row = rows[i];
          let acc = row.rhs;
          for (const [j, w] of row.off) acc += w * oceanPsi[j];
          oceanPsi[i] = (1 - omega) * oceanPsi[i] + omega * (acc / row.diag);
        }
      }

      for (let i = 0; i < n; i++) {
        if (waterDepth[i] <= 0) continue;
        const cI = mesh.centers[i];
        const f = localFrame(cI);
        let xx = 0,
          xy = 0,
          yy = 0,
          bx = 0,
          by = 0;
        for (const nb of adj[i]) {
          const cJ = mesh.centers[nb.cell];
          const dc: Vec = [
            (cJ[0] - cI[0]) * radiusMeters,
            (cJ[1] - cI[1]) * radiusMeters,
            (cJ[2] - cI[2]) * radiusMeters,
          ];
          const dx = dot(dc, f.east),
            dy = dot(dc, f.north);
          const dist2 = dx * dx + dy * dy;
          if (!(dist2 > 0)) continue;
          const w = 1 / dist2;
          const dPsi = (oceanPsi[nb.cell] - oceanPsi[i]) * 1e6;
          xx += w * dx * dx;
          xy += w * dx * dy;
          yy += w * dy * dy;
          bx += w * dx * dPsi;
          by += w * dy * dPsi;
        }
        const det = xx * yy - xy * xy;
        if (det > 1e-24 * (xx + yy + 1)) {
          const gx = (yy * bx - xy * by) / det;
          const gy = (xx * by - xy * bx) / det;
          let ux = (-gy * f.east[0] + gx * f.north[0]) / kGyreDepthMeters;
          let uy = (-gy * f.east[1] + gx * f.north[1]) / kGyreDepthMeters;
          let uz = (-gy * f.east[2] + gx * f.north[2]) / kGyreDepthMeters;
          const spd = Math.hypot(ux, uy, uz);
          if (spd > 2.5) {
            ux *= 2.5 / spd;
            uy *= 2.5 / spd;
            uz *= 2.5 / spd;
          }
          oceanCurrent[i] = [ux, uy, uz];
        }
      }
    };

    const updateThermalField = (sl: number) => {
      for (let i = 0; i < n; i++) {
        if (airElev[i] >= sl) {
          waterDepth[i] = 0;
          elevRelSL[i] = airElev[i] - sl;
        } else {
          waterDepth[i] = loadFactor * (sl - airElev[i]);
          elevRelSL[i] = -waterDepth[i];
        }
        const sLat = Math.sin(lat[i]);
        radTemp[i] = 28 - 46 * sLat * sLat - 0.0065 * Math.max(0, elevRelSL[i]);
      }

      solveOceanGyres();

      const kOceanHeat = 0.55;
      const kAtmHeat = 0.45;
      const oceanUpwind: { from: number; weight: number }[][] = Array.from(
        { length: n },
        () => [],
      );
      for (const [a, b, u, v] of mesh.edges) {
        if (waterDepth[a] <= 0 || waterDepth[b] <= 0) continue;
        const cA = mesh.centers[a],
          cB = mesh.centers[b];
        const arc = Math.atan2(Math.hypot(...cross(u, v)), dot(u, v));
        const mid = normalize(add(cA, cB));
        const d = dot(cB, mid);
        const tang = normalize([
          cB[0] - d * mid[0],
          cB[1] - d * mid[1],
          cB[2] - d * mid[2],
        ]);
        const uMid: Vec = [
          0.5 * (oceanCurrent[a][0] + oceanCurrent[b][0]),
          0.5 * (oceanCurrent[a][1] + oceanCurrent[b][1]),
          0.5 * (oceanCurrent[a][2] + oceanCurrent[b][2]),
        ];
        const flux = dot(uMid, tang) * arc * radiusMeters;
        if (flux > 0) oceanUpwind[b].push({ from: a, weight: flux });
        else if (flux < 0) oceanUpwind[a].push({ from: b, weight: -flux });
      }

      let sst = Float64Array.from(radTemp),
        sstNext = new Float64Array(n);
      const kRelaxOcean = 5e-8;
      const diffOcean =
        0.04 * radiusMeters * radiusMeters * kRelaxOcean * kOceanHeat;
      for (let iter = 0; iter < 28; iter++) {
        for (let i = 0; i < n; i++) {
          if (waterDepth[i] <= 0) {
            sstNext[i] = radTemp[i];
            continue;
          }
          const relaxW = kRelaxOcean * area[i];
          let num = relaxW * radTemp[i],
            den = relaxW;
          for (const lk of oceanUpwind[i]) {
            const w = kOceanHeat * lk.weight;
            num += w * sst[lk.from];
            den += w;
          }
          for (const nb of adj[i]) {
            if (waterDepth[nb.cell] <= 0) continue;
            const w = diffOcean * (nb.width / nb.distance);
            num += w * sst[nb.cell];
            den += w;
          }
          sstNext[i] = num / den;
        }
        const tmp = sst;
        sst = sstNext;
        sstNext = tmp;
      }

      let tAir = Float64Array.from(radTemp),
        tNext = new Float64Array(n);
      const kRelaxAtm = 1.5e-6;
      const diffAtm = 0.03 * radiusMeters * radiusMeters * kRelaxAtm * kAtmHeat;
      for (let iter = 0; iter < 28; iter++) {
        for (let i = 0; i < n; i++) {
          const subNorm = Math.max(
            0,
            Math.min(1, -verticalWind[i] / kOmegaScaleMS),
          );
          const adiabatic = 4.0 * subNorm;
          const target =
            (waterDepth[i] > 0
              ? 0.25 * radTemp[i] + 0.75 * sst[i]
              : radTemp[i]) + adiabatic;
          const relaxW = kRelaxAtm * area[i];
          let num = relaxW * target,
            den = relaxW;
          for (const lk of upwind[i]) {
            const w = kAtmHeat * lk.weight;
            num += w * tAir[lk.from];
            den += w;
          }
          for (const nb of adj[i]) {
            const w = diffAtm * (nb.width / nb.distance);
            num += w * tAir[nb.cell];
            den += w;
          }
          tNext[i] = num / den;
        }
        const tmp = tAir;
        tAir = tNext;
        tNext = tmp;
      }
      for (let i = 0; i < n; i++) {
        tempC[i] = tAir[i];
        tempAnomaly[i] = tempC[i] - radTemp[i];
      }
    };

    const evaluateClimate = (sl: number) => {
      updateThermalField(sl);
      let q = new Float64Array(n),
        qNext = new Float64Array(n);
      for (let i = 0; i < n; i++)
        q[i] = satQ(tempC[i]) * (waterDepth[i] > 0 ? 0.85 : 0.45);
      for (let iter = 0; iter < 28; iter++) {
        for (let i = 0; i < n; i++) {
          let qIn = q[i],
            hUp = Math.max(0, elevRelSL[i]);
          if (upwindSum[i] > 0) {
            let wQ = 0,
              wH = 0;
            for (const link of upwind[i]) {
              wQ += link.weight * q[link.from];
              wH += link.weight * Math.max(0, elevRelSL[link.from]);
            }
            qIn = wQ / upwindSum[i];
            hUp = wH / upwindSum[i];
          }
          const qs = satQ(tempC[i]);
          const sub = Math.max(
            0,
            Math.min(1, -verticalWind[i] / kOmegaScaleMS),
          );
          const asc = Math.max(0, Math.min(1, verticalWind[i] / kOmegaScaleMS));
          const vertFactor = Math.max(0.05, 1 - 0.45 * sub + 0.35 * 0.45 * asc);
          if (waterDepth[i] > 0) {
            const recharged = 0.65 * qIn + 0.35 * (0.9 * qs);
            precip[i] =
              1.1 *
              (0.45 * recharged + 0.55 * Math.max(0, recharged - qs)) *
              vertFactor;
            qNext[i] = Math.min(recharged, qs);
          } else {
            const liftKm = Math.max(0, elevRelSL[i] - hUp) / 1000;
            const cond = Math.max(0, qIn - qs) + 1.8 * 0.22 * liftKm * qIn;
            const loss = Math.min(0.85 * qIn, cond + 0.12 * qIn);
            precip[i] = 1.1 * (loss / 0.25) * vertFactor;
            qNext[i] = Math.max(0, qIn - loss);
          }
        }
        const tmp = q;
        q = qNext;
        qNext = tmp;
      }
      let rawIce = 0;
      for (let i = 0; i < n; i++) {
        if (waterDepth[i] === 0 && tempC[i] < -2 && precip[i] > 0) {
          ice[i] = Math.min(
            3000,
            900 * Math.sqrt(Math.max(0, (precip[i] * (-2 - tempC[i])) / 10)),
          );
        } else ice[i] = 0;
        rawIce += area[i] * ice[i];
      }
      return rawIce;
    };

    const targetWater = 2686 * totalArea;
    let seaLevel = solveSeaLevel(targetWater);
    let rawIce = evaluateClimate(seaLevel);
    let iceVolume = 0;
    if (targetWater > 0 && rawIce > 0) {
      let equiv = (rawIce * iceDensity) / waterDensity;
      const maxIce = 0.85 * targetWater;
      let scale = equiv > maxIce ? maxIce / equiv : 1;
      seaLevel = solveSeaLevel(targetWater - equiv * scale);
      rawIce = evaluateClimate(seaLevel);
      equiv = (rawIce * iceDensity) / waterDensity;
      scale = equiv > maxIce ? maxIce / equiv : 1;
      for (let i = 0; i < n; i++) {
        ice[i] *= scale;
        iceVolume += area[i] * ice[i];
      }
      seaLevel = solveSeaLevel(
        Math.max(0, targetWater - (iceVolume * iceDensity) / waterDensity),
      );
      updateThermalField(seaLevel);
    } else ice.fill(0);

    // Barnes (2014) Priority-Flood binary min-heap.
    type Node = { f: number; h: number; id: number };
    const heap: Node[] = [];
    const less = (a: Node, b: Node) =>
      a.f !== b.f ? a.f < b.f : a.h !== b.h ? a.h < b.h : a.id < b.id;
    const push = (node: Node) => {
      let i = heap.length;
      heap.push(node);
      while (i > 0) {
        const p = (i - 1) >> 1;
        if (!less(heap[i], heap[p])) break;
        const tmp = heap[p];
        heap[p] = heap[i];
        heap[i] = tmp;
        i = p;
      }
    };
    const pop = () => {
      const top = heap[0],
        last = heap.pop()!;
      if (heap.length) {
        heap[0] = last;
        let i = 0;
        for (;;) {
          const l = 2 * i + 1,
            r = l + 1;
          let best = i;
          if (l < heap.length && less(heap[l], heap[best])) best = l;
          if (r < heap.length && less(heap[r], heap[best])) best = r;
          if (best === i) break;
          const tmp = heap[i];
          heap[i] = heap[best];
          heap[best] = tmp;
          i = best;
        }
      }
      return top;
    };

    const visited = new Uint8Array(n);
    const filled = new Float64Array(n),
      lakeDepth = new Float64Array(n),
      drainage = new Float64Array(n),
      discharge = new Float64Array(n);
    const downstream = new Int32Array(n).fill(-1),
      hops = new Int32Array(n);
    let oceanCells = 0;
    for (let i = 0; i < n; i++) {
      if (waterDepth[i] > 0) {
        visited[i] = 1;
        filled[i] = elevRelSL[i];
        push({ f: filled[i], h: 0, id: i });
        oceanCells++;
      }
    }
    if (oceanCells === 0) {
      let minCell = 0;
      for (let i = 1; i < n; i++)
        if (elevRelSL[i] < elevRelSL[minCell]) minCell = i;
      visited[minCell] = 1;
      filled[minCell] = elevRelSL[minCell];
      push({ f: filled[minCell], h: 0, id: minCell });
    }
    while (heap.length) {
      const top = pop();
      for (const nb of neighbors[top.id]) {
        if (visited[nb]) continue;
        visited[nb] = 1;
        downstream[nb] = top.id;
        filled[nb] = Math.max(elevRelSL[nb], top.f);
        lakeDepth[nb] = filled[nb] - elevRelSL[nb];
        hops[nb] = top.h + 1;
        push({ f: filled[nb], h: hops[nb], id: nb });
      }
    }
    for (let i = 0; i < n; i++) {
      if (waterDepth[i] > 0 || lakeDepth[i] > 0) continue;
      let bestSlope = 0;
      for (const nb of neighbors[i]) {
        if (!(filled[nb] < filled[i])) continue;
        const arc = Math.atan2(
          Math.hypot(...cross(mesh.centers[i], mesh.centers[nb])),
          dot(mesh.centers[i], mesh.centers[nb]),
        );
        if (arc > 0 && (filled[i] - filled[nb]) / arc > bestSlope) {
          bestSlope = (filled[i] - filled[nb]) / arc;
          downstream[i] = nb;
        }
      }
    }
    const order = Array.from({ length: n }, (_, i) => i).sort((a, b) =>
      filled[a] !== filled[b]
        ? filled[b] - filled[a]
        : hops[a] !== hops[b]
          ? hops[b] - hops[a]
          : b - a,
    );
    for (let i = 0; i < n; i++) {
      if (waterDepth[i] === 0) {
        drainage[i] = area[i];
        discharge[i] = (area[i] * precip[i]) / 31557600;
      }
    }
    for (const i of order) {
      if (waterDepth[i] > 0) continue;
      const sink = downstream[i];
      if (sink >= 0) {
        drainage[sink] += drainage[i];
        discharge[sink] += discharge[i];
      }
    }

    const landBins = new Float64Array(48),
      oceanBins = new Float64Array(48);
    let landArea = 0,
      oceanArea = 0,
      landElevSum = 0,
      oceanDepthSum = 0,
      precipSum = 0;
    const cells: CellSurfaceView[] = [];
    for (let i = 0; i < n; i++) {
      precipSum += area[i] * precip[i];
      const bin = Math.max(
        0,
        Math.min(47, Math.floor((elevRelSL[i] + 12000) / 500)),
      );
      if (waterDepth[i] > 0) {
        oceanArea += area[i];
        oceanDepthSum += area[i] * waterDepth[i];
        oceanBins[bin] += area[i];
      } else {
        landArea += area[i];
        landElevSum += area[i] * elevRelSL[i];
        landBins[bin] += area[i];
      }
      cells.push({
        airLoadedElevationMeters: airElev[i],
        elevationMeters: elevRelSL[i],
        waterDepthMeters: waterDepth[i],
        thermalSubsidenceMeters: thermalSub[i],
        crustalAgeMyr: crustalAge[i],
        oceanFraction: oceanFrac[i],
        radiativeTempC: radTemp[i],
        temperatureC: tempC[i],
        temperatureAnomalyC: tempAnomaly[i],
        surfaceWindMS: surfaceWind[i],
        upperWindMS: upperWind[i],
        verticalWindMS: verticalWind[i],
        oceanStreamfunction: oceanPsi[i],
        oceanCurrentMS: oceanCurrent[i],
        precipitationMetersYr: precip[i],
        iceThicknessMeters: ice[i],
        filledElevationMeters: filled[i],
        lakeDepthMeters: lakeDepth[i],
        downstreamCell: downstream[i],
        drainageAreaM2: drainage[i],
        dischargeM3S: discharge[i],
      });
    }
    let bestLand = -1,
      bestOcean = -1;
    for (let b = 0; b < 48; b++) {
      if (landBins[b] > 0 && (bestLand < 0 || landBins[b] > landBins[bestLand]))
        bestLand = b;
      if (
        oceanBins[b] > 0 &&
        (bestOcean < 0 || oceanBins[b] > oceanBins[bestOcean])
      )
        bestOcean = b;
    }
    const continentalModeMeters =
      bestLand >= 0 ? -12000 + (bestLand + 0.5) * 500 : 0;
    const oceanicModeMeters =
      bestOcean >= 0 ? -12000 + (bestOcean + 0.5) * 500 : 0;
    this.cachedSurface = {
      timeMyr: this.data.elapsed_myr,
      seaLevelMeters: seaLevel,
      oceanVolumeM3: oceanDepthSum,
      iceVolumeM3: iceVolume,
      landFraction: landArea / totalArea,
      meanLandElevationMeters: landArea > 0 ? landElevSum / landArea : 0,
      meanOceanDepthMeters: oceanArea > 0 ? oceanDepthSum / oceanArea : 0,
      meanPrecipitationMetersYr: precipSum / totalArea,
      continentalModeMeters,
      oceanicModeMeters,
      bimodalSeparationMeters:
        bestLand >= 0 && bestOcean >= 0
          ? continentalModeMeters - oceanicModeMeters
          : 0,
      cells,
    };
    return this.cachedSurface;
  }
  eras(): PlanetaryErasView {
    if (this.cachedEras) return this.cachedEras;
    const mesh = this.data.mesh;
    if (!mesh?.overlaps)
      throw Error("Missing fixed mesh for multi-era summary.");
    const chunkStore = this.data.chunk_store
      ? {
          directory: this.data.chunk_store.directory,
          chunkCount: this.data.chunk_store.chunk_count,
          totalBytes: this.data.chunk_store.total_bytes,
          deltaCount: this.data.chunk_store.delta_count,
          resolution: this.data.chunk_store.resolution,
        }
      : undefined;

    if (this.data.eras) {
      const ce = this.data.eras;
      const n = mesh.centers.length;
      const biomeIds = new Int32Array(n);
      const biomeKeys: string[] = new Array(n);
      const biomeNames: string[] = new Array(n);
      const nppKgCM2Yr = new Float64Array(n);
      const biomassKgCM2 = new Float64Array(n);
      const soilDepthMeters = new Float64Array(n);
      const ownerFaction = new Int32Array(n).fill(-1);
      const wildnessIndex = new Float64Array(n);
      const civilizationIndex = new Float64Array(n);
      const artifactDensity = new Float64Array(n);
      const distinct = new Set<string>();
      for (let i = 0; i < n; i++) {
        const bc = ce.biosphere.cells[i];
        const keyIdx = BIOME_KEYS.indexOf(bc.biome_id);
        biomeIds[i] = keyIdx >= 0 ? keyIdx : 4;
        biomeKeys[i] = bc.biome_id;
        biomeNames[i] = bc.biome_name || bc.biome_id;
        distinct.add(bc.biome_id);
        nppKgCM2Yr[i] = bc.npp;
        biomassKgCM2[i] = bc.biomass;
        soilDepthMeters[i] = bc.soil_depth_m;
        ownerFaction[i] = ce.civilization.owner_faction[i] ?? -1;
        const w =
          ce.civilization.wildness_index?.[i] ??
          (ownerFaction[i] >= 0 ? 0.25 : 0.85);
        wildnessIndex[i] = w;
        civilizationIndex[i] = ce.civilization.civilization_index?.[i] ?? 1 - w;
        artifactDensity[i] = ce.civilization.artifact_field[i]?.density ?? 0;
      }
      const factions = ce.civilization.factions.map((f) => ({
        id: f.id,
        name: f.name,
        archetypeId: f.archetype_id,
        eraId: f.era_id,
        scaleId: f.scale_id,
        capitalCell: f.capital_cell,
        population: f.population,
        treasury: f.treasury,
        culture: f.culture,
        exploredCount: f.explored_count,
        discoveredTechs: f.discovered_techs ?? [],
      }));
      const discoveries = (ce.civilization.discoveries ?? []).map((d) => ({
        year: d.year,
        factionId: d.faction_id,
        cell: d.cell,
        category: d.category,
        summary: d.summary,
      }));
      const civHistory = (ce.civilization.history ?? []).map((h) => ({
        year: h.year,
        stepIndex: h.step_index,
        settledLandFraction: h.settled_land_fraction,
        ownerFaction: Int32Array.from(h.owner_faction),
        factionScales: h.faction_scales ?? [],
        factionEras: h.faction_eras ?? [],
        factionPopulations: h.faction_populations ?? [],
        settlementCount: h.settlement_count,
        roadCount: h.road_count,
      }));
      const settlements = ce.civilization.settlements.map((s) => ({
        id: s.id,
        cell: s.cell,
        factionId: s.faction_id,
        tier: s.tier,
        site: coordinates(mesh.centers[s.cell]),
      }));
      const roads = ce.civilization.roads.map((r) => ({
        a: coordinates(mesh.centers[r.from_cell]),
        b: coordinates(mesh.centers[r.to_cell]),
      }));
      const eraEvents: PlanetaryErasView["eraEvents"] = [
        ...ce.biosphere.events.map((e) => ({
          era: "biosphere",
          category: e.type,
          timeLabel: `${e.time_kyr.toFixed(1)} kyr`,
          cell: e.cell,
          summary: e.summary,
        })),
        ...ce.biosphere.custom_events.map((e) => ({
          era: "custom",
          category: `${e.era}: ${e.category}`,
          timeLabel: `${e.time.toFixed(1)} kyr`,
          cell: e.cell,
          summary: `[${e.rule_id}] ${e.summary}`,
        })),
        ...ce.civilization.events.map((e) => ({
          era: "civilization",
          category: e.type,
          timeLabel: `${Math.round(e.year)} yr`,
          cell: e.cell,
          summary: e.summary,
        })),
        ...discoveries.map((d) => ({
          era: "discovery",
          category: d.category,
          timeLabel: `${Math.round(d.year)} yr`,
          cell: d.cell,
          summary: d.summary,
        })),
        ...ce.civilization.custom_events.map((e) => ({
          era: "custom",
          category: `${e.era}: ${e.category}`,
          timeLabel: `${Math.round(e.time)} yr`,
          cell: e.cell,
          summary: `[${e.rule_id}] ${e.summary}`,
        })),
        ...ce.equilibrium.events.map((e) => ({
          era: "equilibrium",
          category: e.type,
          timeLabel: `M${e.month}`,
          cell: e.cell,
          summary: e.summary,
        })),
        ...ce.equilibrium.custom_events.map((e) => ({
          era: "custom",
          category: `${e.era}: ${e.category}`,
          timeLabel: `M${Math.round(e.time)}`,
          cell: e.cell,
          summary: `[${e.rule_id}] ${e.summary}`,
        })),
      ];
      this.cachedEras = {
        source: "cpp",
        biomeIds,
        biomeKeys,
        biomeNames,
        nppKgCM2Yr,
        biomassKgCM2,
        soilDepthMeters,
        ownerFaction,
        wildnessIndex,
        civilizationIndex,
        factionNames: factions.map((f) => f.name),
        planet: {
          obliquityDeg: ce.planet.obliquity_deg,
          solarConstantWM2: ce.planet.solar_constant_w_m2,
          tidalFactor: ce.planet.tidal_factor,
          regimeState: ce.planet.regime_state,
        },
        factions,
        diplomacy: ce.civilization.diplomacy,
        discoveries,
        civHistory,
        equilibriumMonthly: ce.equilibrium.monthly.map((m) => ({
          month: m.month,
          meanTempC: m.mean_temp_c,
          meanPrecipMYr: m.mean_precip_m_yr,
          meanSoilMoisture: m.mean_soil_moisture,
          meanLandSoilMoisture: m.mean_land_soil_moisture,
          globalNpp: m.global_npp,
          economicBalance: m.economic_balance,
        })),
        finalYear: (ce.equilibrium.final_year ?? []).map((fy) => ({
          monthOfYear: fy.month_of_year,
          solarDeclinationDeg: fy.solar_declination_deg,
          orbitalRadiusAU: fy.orbital_radius_au,
          orbitalAngleRad: fy.orbital_angle_rad,
          moonPhaseRad: fy.moon_phase_rad,
          tidalFactor: fy.tidal_factor,
          itczShiftDeg: fy.itcz_shift_deg,
          meanTempC: fy.mean_temp_c,
          meanPrecipMYr: fy.mean_precip_m_yr,
          meanSoilMoisture: fy.mean_soil_moisture,
          meanLandSoilMoisture: fy.mean_land_soil_moisture,
          globalRunoffM3S: fy.global_runoff_m3_s,
          globalNpp: fy.global_npp,
          economicBalance: fy.economic_balance,
          tempC: Float64Array.from(fy.temp_c),
          precipMYr: Float64Array.from(fy.precip_m_yr),
          soilMoisture: Float64Array.from(fy.soil_moisture),
          runoffM3S: Float64Array.from(fy.runoff_m3_s),
          verticalWindMS: Float64Array.from(fy.vertical_wind_m_s),
          windScale: Float64Array.from(fy.wind_scale),
          oceanCurrentScale: Float64Array.from(fy.ocean_current_scale),
          windEastMS: fy.wind_east_m_s
            ? Float64Array.from(fy.wind_east_m_s)
            : undefined,
          windNorthMS: fy.wind_north_m_s
            ? Float64Array.from(fy.wind_north_m_s)
            : undefined,
          oceanEastMS: fy.ocean_east_m_s
            ? Float64Array.from(fy.ocean_east_m_s)
            : undefined,
          oceanNorthMS: fy.ocean_north_m_s
            ? Float64Array.from(fy.ocean_north_m_s)
            : undefined,
          harvest: Float64Array.from(fy.harvest),
          surfacePressureHPa: fy.surface_pressure_hpa
            ? Float64Array.from(fy.surface_pressure_hpa)
            : undefined,
          snowDepthM: fy.snow_depth_m
            ? Float64Array.from(fy.snow_depth_m)
            : undefined,
          snowlineElevM: fy.snowline_elev_m
            ? Float64Array.from(fy.snowline_elev_m)
            : undefined,
          groundwaterM: fy.groundwater_m
            ? Float64Array.from(fy.groundwater_m)
            : undefined,
          baseflowM3S: fy.baseflow_m3_s
            ? Float64Array.from(fy.baseflow_m3_s)
            : undefined,
          lakeDepthM: fy.lake_depth_m
            ? Float64Array.from(fy.lake_depth_m)
            : undefined,
        })),
        eraEvents,
        chunkStore,
        settlements,
        roads,
        artifactDensity,
        settledLandFraction: ce.civilization.settled_land_fraction,
        distinctBiomes: distinct.size,
        monthsSimulated: ce.equilibrium.months_simulated,
        isBoundedStable: ce.equilibrium.is_bounded_stable,
        maxYearDriftC: ce.equilibrium.max_year_to_year_temp_drift_c,
        meanEconBalance: ce.equilibrium.mean_economic_balance,
      };
      return this.cachedEras;
    }

    const surf = this.surface();
    const n = surf.cells.length;
    const radiusM = this.data.configuration.radius_km * 1000;
    const adj: number[][] = Array.from({ length: n }, () => []);
    for (const [a, b] of mesh.edges) {
      adj[a].push(b);
      adj[b].push(a);
    }

    const biomeIds = new Int32Array(n);
    const biomeKeys: string[] = new Array(n);
    const biomeNames: string[] = new Array(n);
    const nppKgCM2Yr = new Float64Array(n);
    const biomassKgCM2 = new Float64Array(n);
    const soilDepthMeters = new Float64Array(n);
    const hab = new Float64Array(n);
    const mineral = new Float64Array(n);
    const distinct = new Set<number>();
    const fixedParcels = this.fixedFrame();

    for (let i = 0; i < n; i++) {
      const c = surf.cells[i];
      const bId = classifyBiomeId(
        c.temperatureC,
        c.precipitationMetersYr,
        c.elevationMeters,
      );
      biomeIds[i] = bId;
      biomeKeys[i] = BIOME_KEYS[bId];
      biomeNames[i] = BIOME_NAMES[bId];
      distinct.add(bId);
      if (c.waterDepthMeters > 0) {
        nppKgCM2Yr[i] =
          c.waterDepthMeters < 200 && c.temperatureC > 18 ? 0.35 : 0.12;
        biomassKgCM2[i] = 0.02;
        soilDepthMeters[i] = c.waterDepthMeters < 200 ? 0.45 : 0.2;
      } else {
        const nppT = 1.5 / (1 + Math.exp(1.315 - 0.119 * c.temperatureC));
        const nppP = 1.5 * (1 - Math.exp(-0.664 * c.precipitationMetersYr));
        nppKgCM2Yr[i] = bId === 0 ? 0 : Math.min(nppT, nppP);
        biomassKgCM2[i] = nppKgCM2Yr[i] * 14;
        soilDepthMeters[i] = Math.max(
          0.02,
          Math.min(
            3.0,
            0.15 +
              1.35 * (biomassKgCM2[i] / 14) +
              0.15 * c.precipitationMetersYr,
          ),
        );
      }

      if (
        c.waterDepthMeters === 0 &&
        c.iceThicknessMeters <= 5 &&
        c.elevationMeters <= 3600 &&
        bId !== 0
      ) {
        const tOpt = Math.exp(-0.5 * ((c.temperatureC - 15) / 11) ** 2);
        const pOpt = Math.max(
          0.08,
          Math.min(1.3, c.precipitationMetersYr / 0.85),
        );
        const pScore = pOpt > 1 ? Math.max(0.55, 1.35 - 0.25 * pOpt) : pOpt;
        const elevPen = Math.max(
          0.05,
          Math.min(1, 1 - Math.max(0, c.elevationMeters - 400) / 3400),
        );
        const riv = Math.min(0.35, 0.06 * Math.log10(1 + c.dischargeM3S));
        hab[i] = Math.min(1, 0.75 * tOpt * pScore * elevPen + riv);
      }
      const diffCount = fixedParcels[i].crust.filter(
        (l) => l.elements_kg,
      ).length;
      mineral[i] = Math.min(
        1,
        0.25 + 0.12 * diffCount + 0.1 * (1 - c.oceanFraction),
      );
    }

    const ownerFaction = new Int32Array(n).fill(-1);
    const ranked = Array.from({ length: n }, (_, i) => i)
      .filter((i) => hab[i] > 0.25)
      .sort((a, b) => hab[b] - hab[a]);
    const capitals: number[] = [];
    const factionNames: string[] = [];
    const settlements: PlanetaryErasView["settlements"] = [];
    const roads: PlanetaryErasView["roads"] = [];
    for (const c of ranked) {
      if (capitals.length >= 5) break;
      if (
        capitals.some((cap) => dot(mesh.centers[c], mesh.centers[cap]) > 0.65)
      )
        continue;
      const fId = capitals.length;
      capitals.push(c);
      factionNames.push(`Polity ${fId + 1}`);
      ownerFaction[c] = fId;
      settlements.push({
        id: settlements.length,
        cell: c,
        factionId: fId,
        tier: 2,
        site: coordinates(mesh.centers[c]),
      });
    }
    if (capitals.length === 0 && ranked.length > 0) {
      ownerFaction[ranked[0]] = 0;
      factionNames.push("Polity 1");
      settlements.push({
        id: 0,
        cell: ranked[0],
        factionId: 0,
        tier: 2,
        site: coordinates(mesh.centers[ranked[0]]),
      });
    }

    let totalLand = 0,
      settledArea = 0;
    for (let i = 0; i < n; i++) {
      if (surf.cells[i].waterDepthMeters === 0) {
        totalLand += this.areas[i];
        if (ownerFaction[i] >= 0) settledArea += this.areas[i];
      }
    }
    const maxSettled = 0.72;
    const artifactDensity = new Float64Array(n);
    const seed = this.data.configuration.seed;
    for (let stepIdx = 0; stepIdx < 24; stepIdx++) {
      const curCount = settlements.length;
      for (let sIdx = 0; sIdx < curCount; sIdx++) {
        const src = settlements[sIdx];
        if (totalLand > 0 && settledArea / totalLand >= maxSettled) break;
        let bestNb = -1,
          bestH = 0.28;
        for (const nb of adj[src.cell]) {
          if (ownerFaction[nb] < 0 && hab[nb] > bestH) {
            bestH = hab[nb];
            bestNb = nb;
          }
        }
        if (
          bestNb >= 0 &&
          terrainHash01(seed, src.factionId, bestNb, stepIdx, 9) < 0.45 * bestH
        ) {
          ownerFaction[bestNb] = src.factionId;
          settledArea += this.areas[bestNb];
          const tier = stepIdx > 18 ? 4 : stepIdx > 10 ? 3 : 2;
          settlements.push({
            id: settlements.length,
            cell: bestNb,
            factionId: src.factionId,
            tier,
            site: coordinates(mesh.centers[bestNb]),
          });
          roads.push({
            a: coordinates(mesh.centers[src.cell]),
            b: coordinates(mesh.centers[bestNb]),
          });
        }
      }
      for (const s of settlements) {
        const c = surf.cells[s.cell];
        const pres = Math.max(
          0.1,
          Math.min(1, 0.75 * Math.min(1, 1.2 - 0.35 * c.precipitationMetersYr)),
        );
        artifactDensity[s.cell] += 0.08 * s.tier * pres;
      }
    }

    const tempArr = new Float64Array(n);
    const moistArr = new Float64Array(n);
    for (let i = 0; i < n; i++) {
      tempArr[i] = surf.cells[i].temperatureC;
      moistArr[i] =
        surf.cells[i].waterDepthMeters > 0
          ? 1.0
          : Math.max(
              0.05,
              Math.min(0.95, 0.45 * surf.cells[i].precipitationMetersYr),
            );
    }
    let y9Sum = 0,
      y10Sum = 0,
      econSum = 0;
    const lat = mesh.centers.map((c) =>
      Math.asin(Math.max(-1, Math.min(1, c[2]))),
    );
    const totalArea = 4 * Math.PI * radiusM * radiusM;
    const equilibriumMonthly: PlanetaryErasView["equilibriumMonthly"] = [];
    const finalYear: SeasonalMonthView[] = [];
    for (let m = 0; m < 120; m++) {
      const monthOfYear = m % 12;
      const phase = (2 * Math.PI * monthOfYear) / 12;
      const decl = 0.4091 * Math.sin(phase);
      const declDeg = (decl * 180) / Math.PI;
      const itczDeg = 0.55 * declDeg;
      const itczRad = (itczDeg * Math.PI) / 180;
      const moonPhaseRad = ((m * 365.25) / 12 / 27.321661) * 2 * Math.PI;
      const tidalFactor = Math.max(
        0.7,
        Math.min(1.4, 0.95 + 0.4 * Math.abs(Math.cos(moonPhaseRad))),
      );

      let meanT = 0,
        meanP = 0,
        meanM = 0,
        supply = 0,
        demand = 0,
        nppGlobal = 0,
        globalRunoffM3S = 0;
      const recordFinal = m >= 108;
      const fTemp = recordFinal ? new Float64Array(n) : undefined;
      const fPrecip = recordFinal ? new Float64Array(n) : undefined;
      const fMoist = recordFinal ? new Float64Array(n) : undefined;
      const fRunoff = recordFinal ? new Float64Array(n) : undefined;
      const fOmega = recordFinal ? new Float64Array(n) : undefined;
      const fWind = recordFinal ? new Float64Array(n) : undefined;
      const fOcean = recordFinal ? new Float64Array(n) : undefined;
      const fHarvest = recordFinal ? new Float64Array(n) : undefined;
      let wArea = 0;

      for (let i = 0; i < n; i++) {
        const c = surf.cells[i];
        const isOcean = c.waterDepthMeters > 0;
        const shift =
          14 * Math.sin(lat[i]) * Math.sin(decl) * (isOcean ? 0.35 : 0.9);
        tempArr[i] +=
          (isOcean ? 0.14 : 0.42) * (c.temperatureC + shift - tempArr[i]);
        const seasonMonsoon =
          1 + 0.25 * Math.sin(phase + (lat[i] >= 0 ? -1.2 : 1.9));
        const pRate =
          c.precipitationMetersYr *
          Math.max(0.55, Math.min(1.45, seasonMonsoon));
        if (!isOcean) {
          const evap =
            0.35 *
            Math.max(
              0.1,
              Math.exp(0.04 * Math.max(-20, Math.min(40, tempArr[i]))) * 0.5,
            );
          moistArr[i] = Math.max(
            0.02,
            Math.min(1.0, moistArr[i] + (pRate - evap * moistArr[i]) / 12),
          );
        }
        const harv = isOcean
          ? 0
          : nppKgCM2Yr[i] * moistArr[i] * (tempArr[i] > 2 ? 1 : 0.05);
        meanT += this.areas[i] * tempArr[i];
        meanP += this.areas[i] * pRate;
        meanM += this.areas[i] * moistArr[i];
        nppGlobal += this.areas[i] * harv;
        if (!isOcean && ownerFaction[i] >= 0) {
          supply += harv * 1.4 + 0.15 * mineral[i];
          demand += 0.38;
        }
        if (recordFinal) {
          fTemp![i] = tempArr[i];
          fPrecip![i] = pRate;
          fMoist![i] = moistArr[i];
          const ro = isOcean ? 0 : c.dischargeM3S * seasonMonsoon;
          fRunoff![i] = ro;
          globalRunoffM3S += ro;
          fHarvest![i] = harv;
          const latEff = Math.max(
            -0.5 * Math.PI,
            Math.min(0.5 * Math.PI, lat[i] - itczRad),
          );
          const omega = 0.014 * Math.cos(3 * latEff) * Math.cos(latEff);
          fOmega![i] = omega;
          wArea += this.areas[i] * omega;
          const hemi = lat[i] >= 0 ? 1 : -1;
          const monsoonLand = !isOcean && Math.abs(lat[i]) < 0.45;
          fWind![i] = monsoonLand
            ? (1 + 0.55 * Math.sin(phase) * hemi) *
              (Math.sin(phase) * hemi < -0.5 ? -1 : 1)
            : Math.max(0.65, Math.min(1.45, 1 + 0.25 * Math.sin(phase) * hemi));
          fOcean![i] = Math.max(
            0.65,
            Math.min(
              1.5,
              tidalFactor *
                (1 + 0.18 * Math.cos(phase - (hemi > 0 ? 0 : Math.PI))),
            ),
          );
        }
      }
      meanT /= totalArea;
      meanP /= totalArea;
      meanM /= totalArea;
      const econBal = supply / Math.max(1, demand);
      econSum += econBal;
      equilibriumMonthly.push({
        month: m,
        meanTempC: meanT,
        meanPrecipMYr: meanP,
        meanSoilMoisture: meanM,
        globalNpp: nppGlobal,
        economicBalance: econBal,
      });
      if (recordFinal) {
        const wBias = wArea / totalArea;
        for (let i = 0; i < n; i++) fOmega![i] -= wBias;
        finalYear.push({
          monthOfYear,
          solarDeclinationDeg: declDeg,
          orbitalRadiusAU: 1.0,
          orbitalAngleRad: phase,
          moonPhaseRad: moonPhaseRad % (2 * Math.PI),
          tidalFactor,
          itczShiftDeg: itczDeg,
          meanTempC: meanT,
          meanPrecipMYr: meanP,
          meanSoilMoisture: meanM,
          globalRunoffM3S,
          globalNpp: nppGlobal,
          economicBalance: econBal,
          tempC: fTemp!,
          precipMYr: fPrecip!,
          soilMoisture: fMoist!,
          runoffM3S: fRunoff!,
          verticalWindMS: fOmega!,
          windScale: fWind!,
          oceanCurrentScale: fOcean!,
          harvest: fHarvest!,
        });
      }
      if (m >= 96 && m < 108) y9Sum += meanT;
      else if (m >= 108) y10Sum += meanT;
    }
    const maxYearDriftC = Math.abs(y10Sum / 12 - y9Sum / 12);
    const wildnessIndex = new Float64Array(n);
    const civilizationIndex = new Float64Array(n);
    for (let i = 0; i < n; i++) {
      const w =
        surf.cells[i].waterDepthMeters > 0
          ? 0.9
          : ownerFaction[i] >= 0
            ? 0.25
            : 0.88;
      wildnessIndex[i] = w;
      civilizationIndex[i] = 1 - w;
    }
    const factions: PlanetaryErasView["factions"] = factionNames.map(
      (name, idx) => ({
        id: idx,
        name,
        archetypeId: "preview",
        eraId: "EarlyModern1930s",
        scaleId: "Kingdom",
        capitalCell: settlements[idx]?.cell ?? 0,
        population: 45000,
        treasury: 1200,
        culture: 80,
        exploredCount: Math.round(n * 0.25),
        discoveredTechs: ["agriculture", "pottery_trade", "iron_working"],
      }),
    );
    const diplomacy = factionNames.map((_, a) =>
      factionNames.map((__, b) => (a === b ? "Neutral" : "Neutral")),
    );
    this.cachedEras = {
      source: "preview",
      biomeIds,
      biomeKeys,
      biomeNames,
      nppKgCM2Yr,
      biomassKgCM2,
      soilDepthMeters,
      ownerFaction,
      wildnessIndex,
      civilizationIndex,
      factionNames,
      planet: {
        obliquityDeg: 23.44,
        solarConstantWM2: 1361,
        tidalFactor: 1.0,
        regimeState: "Interglacial",
      },
      factions,
      diplomacy,
      discoveries: [],
      civHistory: [],
      equilibriumMonthly,
      finalYear,
      eraEvents: settlements.slice(0, 6).map((s) => ({
        era: "civilization",
        category: "Founding",
        timeLabel: "0 yr",
        cell: s.cell,
        summary: `${factionNames[s.factionId]} regional center`,
      })),
      chunkStore,
      settlements,
      roads,
      artifactDensity,
      settledLandFraction: totalLand > 0 ? settledArea / totalLand : 0,
      distinctBiomes: distinct.size,
      monthsSimulated: 120,
      isBoundedStable: Number.isFinite(maxYearDriftC) && maxYearDriftC < 0.75,
      maxYearDriftC,
      meanEconBalance: econSum / 120,
    };
    return this.cachedEras;
  }
  /// Reconstruct a layer from its surviving mass plus every withdrawal after the requested time.
  frame(step: number): Parcel[] {
    const { steps, step_myr, rings } = this.data.configuration;
    valid(
      Number.isInteger(step) && step >= 0 && step <= steps,
      "Invalid step.",
    );
    if (step === steps) return this.data.parcels;
    const exists = (time: number) => Math.round(time / step_myr) <= step;
    const result = this.data.parcels.map((p, i) => {
      const relocation = this.activity[i].findLast(
        (e) => e.process === "relocation" && exists(e.time_myr),
      );
      const cell = relocation?.target_cell ?? i;
      const start = this.data.mesh?.centers[cell] ?? center(cell, rings!);
      const normal = rotate(
        start,
        this.data.omega_rad_myr[p.plate],
        step * step_myr - (relocation?.time_myr ?? 0),
      );
      return {
        ...p,
        normal,
        crust: [],
        mantle: [],
        melt: [],
        fluid: [],
      } as Parcel;
    });
    const layers = new Map<number, Layer>();
    const restore = (
      i: number,
      r: Stack,
      id: number,
      t: number,
      m: Material,
    ) => {
      if (!exists(t)) return;
      let l = layers.get(id);
      if (!l) {
        l = { origin: id, time_myr: t, kg: m.kg, elements_kg: m.elements_kg };
        result[i][r].push(l);
        layers.set(id, l);
      } else {
        if (l.elements_kg || m.elements_kg)
          l.elements_kg = this.data.element_order.map(
            (_, index) => this.amount(l!, index) + this.amount(m, index),
          );
        l.kg = add(l.kg, m.kg);
      }
    };
    this.data.parcels.forEach((p, i) => {
      for (const r of stacks)
        for (const l of p[r]) restore(i, r, l.origin, l.time_myr, l);
    });
    for (let j = step + 1; j <= steps; j++)
      for (const e of this.byStep[j])
        if (e.parent) restore(e.from, e.source, e.parent, e.source_myr, e);
    for (const p of result)
      for (const r of stacks) p[r].sort((a, b) => a.origin - b.origin);
    return result;
  }
}

export function evolveLocalLandscape(
  initial: LocalCellView,
  options: Partial<LocalLandscapeOptions> = {},
): LocalLandscapeView {
  const cfg: LocalLandscapeOptions = {
    steps: options.steps ?? 12,
    dtMyr: options.dtMyr ?? 0.05,
    diffusivityKm2Myr: options.diffusivityKm2Myr ?? 0.08,
    streamPowerMyr: options.streamPowerMyr ?? 0.15,
    incisionCapMetersMyr: options.incisionCapMetersMyr ?? 120,
    upliftMetersMyr: options.upliftMetersMyr ?? 0,
    precipitationMetersYr: options.precipitationMetersYr ?? 1.0,
    seaLevelMeters: options.seaLevelMeters ?? -1e9,
    erodibility: options.erodibility ?? [1.0, 0.55, 0.35],
  };
  valid(
    Number.isInteger(cfg.steps) && cfg.steps >= 0 && cfg.steps <= 10000,
    "Invalid local step count.",
  );
  valid(cfg.dtMyr > 0 && cfg.dtMyr <= 10, "Invalid local time step.");
  const specificVolume: Vec = [1 / 2700, 1 / 2900, 1 / 3000];
  const n = initial.subcells.length;
  const res = initial.resolution;

  const subcells: LocalSubcell[] = initial.subcells.map((s) => {
    const strata: LocalStratum[] = s.strata.map((st) => ({
      ...st,
      layer: {
        ...st.layer,
        kg: [...st.layer.kg] as Vec,
        elements_kg: st.layer.elements_kg
          ? [...st.layer.elements_kg]
          : undefined,
      },
    }));
    const parcel: Parcel = {
      ...s.parcel,
      normal: [...s.parcel.normal] as Vec,
      field_nT: [...s.parcel.field_nT] as Vec,
      crust: strata.map((st) => st.layer),
      mantle: s.parcel.mantle.map((l) => ({
        ...l,
        kg: [...l.kg] as Vec,
        elements_kg: l.elements_kg ? [...l.elements_kg] : undefined,
      })),
      melt: s.parcel.melt.map((l) => ({
        ...l,
        kg: [...l.kg] as Vec,
        elements_kg: l.elements_kg ? [...l.elements_kg] : undefined,
      })),
      fluid: s.parcel.fluid.map((l) => ({
        ...l,
        kg: [...l.kg] as Vec,
        elements_kg: l.elements_kg ? [...l.elements_kg] : undefined,
      })),
    };
    return {
      ...s,
      polygonKm: s.polygonKm.map(([x, y]) => [x, y]),
      parcel,
      strata,
    };
  });

  const eastM = subcells.map((s) => s.eastKm * 1000);
  const northM = subcells.map((s) => s.northKm * 1000);
  const initialSurfaceM = subcells.map((s) => s.surfaceKm * 1000);
  const initialThicknessM = subcells.map((s) => s.thicknessKm * 1000);
  const initialTopOrigin = subcells.map(
    (s) => s.strata.at(-1)?.layer.origin ?? 0,
  );
  const baseElevationM = subcells.map(
    (s, q) => initialSurfaceM[q] - initialThicknessM[q],
  );
  const surfaceM = [...initialSurfaceM];
  const thicknessM = [...initialThicknessM];

  const grid = new Int32Array(res * res).fill(-1);
  subcells.forEach((s, q) => {
    grid[s.northIndex * res + s.eastIndex] = q;
  });

  const edges4: { a: number; b: number; dist: number; width: number }[] = [];
  const neighbors8: { index: number; dist: number }[][] = Array.from(
    { length: n },
    () => [],
  );
  for (let q = 0; q < n; q++) {
    const s = subcells[q];
    for (let dn = -1; dn <= 1; dn++) {
      for (let de = -1; de <= 1; de++) {
        if (de === 0 && dn === 0) continue;
        const ne = s.eastIndex + de,
          nn = s.northIndex + dn;
        if (ne < 0 || ne >= res || nn < 0 || nn >= res) continue;
        const other = grid[nn * res + ne];
        if (other < 0) continue;
        const dist = Math.hypot(
          eastM[q] - eastM[other],
          northM[q] - northM[other],
        );
        if (!(dist > 0)) continue;
        neighbors8[q].push({ index: other, dist });
        if (Math.abs(de) + Math.abs(dn) === 1 && q < other) {
          const width =
            0.5 * (Math.sqrt(s.areaM2) + Math.sqrt(subcells[other].areaM2));
          edges4.push({ a: q, b: other, dist, width });
        }
      }
    }
  }

  const upliftRate = new Float64Array(n);
  if (cfg.upliftMetersMyr > 0) {
    const plates = new Set(subcells.map((s) => s.dominantPlate));
    if (plates.size > 1) {
      let highPlate = subcells[0].dominantPlate,
        highest = -Infinity;
      for (const s of subcells) {
        if (
          s.surfaceKm > highest ||
          (s.surfaceKm === highest && s.dominantPlate < highPlate)
        ) {
          highest = s.surfaceKm;
          highPlate = s.dominantPlate;
        }
      }
      for (let q = 0; q < n; q++)
        if (subcells[q].dominantPlate === highPlate)
          upliftRate[q] = cfg.upliftMetersMyr;
    } else {
      const maxR = Math.max(
        0,
        ...subcells.map((s, q) => Math.hypot(eastM[q], northM[q])),
      );
      if (maxR > 0) {
        for (let q = 0; q < n; q++) {
          const r = Math.hypot(eastM[q], northM[q]);
          upliftRate[q] =
            cfg.upliftMetersMyr * Math.max(0, 1 - r / (maxR * 1.05));
        }
      }
    }
  }

  const topProps = (q: number) => {
    const top = subcells[q].strata.at(-1);
    if (!top) return { density: 2700, erodibility: 0 };
    const kg = top.layer.kg;
    const mass = sum(kg);
    if (!(mass > 0)) return { density: 2700, erodibility: 0 };
    const vol = dot(kg, specificVolume);
    return {
      density: vol > 0 ? mass / vol : 2700,
      erodibility: dot(kg, cfg.erodibility) / mass,
    };
  };

  const computeDrainage = () => {
    const drainage = new Float64Array(n);
    const downstream = new Int32Array(n).fill(-1);
    const slopeDist = new Float64Array(n);
    const order = Array.from({ length: n }, (_, i) => i);
    for (let q = 0; q < n; q++) {
      drainage[q] = subcells[q].areaM2;
      const h = surfaceM[q];
      let bestSlope = 0,
        bestSinkH = Infinity,
        bestSink = -1,
        bestDist = 0;
      for (const link of neighbors8[q]) {
        const nh = surfaceM[link.index];
        if (!(nh < h)) continue;
        const slope = (h - nh) / link.dist;
        if (
          slope > bestSlope ||
          (slope === bestSlope &&
            (nh < bestSinkH || (nh === bestSinkH && link.index < bestSink)))
        ) {
          bestSlope = slope;
          bestSinkH = nh;
          bestSink = link.index;
          bestDist = link.dist;
        }
      }
      downstream[q] = bestSink;
      slopeDist[q] = bestDist;
    }
    order.sort((a, b) => surfaceM[b] - surfaceM[a]);
    for (const q of order) {
      const sink = downstream[q];
      if (sink >= 0) drainage[sink] += drainage[q];
    }
    return { drainage, downstream, slopeDist, order };
  };

  const recomputeStrata = (q: number) => {
    const s = subcells[q];
    let depthM = 0;
    for (let i = s.strata.length - 1; i >= 0; i--) {
      const st = s.strata[i];
      const hM = dot(st.layer.kg, specificVolume) / s.areaM2;
      st.thicknessKm = hM / 1000;
      st.topDepthKm = depthM / 1000;
      depthM += hM;
      st.bottomDepthKm = depthM / 1000;
    }
    thicknessM[q] = depthM;
    surfaceM[q] = baseElevationM[q] + depthM;
    s.thicknessKm = depthM / 1000;
    s.surfaceKm = surfaceM[q] / 1000;
  };

  let totalTransportedKg = 0;
  for (let step = 0; step < cfg.steps; step++) {
    for (let q = 0; q < n; q++) {
      baseElevationM[q] += upliftRate[q] * cfg.dtMyr;
      surfaceM[q] = baseElevationM[q] + thicknessM[q];
    }
    const requests: { from: number; to: number; kg: number }[] = [];
    if (cfg.diffusivityKm2Myr > 0) {
      const diffM2Myr = cfg.diffusivityKm2Myr * 1e6;
      for (const e of edges4) {
        const slope = (surfaceM[e.a] - surfaceM[e.b]) / e.dist;
        if (slope === 0) continue;
        const from = slope > 0 ? e.a : e.b,
          to = slope > 0 ? e.b : e.a;
        const props = topProps(from);
        if (!(props.erodibility > 0)) continue;
        const kg =
          diffM2Myr *
          Math.abs(slope) *
          e.width *
          props.erodibility *
          props.density *
          cfg.dtMyr;
        if (kg > 0) requests.push({ from, to, kg });
      }
    }
    const { drainage, downstream, slopeDist, order } = computeDrainage();
    if (
      cfg.streamPowerMyr > 0 &&
      cfg.incisionCapMetersMyr > 0 &&
      cfg.precipitationMetersYr > 0
    ) {
      const precipScale = Math.sqrt(cfg.precipitationMetersYr);
      for (const q of order) {
        const sink = downstream[q];
        if (sink < 0 || surfaceM[q] <= cfg.seaLevelMeters) continue;
        const props = topProps(q);
        if (!(props.erodibility > 0) || !(thicknessM[q] > 0)) continue;
        const relief = surfaceM[q] - surfaceM[sink];
        const kf = cfg.streamPowerMyr * props.erodibility * precipScale;
        let depth =
          -relief *
          Math.expm1((-kf * cfg.dtMyr * Math.sqrt(drainage[q])) / slopeDist[q]);
        depth = Math.min(
          depth,
          cfg.incisionCapMetersMyr * props.erodibility * cfg.dtMyr,
          0.25 * relief,
          thicknessM[q],
        );
        if (depth > 0)
          requests.push({
            from: q,
            to: sink,
            kg: depth * subcells[q].areaM2 * props.density,
          });
      }
    }

    const outKg = new Float64Array(n),
      donorMass = new Float64Array(n),
      scale = new Float64Array(n);
    for (let q = 0; q < n; q++)
      for (const st of subcells[q].strata) donorMass[q] += sum(st.layer.kg);
    for (const req of requests) outKg[req.from] += req.kg;
    for (let q = 0; q < n; q++)
      if (outKg[q] > 0 && donorMass[q] > 0)
        scale[q] = Math.min(1, (0.15 * donorMass[q]) / outKg[q]);

    const depositsQueue: { to: number; stratum: LocalStratum }[] = [];
    for (const req of requests) {
      let kg = req.kg * scale[req.from];
      if (!(kg > 0)) continue;
      const strata = subcells[req.from].strata;
      while (kg > 0 && strata.length > 0) {
        const top = strata.at(-1)!;
        const available = sum(top.layer.kg);
        if (!(available > 0)) {
          strata.pop();
          continue;
        }
        const amount = Math.min(kg, available);
        const fraction = amount / available;
        const remainder = (available - amount) / available;
        const residual = remainder < fraction;
        const small = residual ? remainder : fraction;

        let movedKg: Vec;
        if (remainder === 0) {
          movedKg = top.layer.kg;
        } else if (residual) {
          const remainKg = top.layer.kg.map((v) => v * small) as Vec;
          movedKg = [
            top.layer.kg[0] - remainKg[0],
            top.layer.kg[1] - remainKg[1],
            top.layer.kg[2] - remainKg[2],
          ];
          top.layer.kg = remainKg;
        } else {
          movedKg = top.layer.kg.map((v) => v * small) as Vec;
          top.layer.kg = [
            top.layer.kg[0] - movedKg[0],
            top.layer.kg[1] - movedKg[1],
            top.layer.kg[2] - movedKg[2],
          ];
        }

        let movedElems: number[] | undefined;
        if (top.layer.elements_kg) {
          if (remainder === 0) {
            movedElems = top.layer.elements_kg;
          } else if (residual) {
            const remainElems = top.layer.elements_kg.map((v) => v * small);
            movedElems = top.layer.elements_kg.map(
              (v, idx) => v - remainElems[idx],
            );
            top.layer.elements_kg = remainElems;
          } else {
            movedElems = top.layer.elements_kg.map((v) => v * small);
            top.layer.elements_kg = top.layer.elements_kg.map(
              (v, idx) => v - movedElems![idx],
            );
          }
        }

        totalTransportedKg += sum(movedKg);
        depositsQueue.push({
          to: req.to,
          stratum: {
            parcel: top.parcel,
            plate: top.plate,
            thicknessKm: 0,
            topDepthKm: 0,
            bottomDepthKm: 0,
            layer: {
              ...top.layer,
              kg: movedKg,
              elements_kg: movedElems,
            },
          },
        });
        if (remainder === 0) strata.pop();
        kg -= amount;
      }
    }

    for (const pkt of depositsQueue) {
      const dst = subcells[pkt.to].strata;
      const top = dst.at(-1);
      if (
        top &&
        top.parcel === pkt.stratum.parcel &&
        top.plate === pkt.stratum.plate &&
        top.layer.origin === pkt.stratum.layer.origin &&
        top.layer.time_myr === pkt.stratum.layer.time_myr &&
        Boolean(top.layer.elements_kg) ===
          Boolean(pkt.stratum.layer.elements_kg)
      ) {
        top.layer.kg = add(top.layer.kg, pkt.stratum.layer.kg);
        if (pkt.stratum.layer.elements_kg && top.layer.elements_kg)
          top.layer.elements_kg = top.layer.elements_kg.map(
            (v, idx) => v + pkt.stratum.layer.elements_kg![idx],
          );
      } else {
        dst.push(pkt.stratum);
      }
    }
    for (let q = 0; q < n; q++) recomputeStrata(q);
  }

  const finalDrain = computeDrainage();
  let minSurfaceKm = Infinity,
    maxSurfaceKm = -Infinity,
    exposedOutcropCount = 0;
  const metrics: LocalSubcellMetric[] = subcells.map((s, q) => {
    recomputeStrata(q);
    s.parcel.crust = s.strata.map((st) => st.layer);
    minSurfaceKm = Math.min(minSurfaceKm, s.surfaceKm);
    maxSurfaceKm = Math.max(maxSurfaceKm, s.surfaceKm);
    const netElevationChangeKm = (surfaceM[q] - initialSurfaceM[q]) / 1000;
    const netThicknessChangeKm = (thicknessM[q] - initialThicknessM[q]) / 1000;
    const topOrigin = s.strata.at(-1)?.layer.origin ?? 0;
    const newlyExposedOutcrop =
      topOrigin !== 0 &&
      initialTopOrigin[q] !== 0 &&
      topOrigin !== initialTopOrigin[q] &&
      netThicknessChangeKm < -1e-9;
    if (newlyExposedOutcrop) exposedOutcropCount++;
    return {
      baseElevationKm: baseElevationM[q] / 1000,
      drainageAreaM2: finalDrain.drainage[q],
      netElevationChangeKm,
      netThicknessChangeKm,
      downstreamIndex: finalDrain.downstream[q],
      newlyExposedOutcrop,
    };
  });

  return {
    chunk: {
      cell: initial.cell,
      resolution: initial.resolution,
      areaM2: initial.areaM2,
      minSurfaceKm,
      maxSurfaceKm,
      subcells,
    },
    metrics,
    elapsedMyr: cfg.steps * cfg.dtMyr,
    totalTransportedKg,
    exposedOutcropCount,
  };
}

const ROCK_RULES: {
  name: string;
  lithology: DrillCoreInterval["lithology"];
  minerals: string[];
  processes?: string[];
  minUcc?: number;
  minLcc?: number;
  maxMorb?: number;
  minMorb?: number;
  minTempC?: number;
  maxTempC?: number;
  minPressureGPa?: number;
  maxPressureGPa?: number;
  priority: number;
}[] = [
  {
    name: "Quartz-Sulfide Hydrothermal Vein",
    lithology: "HydrothermalVeinRock",
    minerals: ["Quartz", "Pyrite", "Chalcopyrite", "Calcite"],
    processes: ["precipitation"],
    priority: 100,
  },
  {
    name: "Eclogite",
    lithology: "MetamorphicGneiss",
    minerals: ["Omphacite", "Pyrope Garnet", "Rutile", "Kyanite"],
    minMorb: 0.4,
    minTempC: 480,
    minPressureGPa: 1.2,
    priority: 95,
  },
  {
    name: "Blueschist",
    lithology: "MetamorphicGneiss",
    minerals: ["Glaucophane", "Lawsonite", "Epidote", "Aragonite"],
    minMorb: 0.4,
    minTempC: 150,
    maxTempC: 480,
    minPressureGPa: 0.6,
    priority: 90,
  },
  {
    name: "Granulite Gneiss",
    lithology: "MetamorphicGneiss",
    minerals: [
      "K-Feldspar",
      "Quartz",
      "Orthopyroxene",
      "Sillimanite",
      "Garnet",
    ],
    maxMorb: 0.6,
    minTempC: 700,
    minPressureGPa: 0.35,
    priority: 85,
  },
  {
    name: "Amphibolite",
    lithology: "MetamorphicGneiss",
    minerals: ["Hornblende", "Plagioclase", "Garnet", "Epidote"],
    minTempC: 500,
    maxTempC: 700,
    minPressureGPa: 0.25,
    priority: 80,
  },
  {
    name: "Greenschist Metabasalt",
    lithology: "MetamorphicGneiss",
    minerals: ["Chlorite", "Actinolite", "Epidote", "Albite"],
    minMorb: 0.45,
    minTempC: 280,
    maxTempC: 500,
    minPressureGPa: 0.15,
    maxPressureGPa: 0.6,
    priority: 75,
  },
  {
    name: "Granodiorite",
    lithology: "Granitic",
    minerals: ["Plagioclase", "Quartz", "Hornblende", "Biotite"],
    processes: ["emplacement", "melting"],
    minUcc: 0.25,
    minLcc: 0.2,
    maxMorb: 0.45,
    minPressureGPa: 0.05,
    priority: 70,
  },
  {
    name: "Granite",
    lithology: "Granitic",
    minerals: ["Quartz", "Orthoclase", "Plagioclase", "Biotite", "Muscovite"],
    processes: ["emplacement", "melting"],
    minUcc: 0.45,
    minPressureGPa: 0.05,
    priority: 65,
  },
  {
    name: "Rhyolite",
    lithology: "Granitic",
    minerals: ["Quartz", "Sanidine", "Plagioclase", "Volcanic Glass"],
    processes: ["emplacement", "melting"],
    minUcc: 0.5,
    maxPressureGPa: 0.05,
    priority: 60,
  },
  {
    name: "Gabbro",
    lithology: "Gabbroic",
    minerals: ["Ca-Plagioclase", "Clinopyroxene", "Olivine", "Magnetite"],
    minMorb: 0.5,
    minPressureGPa: 0.05,
    priority: 55,
  },
  {
    name: "Basalt",
    lithology: "Basaltic",
    minerals: ["Plagioclase", "Augite", "Olivine", "Ilmenite"],
    minMorb: 0.5,
    maxPressureGPa: 0.05,
    priority: 50,
  },
  {
    name: "Clastic Sandstone & Shale",
    lithology: "SedimentaryFelsic",
    minerals: ["Quartz", "Feldspar", "Clay Minerals", "Muscovite"],
    minUcc: 0.4,
    maxTempC: 250,
    priority: 20,
  },
];

const DEPOSIT_RULES: {
  name: string;
  deposit: DrillCoreInterval["deposit"];
  oreMinerals: string[];
  processes?: string[];
  elements: { symbol: string; minEnrichment: number }[];
  maxTempC?: number;
  maxPressureGPa?: number;
  priority: number;
}[] = [
  {
    name: "Porphyry Cu-Mo-Au",
    deposit: "PorphyryCu",
    oreMinerals: ["Chalcopyrite", "Bornite", "Molybdenite", "Pyrite"],
    processes: ["emplacement"],
    elements: [{ symbol: "Cu", minEnrichment: 1.3 }],
    priority: 100,
  },
  {
    name: "Hydrothermal Cu-Zn Vein",
    deposit: "HydrothermalVein",
    oreMinerals: ["Chalcopyrite", "Sphalerite", "Pyrite", "Galena"],
    processes: ["precipitation"],
    elements: [{ symbol: "Cu", minEnrichment: 1.3 }],
    priority: 95,
  },
  {
    name: "Epithermal Au-Ag Vein",
    deposit: "HydrothermalVein",
    oreMinerals: ["Electrum", "Native Gold", "Argentite", "Quartz"],
    processes: ["precipitation", "leaching"],
    elements: [{ symbol: "Au", minEnrichment: 1.5 }],
    maxTempC: 350,
    maxPressureGPa: 0.2,
    priority: 90,
  },
  {
    name: "Volcanogenic Massive Sulfide",
    deposit: "HydrothermalVein",
    oreMinerals: ["Pyrite", "Chalcopyrite", "Sphalerite", "Barite"],
    processes: ["precipitation"],
    elements: [
      { symbol: "Zn", minEnrichment: 1.4 },
      { symbol: "Cu", minEnrichment: 1.2 },
    ],
    maxTempC: 400,
    priority: 85,
  },
  {
    name: "Magmatic Ni-Cu-PGE",
    deposit: "MagmaticNiCu",
    oreMinerals: ["Pentlandite", "Pyrrhotite", "Chalcopyrite", "Sperrylite"],
    elements: [{ symbol: "Ni", minEnrichment: 1.3 }],
    priority: 80,
  },
  {
    name: "LCT Rare-Metal Pegmatite",
    deposit: "PegmatiteRareMetal",
    oreMinerals: ["Spodumene", "Lepidolite", "Monazite", "Beryl"],
    elements: [{ symbol: "La", minEnrichment: 1.5 }],
    priority: 75,
  },
  {
    name: "IOCG & Uranium Vein",
    deposit: "PegmatiteRareMetal",
    oreMinerals: ["Uraninite", "Hematite", "Chalcopyrite", "Magnetite"],
    elements: [{ symbol: "U", minEnrichment: 1.5 }],
    priority: 70,
  },
  {
    name: "Heavy-Mineral Placer",
    deposit: "PlacerConcentration",
    oreMinerals: ["Zircon", "Rutile", "Ilmenite", "Monazite"],
    processes: ["erosion", "diffusion"],
    elements: [{ symbol: "Zr", minEnrichment: 1.25 }],
    maxTempC: 150,
    maxPressureGPa: 0.05,
    priority: 40,
  },
];

/// Top-down drill-core P-T facies, rock assemblage and metallogenic deposit classification.
export function sampleDrillCore(
  subcell: LocalSubcell,
  surfaceTempC: number,
  run: Run,
): DrillCoreInterval[] {
  const topDown = subcell.strata.slice().reverse();
  const area = Math.max(1, subcell.areaM2);
  let massAboveKg = 0;

  const enrichmentRatio = (layer: Layer, sym: string) => {
    const idx = run.data.element_order.indexOf(sym);
    if (idx < 0) return 1;
    const entry = run.data.elements[sym];
    const total = sum(layer.kg);
    if (
      !entry ||
      total <= 0 ||
      dot(layer.kg, entry.known) < total * (1 - 1e-10)
    )
      return 1;
    const expected = dot(layer.kg, entry.fractions);
    return expected > 0 ? run.amount(layer, idx) / expected : 1;
  };

  return topDown.map((st) => {
    const m = sum(st.layer.kg);
    const midMassKg = massAboveKg + 0.5 * m;
    massAboveKg += m;
    const pressureGPa = (midMassKg / area) * 9.81 * 1e-9;
    const midDepthKm = 0.5 * (st.topDepthKm + st.bottomDepthKm);
    const temperatureC = surfaceTempC + 25 * midDepthKm;
    let facies: DrillCoreInterval["facies"] = "Unmetamorphosed";
    if (temperatureC < 150 || pressureGPa < 0.05) facies = "Unmetamorphosed";
    else if (temperatureC >= 480 && pressureGPa >= 1.2) facies = "Eclogite";
    else if (temperatureC < 480 && pressureGPa >= 0.6) facies = "Blueschist";
    else if (temperatureC < 280 && pressureGPa < 0.4) facies = "Zeolite";
    else if (temperatureC < 500) facies = "Greenschist";
    else if (temperatureC < 700) facies = "Amphibolite";
    else facies = "Granulite";

    const ev = run.byId.get(st.layer.origin);
    const proc = ev?.process;
    const fUcc = m > 0 ? st.layer.kg[0] / m : 0;
    const fLcc = m > 0 ? st.layer.kg[1] / m : 0;
    const fMorb = m > 0 ? st.layer.kg[2] / m : 0;

    let lithology: DrillCoreInterval["lithology"] = "SedimentaryFelsic";
    let rockName = "Mixed Crustal Rock";
    let minerals = ["Plagioclase", "Quartz"];
    if (proc === "precipitation") {
      lithology = "HydrothermalVeinRock";
      rockName = "Quartz-Sulfide Hydrothermal Vein";
      minerals = ["Quartz", "Pyrite", "Chalcopyrite"];
    } else if (m > 0) {
      if (fMorb >= 0.5)
        lithology =
          proc === "emplacement" || facies !== "Unmetamorphosed"
            ? "Gabbroic"
            : "Basaltic";
      else if (fUcc >= fLcc)
        lithology =
          proc === "emplacement"
            ? "Granitic"
            : facies === "Amphibolite" ||
                facies === "Granulite" ||
                facies === "Eclogite"
              ? "MetamorphicGneiss"
              : "SedimentaryFelsic";
      else
        lithology =
          facies !== "Unmetamorphosed" ? "MetamorphicGneiss" : "Granitic";
    }

    let bestRock: (typeof ROCK_RULES)[number] | undefined;
    for (const rule of ROCK_RULES) {
      if (bestRock && rule.priority < bestRock.priority) continue;
      if (rule.processes && (!proc || !rule.processes.includes(proc))) continue;
      if (rule.minUcc !== undefined && fUcc < rule.minUcc) continue;
      if (rule.minLcc !== undefined && fLcc < rule.minLcc) continue;
      if (rule.minMorb !== undefined && fMorb < rule.minMorb) continue;
      if (rule.maxMorb !== undefined && fMorb > rule.maxMorb) continue;
      if (rule.minTempC !== undefined && temperatureC < rule.minTempC) continue;
      if (rule.maxTempC !== undefined && temperatureC > rule.maxTempC) continue;
      if (
        rule.minPressureGPa !== undefined &&
        pressureGPa < rule.minPressureGPa
      )
        continue;
      if (
        rule.maxPressureGPa !== undefined &&
        pressureGPa > rule.maxPressureGPa
      )
        continue;
      bestRock = rule;
    }
    if (bestRock) {
      lithology = bestRock.lithology;
      rockName = bestRock.name;
      minerals = bestRock.minerals;
    }

    const rCu = enrichmentRatio(st.layer, "Cu");
    const rNi = enrichmentRatio(st.layer, "Ni");
    const rLa = enrichmentRatio(st.layer, "La");
    const rU = enrichmentRatio(st.layer, "U");
    let enrichmentFactor = Math.max(1, rCu, rNi, rLa, rU);
    let deposit: DrillCoreInterval["deposit"] = "UnenrichedHost";
    let depositName = "Unenriched Host";
    let oreMinerals: string[] = [];

    if (st.layer.elements_kg) {
      let bestDep: (typeof DEPOSIT_RULES)[number] | undefined;
      let peak = 1;
      for (const rule of DEPOSIT_RULES) {
        if (bestDep && rule.priority < bestDep.priority) continue;
        if (rule.processes && (!proc || !rule.processes.includes(proc)))
          continue;
        if (rule.maxTempC !== undefined && temperatureC > rule.maxTempC)
          continue;
        if (
          rule.maxPressureGPa !== undefined &&
          pressureGPa > rule.maxPressureGPa
        )
          continue;
        let ok = true;
        let rulePeak = 1;
        for (const el of rule.elements) {
          const r = enrichmentRatio(st.layer, el.symbol);
          if (r < el.minEnrichment) {
            ok = false;
            break;
          }
          rulePeak = Math.max(rulePeak, r);
        }
        if (ok) {
          bestDep = rule;
          peak = rulePeak;
        }
      }
      if (bestDep) {
        deposit = bestDep.deposit;
        depositName = bestDep.name;
        oreMinerals = bestDep.oreMinerals;
        enrichmentFactor = Math.max(enrichmentFactor, peak);
      } else if (enrichmentFactor >= 1.25) {
        deposit = "PlacerConcentration";
        depositName = "Heavy-Mineral Placer";
        oreMinerals = ["Zircon", "Rutile", "Ilmenite"];
      }
    }

    return {
      topDepthMeters: st.topDepthKm * 1000,
      bottomDepthMeters: st.bottomDepthKm * 1000,
      temperatureC,
      pressureGPa,
      facies,
      lithology,
      deposit,
      enrichmentFactor,
      rockName,
      minerals,
      depositName,
      oreMinerals,
    };
  });
}

function terrainHash01(
  seed: number,
  cell: number,
  ix: number,
  iy: number,
  channel: number,
) {
  let x =
    Math.imul(seed ^ (cell + 1), 0x9e3779b1) ^
    Math.imul(ix + 17, 0x85ebca6b) ^
    Math.imul(iy + 31, 0xc2b2ae35) ^
    Math.imul(channel + 7, 0x27d4eb2f);
  x ^= x >>> 15;
  x = Math.imul(x, 0x85ebca6b);
  x ^= x >>> 13;
  x = Math.imul(x, 0xc2b2ae35);
  x ^= x >>> 16;
  return (x >>> 0) / 4294967296;
}

const LITHOLOGY_ROUGHNESS: Record<DrillCoreInterval["lithology"], number> = {
  SedimentaryFelsic: 0.35,
  Basaltic: 0.7,
  Gabbroic: 0.9,
  Granitic: 1.05,
  MetamorphicGneiss: 1.2,
  HydrothermalVeinRock: 1.1,
};

export const BIOME_KEYS = [
  "ice_sheet",
  "polar_tundra",
  "boreal_taiga",
  "temperate_rainforest",
  "temperate_forest",
  "temperate_steppe",
  "mediterranean_scrub",
  "subtropical_desert",
  "tropical_savanna",
  "tropical_rainforest",
  "coastal_shelf",
  "deep_ocean",
];

export const BIOME_NAMES = [
  "Glacial Ice Sheet",
  "Alpine & Polar Tundra",
  "Boreal Taiga",
  "Temperate Rainforest",
  "Temperate Forest",
  "Temperate Steppe",
  "Mediterranean Scrub",
  "Subtropical Desert",
  "Tropical Savanna",
  "Tropical Rainforest",
  "Coastal Shelf",
  "Deep Ocean",
];

export function classifyBiomeId(
  tempC: number,
  precipMYr: number,
  elevM: number,
  slopeRad = 0,
): number {
  if (elevM < -200) return 11;
  if (elevM < 0) return 10;
  if (tempC < -2 || (elevM > 4200 && tempC < 2)) return 0;
  if (tempC < 3.5 || slopeRad > 0.65) return 1;
  if (tempC < 8.5) return precipMYr >= 0.32 ? 2 : 5;
  if (tempC < 19) {
    if (precipMYr >= 1.55) return 3;
    if (precipMYr >= 0.72) return 4;
    if (tempC >= 12 && precipMYr >= 0.35) return 6;
    return precipMYr >= 0.25 ? 5 : 7;
  }
  if (precipMYr >= 1.55) return 9;
  if (precipMYr >= 0.42) return 8;
  return 7;
}

export function buildLowPolyTerrain(
  run: Run,
  cell: number,
  resolution = 16,
  evolve = false,
  seed = 1,
): LowPolyTerrainView {
  const mesh = run.data.mesh;
  if (!mesh?.overlaps) throw Error("Missing fixed mesh for low-poly terrain.");
  const surface = run.surface();
  const radiusM = run.data.configuration.radius_km * 1000;
  const c0 = mesh.centers[cell];
  const f = localFrame(c0);
  const coarseElev = surface.cells[cell].elevationMeters;
  const iceThick = surface.cells[cell].iceThicknessMeters;

  let xx = 0,
    xy = 0,
    yy = 0,
    bx = 0,
    by = 0;
  for (const [a, b] of mesh.edges) {
    const nb = a === cell ? b : b === cell ? a : -1;
    if (nb < 0) continue;
    const cN = mesh.centers[nb];
    const dc: Vec = [
      (cN[0] - c0[0]) * radiusM,
      (cN[1] - c0[1]) * radiusM,
      (cN[2] - c0[2]) * radiusM,
    ];
    const de = dot(dc, f.east),
      dn = dot(dc, f.north);
    const d2 = de * de + dn * dn;
    if (!(d2 > 0)) continue;
    const w = 1 / d2;
    const dz = surface.cells[nb].elevationMeters - coarseElev;
    xx += w * de * de;
    xy += w * de * dn;
    yy += w * dn * dn;
    bx += w * de * dz;
    by += w * dn * dz;
  }
  const det = xx * yy - xy * xy;
  const slopeE = det > 1e-24 * (xx + yy + 1) ? (yy * bx - xy * by) / det : 0;
  const slopeN = det > 1e-24 * (xx + yy + 1) ? (xx * by - xy * bx) / det : 0;

  let chunk = run.subdivideCell(cell, 4);
  if (evolve) {
    chunk = evolveLocalLandscape(chunk, {
      precipitationMetersYr: surface.cells[cell].precipitationMetersYr,
      seaLevelMeters: 0,
    }).chunk;
  }
  const subcells = chunk.subcells;
  let minE = Infinity,
    maxE = -Infinity,
    minN = Infinity,
    maxN = -Infinity,
    meanSubSurf = 0,
    areaSum = 0;
  const tags = subcells.map((sub) => {
    const eM = sub.eastKm * 1000,
      nM = sub.northKm * 1000;
    minE = Math.min(minE, eM);
    maxE = Math.max(maxE, eM);
    minN = Math.min(minN, nM);
    maxN = Math.max(maxN, nM);
    meanSubSurf += sub.areaM2 * (sub.surfaceKm * 1000);
    areaSum += sub.areaM2;
    const top = sampleDrillCore(sub, surface.cells[cell].temperatureC, run)[0];
    return {
      eM,
      nM,
      surfM: sub.surfaceKm * 1000,
      rockName: top?.rockName ?? "Basaltic Crust",
      lithology: top?.lithology ?? ("Basaltic" as const),
      facies: top?.facies ?? ("Unmetamorphosed" as const),
      deposit: top?.deposit ?? ("UnenrichedHost" as const),
      depositName: top?.depositName ?? "Unenriched Host",
      roughness: LITHOLOGY_ROUGHNESS[top?.lithology ?? "Basaltic"],
      isOutcrop:
        Boolean(sub.strata.at(-1)?.layer.origin) ||
        top?.lithology !== "SedimentaryFelsic",
      plateBoundary: sub.plateBoundary,
    };
  });
  meanSubSurf = areaSum > 0 ? meanSubSurf / areaSum : 0;

  const half = 0.5 * Math.sqrt(Math.max(1, chunk.areaM2));
  if (!(maxE - minE > 1)) {
    minE = (subcells[0]?.eastKm ?? 0) * 1000 - half;
    maxE = (subcells[0]?.eastKm ?? 0) * 1000 + half;
  }
  if (!(maxN - minN > 1)) {
    minN = (subcells[0]?.northKm ?? 0) * 1000 - half;
    maxN = (subcells[0]?.northKm ?? 0) * 1000 + half;
  }

  const R = resolution;
  const stride = R + 1;
  const spanE = maxE - minE,
    spanN = maxN - minN;
  const stepE = spanE / R,
    stepN = spanN / R;
  const invSigma2 =
    1 / Math.max(1, chunk.areaM2 / Math.max(1, subcells.length));
  const vertices: LowPolyVertex[] = [];
  let minZ = Infinity,
    maxZ = -Infinity;

  for (let iy = 0; iy <= R; iy++) {
    for (let ix = 0; ix <= R; ix++) {
      const boundary = ix === 0 || ix === R || iy === 0 || iy === R;
      let e = minE + (ix / R) * spanE;
      let n = minN + (iy / R) * spanN;
      if (!boundary) {
        e += (2 * terrainHash01(seed, cell, ix, iy, 1) - 1) * 0.28 * stepE;
        n += (2 * terrainHash01(seed, cell, ix, iy, 2) - 1) * 0.28 * stepN;
      }
      let wSum = 0,
        reliefSum = 0,
        roughSum = 0;
      for (const tg of tags) {
        const de = e - tg.eM,
          dn = n - tg.nM;
        const w = Math.exp(-0.5 * (de * de + dn * dn) * invSigma2);
        wSum += w;
        reliefSum += w * (tg.surfM - meanSubSurf);
        roughSum += w * tg.roughness;
      }
      const detail = wSum > 0 ? reliefSum / wSum : 0;
      const rough = wSum > 0 ? roughSum / wSum : 0.6;
      const facet = (2 * terrainHash01(seed, cell, ix, iy, 3) - 1) * 18 * rough;
      const elev = coarseElev + slopeE * e + slopeN * n + detail + facet;
      minZ = Math.min(minZ, elev);
      maxZ = Math.max(maxZ, elev);
      vertices.push({
        eastMeters: e,
        northMeters: n,
        elevationMeters: elev,
        boundary,
      });
    }
  }

  const triangles: LowPolyTriangle[] = [];
  const rockCounts = new Map<string, number>();
  let slopeSum = 0,
    riverCount = 0,
    coastalCount = 0;

  const nVerts = vertices.length;
  const downV = new Int32Array(nVerts).fill(-1);
  const slopeV = new Float64Array(nVerts);
  const drainArea = new Float64Array(nVerts).fill(stepE * stepN);
  const dischargeV = new Float64Array(nVerts);
  const shoreV = new Uint8Array(nVerts);
  const cellPrecip = surface.cells[cell].precipitationMetersYr;
  const cellTemp = surface.cells[cell].temperatureC;

  for (let iy = 0; iy <= R; iy++) {
    for (let ix = 0; ix <= R; ix++) {
      const idx = iy * stride + ix;
      const v = vertices[idx];
      if (v.elevationMeters < 0) continue;
      let bestS = 0;
      for (let dy = -1; dy <= 1; dy++) {
        for (let dx = -1; dx <= 1; dx++) {
          if (dx === 0 && dy === 0) continue;
          const nxIdx = ix + dx,
            nyIdx = iy + dy;
          if (nxIdx < 0 || nxIdx > R || nyIdx < 0 || nyIdx > R) continue;
          const nb = nyIdx * stride + nxIdx;
          if (vertices[nb].elevationMeters < 0) shoreV[idx] = 1;
          const dist = Math.hypot(
            vertices[nb].eastMeters - v.eastMeters,
            vertices[nb].northMeters - v.northMeters,
          );
          if (!(dist > 0)) continue;
          const s = (v.elevationMeters - vertices[nb].elevationMeters) / dist;
          if (s > bestS) {
            bestS = s;
            downV[idx] = nb;
          }
        }
      }
      slopeV[idx] = bestS;
    }
  }
  const vOrder = Array.from({ length: nVerts }, (_, i) => i).sort(
    (a, b) => vertices[b].elevationMeters - vertices[a].elevationMeters,
  );
  for (const idx of vOrder) {
    if (downV[idx] >= 0) drainArea[downV[idx]] += drainArea[idx];
    dischargeV[idx] = (drainArea[idx] * cellPrecip) / 31557600;
  }
  const maxQ = dischargeV.reduce((a, b) => Math.max(a, b), 0);
  const riverThresh = 0.14 * maxQ;
  const riverV = new Uint8Array(nVerts),
    waterfallV = new Uint8Array(nVerts),
    fanV = new Uint8Array(nVerts);
  for (let idx = 0; idx < nVerts; idx++) {
    if (
      vertices[idx].elevationMeters >= 0 &&
      dischargeV[idx] > riverThresh &&
      riverThresh > 0
    ) {
      riverV[idx] = 1;
      if (slopeV[idx] > 0.08) waterfallV[idx] = 1;
      if (!vertices[idx].boundary && cellPrecip > 0.05) {
        const incise = Math.min(
          35,
          8 * Math.sqrt(dischargeV[idx] / Math.max(1, riverThresh)),
        );
        vertices[idx].elevationMeters = Math.max(
          0.5,
          vertices[idx].elevationMeters - incise,
        );
      }
      if (downV[idx] >= 0 && slopeV[idx] > 0.05 && slopeV[downV[idx]] < 0.015)
        fanV[downV[idx]] = 1;
    }
  }
  minZ = Infinity;
  maxZ = -Infinity;
  for (const v of vertices) {
    minZ = Math.min(minZ, v.elevationMeters);
    maxZ = Math.max(maxZ, v.elevationMeters);
  }

  const pushTri = (a: number, b: number, c: number) => {
    const p0 = vertices[a],
      p1 = vertices[b],
      p2 = vertices[c];
    const ux = p1.eastMeters - p0.eastMeters,
      uy = p1.northMeters - p0.northMeters,
      uz = p1.elevationMeters - p0.elevationMeters;
    const vx = p2.eastMeters - p0.eastMeters,
      vy = p2.northMeters - p0.northMeters,
      vz = p2.elevationMeters - p0.elevationMeters;
    let nx = uy * vz - uz * vy,
      ny = uz * vx - ux * vz,
      nz = ux * vy - uy * vx;
    let i1 = b,
      i2 = c;
    if (nz < 0) {
      nx = -nx;
      ny = -ny;
      nz = -nz;
      i1 = c;
      i2 = b;
    }
    const nLen = Math.hypot(nx, ny, nz) || 1;
    const normal: Vec = [nx / nLen, ny / nLen, nz / nLen];
    const slopeRadians = Math.acos(Math.max(-1, Math.min(1, normal[2])));
    slopeSum += slopeRadians;
    const ce = (p0.eastMeters + p1.eastMeters + p2.eastMeters) / 3;
    const cn = (p0.northMeters + p1.northMeters + p2.northMeters) / 3;
    const cz =
      (p0.elevationMeters + p1.elevationMeters + p2.elevationMeters) / 3;
    let best = 0,
      bestD2 = Infinity;
    tags.forEach((tg, q) => {
      const d2 = (ce - tg.eM) ** 2 + (cn - tg.nM) ** 2;
      if (d2 < bestD2) {
        bestD2 = d2;
        best = q;
      }
    });
    const tg = tags[best];
    rockCounts.set(tg.rockName, (rockCounts.get(tg.rockName) ?? 0) + 1);
    const isWater = cz < 0;
    const isIce = !isWater && iceThick > 1;
    const isRiver =
      !isWater && !isIce && Boolean(riverV[a] || riverV[b] || riverV[c]);
    const isWaterfall =
      isRiver &&
      (Boolean(waterfallV[a] || waterfallV[b] || waterfallV[c]) ||
        slopeRadians > 0.14);
    const isAlluvialFan =
      !isWater && !isIce && Boolean(fanV[a] || fanV[b] || fanV[c]);
    const nearCoast =
      !isWater && !isIce && Boolean(shoreV[a] || shoreV[b] || shoreV[c]);
    const isCoastalCliff =
      nearCoast &&
      (slopeRadians > 0.08 || tg.lithology !== "SedimentaryFelsic");
    const isBeach = nearCoast && !isCoastalCliff;
    if (isRiver) riverCount++;
    if (isCoastalCliff || isBeach) coastalCount++;
    const biomeId = isIce
      ? 0
      : classifyBiomeId(
          cellTemp - 0.0065 * Math.max(0, cz),
          cellPrecip,
          cz,
          slopeRadians,
        );
    const baseSoil =
      biomeId === 9 || biomeId === 3
        ? 1.8
        : biomeId === 4 || biomeId === 5
          ? 1.2
          : 0.35;
    const soilDepthMeters =
      isWater || isIce
        ? 0.05
        : Math.max(
            0.05,
            Math.min(
              3.5,
              baseSoil * (1 - Math.min(0.85, slopeRadians * 1.4)) +
                (isAlluvialFan ? 0.8 : 0),
            ),
          );
    triangles.push({
      v0: a,
      v1: i1,
      v2: i2,
      normal,
      slopeRadians,
      rockName: tg.rockName,
      lithology: tg.lithology,
      facies: tg.facies,
      deposit: tg.deposit,
      depositName: tg.depositName,
      biomeId,
      soilDepthMeters,
      isWater,
      isIce,
      isOutcrop: tg.isOutcrop && !isWater && !isIce,
      isPlateBoundary: tg.plateBoundary,
      isRiver,
      isWaterfall,
      isAlluvialFan,
      isCoastalCliff,
      isBeach,
    });
  };
  for (let iy = 0; iy < R; iy++) {
    for (let ix = 0; ix < R; ix++) {
      const v00 = iy * stride + ix,
        v10 = v00 + 1,
        v01 = (iy + 1) * stride + ix,
        v11 = v01 + 1;
      if ((ix + iy) % 2 === 0) {
        pushTri(v00, v10, v11);
        pushTri(v00, v11, v01);
      } else {
        pushTri(v00, v10, v01);
        pushTri(v10, v11, v01);
      }
    }
  }
  let dominantRock = "Basalt",
    maxCount = -1;
  for (const [name, cnt] of rockCounts) {
    if (cnt > maxCount) {
      maxCount = cnt;
      dominantRock = name;
    }
  }
  return {
    cell,
    resolution: R,
    minElevationMeters: minZ,
    maxElevationMeters: maxZ,
    meanSlopeRadians: triangles.length ? slopeSum / triangles.length : 0,
    dominantRock,
    riverCount,
    coastalCount,
    vertices,
    triangles,
  };
}

export function buildSubsurfacePreview(
  run: Run,
  cell: number,
): SubsurfaceVolumeView {
  const chunk = run.subdivideCell(cell, 4);
  const surfTemp = run.surface().cells[cell]?.temperatureC ?? 15;
  const vertices: SubsurfaceVolumeView["vertices"] = [];
  const triangles: SubsurfaceVolumeView["triangles"] = [];
  let caveChamberCount = 0,
    oreBodyCount = 0;

  const appendBox = (
    cx: number,
    cy: number,
    cz: number,
    hx: number,
    hy: number,
    hz: number,
    isCave: boolean,
  ) => {
    const base = vertices.length;
    const corners: [number, number, number][] = [
      [cx - hx, cy - hy, cz - hz],
      [cx + hx, cy - hy, cz - hz],
      [cx + hx, cy + hy, cz - hz],
      [cx - hx, cy + hy, cz - hz],
      [cx - hx, cy - hy, cz + hz],
      [cx + hx, cy - hy, cz + hz],
      [cx + hx, cy + hy, cz + hz],
      [cx - hx, cy + hy, cz + hz],
    ];
    for (const [x, y, z] of corners)
      vertices.push({ eastMeters: x, northMeters: y, elevationMeters: z });
    const tris = [
      [0, 2, 1],
      [0, 3, 2],
      [4, 5, 6],
      [4, 6, 7],
      [0, 1, 5],
      [0, 5, 4],
      [1, 2, 6],
      [1, 6, 5],
      [2, 3, 7],
      [2, 7, 6],
      [3, 0, 4],
      [3, 4, 7],
    ];
    for (const [a, b, c] of tris) {
      const p0 = vertices[base + a],
        p1 = vertices[base + b],
        p2 = vertices[base + c];
      const n = normalize(
        cross(
          [
            p1.eastMeters - p0.eastMeters,
            p1.northMeters - p0.northMeters,
            p1.elevationMeters - p0.elevationMeters,
          ],
          [
            p2.eastMeters - p0.eastMeters,
            p2.northMeters - p0.northMeters,
            p2.elevationMeters - p0.elevationMeters,
          ],
        ),
      );
      triangles.push({
        v0: base + a,
        v1: base + b,
        v2: base + c,
        normal: n,
        isCave,
      });
    }
  };

  chunk.subcells.forEach((sub, q) => {
    const w = Math.sqrt(Math.max(1, sub.areaM2));
    if (sub.plateBoundary || q % 5 === 0) {
      const zCave = sub.surfaceKm * 1000 - Math.max(40, 80 * sub.thicknessKm);
      appendBox(
        sub.eastKm * 1000,
        sub.northKm * 1000,
        zCave,
        0.16 * w,
        0.12 * w,
        65,
        true,
      );
      caveChamberCount++;
    }
    const core = sampleDrillCore(sub, surfTemp, run);
    core.forEach((iv) => {
      if (
        iv.deposit !== "UnenrichedHost" ||
        iv.lithology === "HydrothermalVeinRock" ||
        iv.lithology === "Granitic"
      ) {
        const zMid =
          sub.surfaceKm * 1000 -
          0.5 * (iv.topDepthMeters + iv.bottomDepthMeters);
        const hz = Math.max(
          20,
          Math.min(400, 0.35 * (iv.bottomDepthMeters - iv.topDepthMeters)),
        );
        appendBox(
          sub.eastKm * 1000,
          sub.northKm * 1000,
          zMid,
          0.25 * w,
          iv.lithology === "HydrothermalVeinRock" ? 0.08 * w : 0.2 * w,
          hz,
          false,
        );
        oreBodyCount++;
      }
    });
  });

  return { cell, caveChamberCount, oreBodyCount, vertices, triangles };
}

export function exportSubsurfaceOBJ(vol: SubsurfaceVolumeView) {
  const lines = [
    `# Derivia 3D Subsurface Caves & Ore Bodies (cell ${vol.cell})`,
  ];
  for (const v of vol.vertices)
    lines.push(`v ${v.eastMeters} ${v.northMeters} ${v.elevationMeters}`);
  for (const tri of vol.triangles)
    lines.push(`vn ${tri.normal[0]} ${tri.normal[1]} ${tri.normal[2]}`);
  lines.push("g karst_caves");
  vol.triangles.forEach((tri, i) => {
    if (tri.isCave) {
      const nIdx = i + 1;
      lines.push(
        `f ${tri.v0 + 1}//${nIdx} ${tri.v1 + 1}//${nIdx} ${tri.v2 + 1}//${nIdx}`,
      );
    }
  });
  lines.push("g ore_bodies");
  vol.triangles.forEach((tri, i) => {
    if (!tri.isCave) {
      const nIdx = i + 1;
      lines.push(
        `f ${tri.v0 + 1}//${nIdx} ${tri.v1 + 1}//${nIdx} ${tri.v2 + 1}//${nIdx}`,
      );
    }
  });
  return lines.join("\n") + "\n";
}

export function exportLowPolyOBJ(terrain: LowPolyTerrainView) {
  const lines = [
    `# Derivia Hierarchical Low-Poly Terrain (cell ${terrain.cell}, resolution ${terrain.resolution})`,
  ];
  for (const v of terrain.vertices)
    lines.push(`v ${v.eastMeters} ${v.northMeters} ${v.elevationMeters}`);
  for (const tri of terrain.triangles)
    lines.push(`vn ${tri.normal[0]} ${tri.normal[1]} ${tri.normal[2]}`);
  terrain.triangles.forEach((tri, i) => {
    const nIdx = i + 1;
    lines.push(
      `f ${tri.v0 + 1}//${nIdx} ${tri.v1 + 1}//${nIdx} ${tri.v2 + 1}//${nIdx}`,
    );
  });
  return lines.join("\n") + "\n";
}

export type PlanetLowPolyMesh = {
  centers: Vec[];
  elevMeters: Float64Array;
  iceMeters: Float64Array;
  isWater: Uint8Array;
  parentCell: Int32Array;
  detailLevel: number;
  radiusMeters: number;
  triangles: [number, number, number][];
};

function smoothNoise3D(x: number, y: number, z: number, seed: number): number {
  const ix = Math.floor(x),
    iy = Math.floor(y),
    iz = Math.floor(z);
  const fx = x - ix,
    fy = y - iy,
    fz = z - iz;
  const u = fx * fx * (3 - 2 * fx),
    v = fy * fy * (3 - 2 * fy),
    w = fz * fz * (3 - 2 * fz);
  const h = (dx: number, dy: number, dz: number) =>
    terrainHash01(seed, ix + dx, iy + dy, iz + dz, 11);
  const c00 = h(0, 0, 0) * (1 - u) + h(1, 0, 0) * u;
  const c10 = h(0, 1, 0) * (1 - u) + h(1, 1, 0) * u;
  const c01 = h(0, 0, 1) * (1 - u) + h(1, 0, 1) * u;
  const c11 = h(0, 1, 1) * (1 - u) + h(1, 1, 1) * u;
  const c0 = c00 * (1 - v) + c10 * v;
  const c1 = c01 * (1 - v) + c11 * v;
  return c0 * (1 - w) + c1 * w;
}

export function buildPlanetLowPoly(
  run: Run,
  detailLevel: 0 | 1 = 0,
): PlanetLowPolyMesh {
  const mesh = run.data.mesh;
  if (!mesh)
    throw Error("Whole-planet 3D mesh requires exported icosphere mesh.");
  const n = mesh.centers.length;
  const radiusMeters = run.data.configuration.radius_km * 1000;
  const baseElev = new Float64Array(n);
  const baseIce = new Float64Array(n);
  const baseWater = new Uint8Array(n);
  const baseDischarge = new Float64Array(n);

  if (mesh.overlaps) {
    const surf = run.surface();
    for (let i = 0; i < n; i++) {
      const c = surf.cells[i];
      baseElev[i] = c.elevationMeters;
      baseIce[i] = c.iceThicknessMeters;
      baseWater[i] = c.waterDepthMeters > 0 ? 1 : 0;
      baseDischarge[i] = c.dischargeM3S;
    }
  } else {
    const frames = run.data.parcels;
    const invRho: Vec = [1 / 2700, 1 / 2900, 1 / 3000];
    for (let i = 0; i < n; i++) {
      const thM = frames[i].crust.reduce(
        (acc, l) => acc + dot(l.kg, invRho) / run.areas[i],
        0,
      );
      baseElev[i] = thM - 12000;
      baseWater[i] = baseElev[i] < 0 ? 1 : 0;
    }
  }

  const adj: Set<number>[] = Array.from({ length: n }, () => new Set<number>());
  for (const [a, b] of mesh.edges) {
    adj[a].add(b);
    adj[b].add(a);
  }
  const coarseTris: [number, number, number][] = [];
  for (let a = 0; a < n; a++) {
    const nbs = Array.from(adj[a]).filter((nb) => nb > a);
    nbs.sort((x, y) => x - y);
    for (let i = 0; i < nbs.length; i++) {
      const b = nbs[i];
      for (let j = i + 1; j < nbs.length; j++) {
        const c = nbs[j];
        if (!adj[b].has(c)) continue;
        const pa = mesh.centers[a],
          pb = mesh.centers[b],
          pc = mesh.centers[c];
        const nrm = cross(
          [pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2]],
          [pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2]],
        );
        const cx = pa[0] + pb[0] + pc[0],
          cy = pa[1] + pb[1] + pc[1],
          cz = pa[2] + pb[2] + pc[2];
        if (nrm[0] * cx + nrm[1] * cy + nrm[2] * cz >= 0) {
          coarseTris.push([a, b, c]);
        } else {
          coarseTris.push([a, c, b]);
        }
      }
    }
  }

  if (detailLevel === 0) {
    const parentCell = new Int32Array(n);
    for (let i = 0; i < n; i++) parentCell[i] = i;
    return {
      centers: mesh.centers,
      elevMeters: baseElev,
      iceMeters: baseIce,
      isWater: baseWater,
      parentCell,
      detailLevel: 0,
      radiusMeters,
      triangles: coarseTris,
    };
  }

  const centers: Vec[] = [...mesh.centers];
  const elevList: number[] = Array.from(baseElev);
  const iceList: number[] = Array.from(baseIce);
  const waterList: number[] = Array.from(baseWater);
  const parentList: number[] = Array.from({ length: n }, (_, i) => i);
  const seed = run.data.configuration.seed;
  const edgeMid = new Map<string, number>();

  const getMid = (u: number, v: number) => {
    const lo = u < v ? u : v;
    const hi = u < v ? v : u;
    const key = `${lo}_${hi}`;
    const cached = edgeMid.get(key);
    if (cached !== undefined) return cached;

    const pu = centers[u],
      pv = centers[v];
    const mid = normalize([pu[0] + pv[0], pu[1] + pv[1], pu[2] + pv[2]]);
    const waterMid = baseWater[u] === 1 && baseWater[v] === 1 ? 1 : 0;
    const avgE = 0.5 * (baseElev[u] + baseElev[v]);
    const avgIce = 0.5 * (baseIce[u] + baseIce[v]);
    const slopeDiff = Math.abs(baseElev[u] - baseElev[v]);
    const n1 = smoothNoise3D(mid[0] * 14, mid[1] * 14, mid[2] * 14, seed);
    const n2 = smoothNoise3D(mid[0] * 29, mid[1] * 29, mid[2] * 29, seed + 17);
    const ridged = 2 * (1 - Math.abs(2 * n1 - 1)) - 1;
    const fbm = 0.65 * ridged + 0.35 * (2 * n2 - 1);
    const valley =
      !waterMid && (baseDischarge[u] > 200 || baseDischarge[v] > 200)
        ? -Math.min(350, 0.25 * Math.max(slopeDiff, 400))
        : 0;
    const amp = waterMid
      ? Math.min(450, 120 + 0.15 * slopeDiff)
      : Math.min(1800, 220 + 0.38 * slopeDiff + 0.22 * Math.max(0, avgE));
    const idx = centers.length;
    centers.push(mid);
    elevList.push(avgE + fbm * amp + valley);
    iceList.push(avgIce);
    waterList.push(waterMid);
    parentList.push(baseElev[u] >= baseElev[v] ? u : v);
    edgeMid.set(key, idx);
    return idx;
  };

  const triangles: [number, number, number][] = [];
  for (const [a, b, c] of coarseTris) {
    const ab = getMid(a, b);
    const bc = getMid(b, c);
    const ca = getMid(c, a);
    triangles.push([a, ab, ca], [ab, b, bc], [ca, bc, c], [ab, bc, ca]);
  }
  return {
    centers,
    elevMeters: Float64Array.from(elevList),
    iceMeters: Float64Array.from(iceList),
    isWater: Uint8Array.from(waterList),
    parentCell: Int32Array.from(parentList),
    detailLevel: 1,
    radiusMeters,
    triangles,
  };
}

export function exportPlanetLowPolyOBJ(
  mesh: PlanetLowPolyMesh,
  exaggeration = 18,
  showOcean = true,
) {
  const n = mesh.centers.length;
  const vertsKm: Vec[] = new Array(n);
  for (let i = 0; i < n; i++) {
    const effElev =
      showOcean && mesh.isWater[i] ? 0 : mesh.elevMeters[i] + mesh.iceMeters[i];
    const rKm =
      Math.max(
        0.2 * mesh.radiusMeters,
        mesh.radiusMeters + exaggeration * effElev,
      ) * 0.001;
    const c = mesh.centers[i];
    vertsKm[i] = [c[0] * rKm, c[1] * rKm, c[2] * rKm];
  }
  const lines = [
    `# Derivia Whole-Planet Low-Poly Mesh (triangles ${mesh.triangles.length}, exaggeration ${exaggeration}x)`,
  ];
  for (const v of vertsKm) lines.push(`v ${v[0]} ${v[1]} ${v[2]}`);
  const triNormals: Vec[] = [];
  for (const [a, b, c] of mesh.triangles) {
    const pa = vertsKm[a],
      pb = vertsKm[b],
      pc = vertsKm[c];
    const nrm = normalize(
      cross(
        [pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2]],
        [pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2]],
      ),
    );
    triNormals.push(nrm);
    lines.push(`vn ${nrm[0]} ${nrm[1]} ${nrm[2]}`);
  }
  const emitGroup = (name: string, wantOcean: boolean) => {
    lines.push(`g ${name}`);
    mesh.triangles.forEach(([a, b, c], idx) => {
      const isOc =
        mesh.isWater[a] === 1 && mesh.isWater[b] === 1 && mesh.isWater[c] === 1;
      if (isOc !== wantOcean) return;
      const nIdx = idx + 1;
      lines.push(`f ${a + 1}//${nIdx} ${b + 1}//${nIdx} ${c + 1}//${nIdx}`);
    });
  };
  emitGroup("land", false);
  emitGroup("ocean", true);
  return lines.join("\n") + "\n";
}
