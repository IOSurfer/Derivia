import {
  dot,
  sum,
  type Parcel,
  type Stack,
  type Layer,
  type Run,
} from "./model.ts";
export const labels = {
  thickness: "Crust thickness",
  elevation: "Isostatic elevation",
  precipitation: "Precipitation",
  moisture: "Soil moisture & humidity",
  pressure: "Surface pressure",
  snow: "Snowpack & glacier",
  groundwater: "Groundwater storage",
  lakes: "Dynamic lakes",
  temperature: "Surface temperature",
  temp_anomaly: "Thermal anomaly",
  ocean_current: "Ocean currents",
  vertical_wind: "3-cell vertical air",
  discharge: "River discharge",
  biome: "Biomes",
  npp: "Net primary productivity",
  biomass: "Standing biomass",
  soil: "Soil depth",
  civ: "Civilizations",
  exploration: "Exploration tiers",
  wildness: "Wildness / Civilization",
  artifacts: "Artifact potential",
  plate: "Plate identity",
  rate: "Plate speed",
  chemistry: "Element abundance",
  inventory: "Reservoir mass",
  layers: "Layer count",
  activity: "Event frequency",
  magnetic: "Magnetic intensity",
};
export type Field = keyof typeof labels;
export interface Options {
  field: Field;
  stack: Stack;
  element: number;
  process: string;
  seasonMonth?: number;
  civHistoryIndex?: number;
}
export const pretty = (n: number) =>
  !Number.isFinite(n)
    ? "—"
    : n === 0
      ? "0"
      : Math.abs(n) < 0.01 || Math.abs(n) >= 1e5
        ? n.toExponential(2)
        : String(+n.toPrecision(4));
export const thickness = (l: Layer, area: number) =>
  dot(l.kg, [1 / 2700, 1 / 2900, 1 / 3000]) / area / 1000;
export function composition(run: Run, layers: Layer[], index: number) {
  let total = 0,
    covered = 0,
    known = 0;
  const mask = run.data.elements[run.data.element_order[index]].known;
  for (const l of layers) {
    total += sum(l.kg);
    covered += dot(l.kg, mask);
    known += run.amount(l, index);
  }
  return {
    ppm: total && covered >= total * (1 - 1e-10) ? (1e6 * known) / total : NaN,
    covered: total ? covered / total : 0,
    known,
    total,
  };
}
export const plates = [
  "#57b4ac",
  "#e7a66c",
  "#809dd9",
  "#c48bbd",
  "#a0bb76",
  "#d57c66",
  "#7485af",
  "#6db6d6",
  "#e3c977",
  "#bb8092",
  "#87a77e",
  "#b59ad8",
  "#479696",
  "#d89649",
];
const terrain = [
  "#0a2440",
  "#195889",
  "#278ba0",
  "#7fc1b4",
  "#ded499",
  "#d69257",
  "#9c5437",
  "#fff1d8",
];
const heat = [
  "#162b42",
  "#354f75",
  "#367996",
  "#3fa39d",
  "#93c383",
  "#f6da84",
  "#ff995a",
];
const diverging = [
  "#1d4e89",
  "#4c8cc5",
  "#a9d0eb",
  "#eef4f8",
  "#f7b799",
  "#e06d53",
  "#9e2420",
];
const BIOME_PALETTE = [
  "#e6f5ff",
  "#92a286",
  "#38624c",
  "#2a7648",
  "#529252",
  "#a8b262",
  "#929854",
  "#d8ba7a",
  "#b6ae4e",
  "#207e3a",
  "#2e94b2",
  "#124276",
];
const EXPLORATION_PALETTE = ["#1e2633", "#4c6a84", "#6fb39a", "#f2cf66"];
export function values(
  run: Run,
  frame: Parcel[],
  step: number,
  o: Options,
  areas = run.areas,
) {
  const counts = new Uint32Array(frame.length);
  for (const e of run.byStep[step])
    if (!o.process || o.process === e.process) {
      counts[e.from]++;
      if (e.to !== e.from) counts[e.to]++;
    }
  const surf =
    areas === run.areas &&
    frame.length === run.data.parcels.length &&
    Boolean(run.data.surface) &&
    [
      "elevation",
      "precipitation",
      "moisture",
      "pressure",
      "snow",
      "groundwater",
      "lakes",
      "temperature",
      "temp_anomaly",
      "ocean_current",
      "vertical_wind",
      "discharge",
      "biome",
      "npp",
      "biomass",
      "soil",
      "civ",
      "exploration",
      "wildness",
      "artifacts",
    ].includes(o.field)
      ? run.surface()
      : undefined;
  const eras =
    surf &&
    Boolean(run.data.eras) &&
    [
      "biome",
      "npp",
      "biomass",
      "soil",
      "moisture",
      "pressure",
      "snow",
      "groundwater",
      "lakes",
      "civ",
      "exploration",
      "wildness",
      "artifacts",
      "temperature",
      "precipitation",
      "discharge",
      "vertical_wind",
      "ocean_current",
    ].includes(o.field)
      ? run.eras()
      : undefined;
  const sm =
    eras &&
    o.seasonMonth != null &&
    o.seasonMonth >= 0 &&
    o.seasonMonth < eras.finalYear.length
      ? eras.finalYear[o.seasonMonth]
      : undefined;
  const civHistFrame =
    eras &&
    o.civHistoryIndex != null &&
    o.civHistoryIndex >= 0 &&
    o.civHistoryIndex < eras.civHistory.length
      ? eras.civHistory[o.civHistoryIndex]
      : undefined;
  const data = frame.map((p, i) => {
    const stack = p[o.stack];
    switch (o.field) {
      case "plate":
        return p.plate;
      case "biome":
        return eras ? eras.biomeIds[i] : NaN;
      case "npp":
        return sm ? sm.harvest[i] : eras ? eras.nppKgCM2Yr[i] : NaN;
      case "biomass":
        return eras ? eras.biomassKgCM2[i] : NaN;
      case "soil":
        return eras ? eras.soilDepthMeters[i] : NaN;
      case "moisture":
        return sm
          ? sm.soilMoisture[i]
          : eras && eras.finalYear.length
            ? eras.finalYear.reduce((s, m) => s + m.soilMoisture[i], 0) /
              eras.finalYear.length
            : surf
              ? surf.cells[i].waterDepthMeters > 0
                ? 1
                : Math.min(0.95, 0.45 * surf.cells[i].precipitationMetersYr)
              : NaN;
      case "pressure":
        return sm?.surfacePressureHPa
          ? sm.surfacePressureHPa[i]
          : surf
            ? surf.cells[i].surfacePressureHPa
            : NaN;
      case "snow":
        return sm?.snowDepthM
          ? sm.snowDepthM[i]
          : eras && eras.finalYear.length && eras.finalYear[0].snowDepthM
            ? eras.finalYear.reduce((s, m) => s + (m.snowDepthM?.[i] ?? 0), 0) /
              eras.finalYear.length
            : surf
              ? surf.cells[i].iceThicknessMeters
              : NaN;
      case "groundwater":
        return surf && surf.cells[i].waterDepthMeters === 0
          ? sm?.groundwaterM
            ? sm.groundwaterM[i]
            : eras && eras.finalYear.length && eras.finalYear[0].groundwaterM
              ? eras.finalYear.reduce(
                  (s, m) => s + (m.groundwaterM?.[i] ?? 0),
                  0,
                ) / eras.finalYear.length
              : NaN
          : NaN;
      case "lakes":
        return surf && surf.cells[i].waterDepthMeters === 0
          ? sm?.lakeDepthM
            ? sm.lakeDepthM[i]
            : eras && eras.finalYear.length && eras.finalYear[0].lakeDepthM
              ? eras.finalYear.reduce(
                  (s, m) => s + (m.lakeDepthM?.[i] ?? 0),
                  0,
                ) / eras.finalYear.length
              : surf.cells[i].lakeDepthMeters
          : NaN;
      case "civ": {
        const owner = civHistFrame
          ? (civHistFrame.ownerFaction[i] ?? -1)
          : eras
            ? eras.ownerFaction[i]
            : -1;
        return eras
          ? owner >= 0
            ? owner
            : surf!.cells[i].waterDepthMeters > 0
              ? -2
              : -1
          : NaN;
      }
      case "wildness":
        return eras && surf!.cells[i].waterDepthMeters === 0
          ? eras.wildnessIndex[i]
          : NaN;
      case "exploration":
        return eras ? eras.maxExplorationTier[i] : NaN;
      case "artifacts":
        return eras && surf!.cells[i].waterDepthMeters === 0
          ? eras.artifactDensity[i]
          : NaN;
      case "thickness":
        return p.crust.reduce((v, l) => v + thickness(l, areas[i]), 0);
      case "elevation":
        return surf
          ? surf.cells[i].elevationMeters
          : p.crust.reduce((v, l) => v + thickness(l, areas[i]), 0) * 1000 -
              12000;
      case "precipitation":
        return sm
          ? sm.precipMYr[i]
          : surf
            ? surf.cells[i].precipitationMetersYr
            : NaN;
      case "temperature":
        return sm ? sm.tempC[i] : surf ? surf.cells[i].temperatureC : NaN;
      case "temp_anomaly":
        return surf ? surf.cells[i].temperatureAnomalyC : NaN;
      case "ocean_current":
        return surf
          ? surf.cells[i].waterDepthMeters > 0
            ? Math.hypot(...surf.cells[i].oceanCurrentMS) *
              (sm ? sm.oceanCurrentScale[i] : 1)
            : NaN
          : NaN;
      case "vertical_wind":
        return sm
          ? sm.verticalWindMS[i] * 1000
          : surf
            ? surf.cells[i].verticalWindMS * 1000
            : NaN;
      case "discharge":
        return surf
          ? surf.cells[i].waterDepthMeters > 0
            ? NaN
            : sm
              ? sm.runoffM3S[i]
              : surf.cells[i].dischargeM3S
          : NaN;
      case "chemistry":
        return composition(run, stack, o.element).ppm;
      case "layers":
        return stack.length;
      case "inventory":
        return stack.reduce((v, l) => v + sum(l.kg), 0);
      case "activity":
        return counts[i];
      case "magnetic":
        return step === run.data.configuration.steps
          ? Math.hypot(...p.field_nT) / 1000
          : NaN;
      case "rate": {
        const w = run.data.omega_rad_myr[p.plate];
        return (
          (Math.sqrt(Math.max(0, dot(w, w) - dot(w, p.normal) ** 2)) *
            run.data.configuration.radius_km) /
          10
        );
      }
    }
  });
  const unit = {
    plate: "ID",
    thickness: "km",
    elevation: "m",
    precipitation: "m/yr",
    moisture: "frac",
    pressure: "hPa",
    snow: "m",
    groundwater: "m",
    lakes: "m",
    temperature: "°C",
    temp_anomaly: "°C",
    ocean_current: "m/s",
    vertical_wind: "mm/s",
    discharge: "m³/s",
    biome: "biome",
    npp: "kg C/m²/yr",
    biomass: "kg C/m²",
    soil: "m",
    civ: "polity",
    exploration: "tier",
    wildness: "idx",
    artifacts: "idx",
    chemistry: "ppm",
    layers: "layers",
    inventory: "kg",
    activity: "events / step",
    magnetic: "µT",
    rate: "cm/yr",
  }[o.field];
  const palette =
    o.field === "thickness" || o.field === "elevation"
      ? terrain
      : o.field === "temp_anomaly" || o.field === "vertical_wind"
        ? diverging
        : heat;
  const finite = data.filter(Number.isFinite);
  let min = finite.reduce((a, b) => Math.min(a, b), Infinity),
    max = finite.reduce((a, b) => Math.max(a, b), -Infinity);
  if (o.field === "thickness") {
    min = 0;
    max = 48;
  } else if (o.field === "elevation" && surf) {
    min = -6000;
    max = 4000;
  } else if (o.field === "wildness") {
    min = 0;
    max = 1;
  } else if (o.field === "exploration") {
    min = 0;
    max = 3;
  } else if (
    (o.field === "temp_anomaly" || o.field === "vertical_wind") &&
    finite.length
  ) {
    const absMax = Math.max(Math.abs(min), Math.abs(max), 1e-6);
    min = -absMax;
    max = absMax;
  }
  const colors = data.map((v) => {
    if (!Number.isFinite(v)) return "#444658";
    if (o.field === "plate")
      return plates[v] ?? "hsl(" + v * 137.508 + " 46% 59%)";
    if (o.field === "biome") return BIOME_PALETTE[v] ?? "#444658";
    if (o.field === "exploration")
      return (
        EXPLORATION_PALETTE[Math.max(0, Math.min(3, Math.round(v)))] ??
        "#1e2633"
      );
    if (o.field === "civ") {
      if (v === -2) return "#12344d";
      if (v === -1) return "#2f3d47";
      return plates[v] ?? "hsl(" + v * 137.508 + " 46% 59%)";
    }
    const scaled =
      o.field === "discharge"
        ? (Math.log10(Math.max(1, v)) - Math.log10(Math.max(1, min))) /
          (Math.log10(Math.max(10, max)) - Math.log10(Math.max(1, min)) || 1)
        : (v - min) / (max - min || 1);
    const t = Math.min(1, Math.max(0, scaled)) * (palette.length - 1),
      i = Math.floor(t);
    const rgb = [1, 3, 5].map((offset) => {
      const channel = (j: number) =>
        parseInt(palette[j].slice(offset, offset + 2), 16);
      return Math.round(
        channel(i) + (channel(Math.ceil(t)) - channel(i)) * (t - i),
      );
    });
    return "rgb(" + rgb.join(",") + ")";
  });
  return {
    data,
    colors,
    min,
    max,
    unit,
    palette,
    missing: data.length - finite.length,
  };
}
