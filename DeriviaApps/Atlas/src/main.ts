import {
  Run,
  buildLowPolyTerrain,
  buildPlanetLowPoly,
  buildSubsurfacePreview,
  evolveLocalLandscape,
  exportLowPolyOBJ,
  exportPlanetLowPolyOBJ,
  exportSubsurfaceOBJ,
  localFrame,
  sampleDrillCore,
  stacks,
  coordinates,
  sum,
  type LocalLandscapeView,
  type Parcel,
  type PlanetLowPolyMesh,
  type Stack,
  type Movement,
} from "./model.ts";
import {
  values,
  labels,
  composition,
  pretty,
  thickness,
  type Options,
  type Field,
} from "./fields.ts";
import { AtlasMap } from "./map.ts";
import { PlanetLowPolyView } from "./planet3d.ts";
import { LowPolyView, type TerrainColorMode } from "./terrain3d.ts";

const $ = <T extends HTMLElement = HTMLElement>(id: string) =>
  document.getElementById(id) as T;
const select = (id: string) => $<HTMLSelectElement>(id);
const input = (id: string) => $<HTMLInputElement>(id);
const button = (id: string) => $<HTMLButtonElement>(id);
const set = (id: string, text: string) => ($(id).textContent = text);
const number = (n: number) => n.toLocaleString("en-US");
const surfaceFields = [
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
];
const erasOnlyFields = [
  "biome",
  "npp",
  "biomass",
  "soil",
  "civ",
  "exploration",
  "wildness",
  "artifacts",
  "snow",
  "groundwater",
  "lakes",
];
const EXPLORATION_LABELS = ["Unknown", "Rumored", "Surveyed", "Detailed"];
let eraEventFilter = "all";
const MONTH_NAMES = [
  "Jan",
  "Feb",
  "Mar",
  "Apr",
  "May",
  "Jun",
  "Jul",
  "Aug",
  "Sep",
  "Oct",
  "Nov",
  "Dec",
];
const coord = (p: Parcel) => {
  const [lon, lat] = coordinates(p.normal);
  return (
    Math.abs(lat).toFixed(1) +
    "°" +
    (lat < 0 ? "S" : "N") +
    "  " +
    Math.abs(lon).toFixed(1) +
    "°" +
    (lon < 0 ? "W" : "E")
  );
};
const stats = (items: Record<string, string>) =>
  '<div class="stats">' +
  Object.entries(items)
    .map(
      ([key, val]) => "<div><small>" + key + "</small><b>" + val + "</b></div>",
    )
    .join("") +
  "</div>";
function options(id: string, entries: string[]) {
  select(id).replaceChildren(
    ...entries.map((v) => new Option(v || "All processes", v)),
  );
}
let fixed = false,
  evolveLocal = false,
  terrainMode: TerrainColorMode = "elevation",
  terrainExag = 4,
  viewMode: "globe" | "flat" | "lowpoly3d" = "globe",
  planetExag = 18,
  planetOcean = true,
  planetDetail = true,
  planetDayNight = true,
  planetAxis = true;
let run: Run,
  frame: Parcel[],
  layers: ReturnType<typeof values>,
  planetMesh: PlanetLowPolyMesh | undefined,
  planetMeshFixed: boolean | undefined,
  planetMeshDetail: number | undefined,
  step = 0,
  id = 0,
  subcell = 0,
  tab = "strata",
  origin = 0,
  timer = 0,
  seasonTimer = 0;
const o: Options = {
  field: "thickness",
  stack: "crust",
  element: 0,
  process: "",
  seasonMonth: -1,
  civHistoryIndex: -1,
};
const map = new AtlasMap(
  $<HTMLCanvasElement>("d3canvas"),
  (i) => pick(i, false),
  (i) => {
    set(
      "hover",
      i < 0
        ? "Drag to rotate · Select a parcel"
        : "#" + i + " · " + coord(frame[i]) + " · " + display(i),
    );
  },
);
const planetView = new PlanetLowPolyView(
  $<HTMLCanvasElement>("planet3d"),
  (i) => pick(i, false),
  (i) => {
    set(
      "hover",
      i < 0
        ? "Drag to orbit · Scroll to zoom · Click a cell"
        : "#" + i + " · " + coord(frame[i]) + " · " + display(i),
    );
  },
);
function display(i: number) {
  const n = layers.data[i];
  return !Number.isFinite(n)
    ? "No data"
    : o.field === "plate"
      ? "Plate " + n
      : pretty(n) + " " + layers.unit;
}
function pick(i: number, focus = true) {
  if (!frame[i]) return;
  id = map.selected = i;
  subcell = 0;
  if (focus) {
    if (viewMode === "lowpoly3d") planetView.focus(i);
    else map.focus(i);
  } else if (viewMode === "lowpoly3d") {
    planetView.selected = i;
    planetView.request();
  }
  if (tab === "trace") tab = "strata";
  map.request();
  inspect();
}
function mapSource(cell: number) {
  const c = run.data.mesh!.centers[cell];
  let best = -Infinity,
    id = 0;
  for (const [j] of run.data.mesh!.overlaps![cell]) {
    const p = run.data.parcels[j].normal;
    const d = p[0] * c[0] + p[1] * c[1] + p[2] * c[2];
    if (d > best) {
      best = d;
      id = j;
    }
  }
  return id;
}
function inspect() {
  const p = frame[id],
    stack = p[o.stack],
    symbol = run.data.element_order[o.element],
    a = composition(run, stack, o.element);
  input("parcel").value = String(id);
  $("summary").innerHTML =
    "<small>" +
    coord(p) +
    " · Plate " +
    p.plate +
    "</small><h2>" +
    display(id) +
    "</h2><small>" +
    labels[o.field] +
    "</small>" +
    stats({
      [o.field === "thickness" ? "Reservoir mass" : "Crust thickness"]:
        o.field === "thickness"
          ? pretty(a.total) + " kg"
          : pretty(
              p.crust.reduce((s, l) => s + thickness(l, run.areas[id]), 0),
            ) + " km",
      "Reference area": pretty(run.areas[id] / 1e6) + " km²",
      ["Layers in " + o.stack]: String(stack.length),
      [symbol + " in " + o.stack]: Number.isFinite(a.ppm)
        ? pretty(a.ppm) + " ppm"
        : "No data",
      "Source coverage": pretty(a.covered * 100) + "%",
    });
  for (const b of $("tabs").querySelectorAll("button"))
    b.setAttribute("aria-pressed", String(b.dataset.tab === tab));
  const panel = $("panel");
  if (fixed && run.data.surface) {
    const row = run.data.mesh!.overlaps![id];
    const source = mapSource(id);
    const cellSurf = run.surface().cells[id];
    const eras = run.data.eras ? run.eras() : undefined;
    const sm =
      eras &&
      o.seasonMonth != null &&
      o.seasonMonth >= 0 &&
      o.seasonMonth < eras.finalYear.length
        ? eras.finalYear[o.seasonMonth]
        : undefined;
    const owner = eras ? eras.ownerFaction[id] : -1;
    const tShow = sm ? sm.tempC[id] : cellSurf.temperatureC;
    const pShow = sm ? sm.precipMYr[id] : cellSurf.precipitationMetersYr;
    const wShow = sm ? sm.verticalWindMS[id] : cellSurf.verticalWindMS;
    const ocSpeed =
      Math.hypot(...cellSurf.oceanCurrentMS) *
      (sm ? sm.oceanCurrentScale[id] : 1);
    const moistShow = sm
      ? sm.soilMoisture[id]
      : cellSurf.waterDepthMeters > 0
        ? 1
        : Math.min(0.95, 0.45 * cellSurf.precipitationMetersYr);
    const expTier = eras ? (eras.maxExplorationTier[id] ?? 0) : 0;
    $("summary").insertAdjacentHTML(
      "beforeend",
      stats({
        "Source parcels": String(row.length),
        "Moving crust at center":
          pretty(
            run.data.parcels[source].crust.reduce(
              (s, l) => s + thickness(l, run.areas[source]),
              0,
            ),
          ) + " km",
        "Isostatic elev.": pretty(cellSurf.elevationMeters) + " m",
        Climate:
          pretty(tShow) +
          " °C · " +
          pretty(pShow) +
          " m/yr · Moist " +
          pretty(moistShow * 100) +
          "%",
        ...(eras
          ? {
              Biome:
                eras.biomeNames[id] +
                " (NPP " +
                pretty(sm ? sm.harvest[id] : eras.nppKgCM2Yr[id]) +
                " · Soil " +
                pretty(eras.soilDepthMeters[id]) +
                " m)",
              "Civilization & rel.":
                (owner >= 0 ? eras.factionNames[owner] : "Unsettled") +
                " · Art. " +
                pretty(eras.artifactDensity[id]),
              Exploration: EXPLORATION_LABELS[expTier] ?? "Unknown",
              "Wildness / civ":
                pretty((eras.wildnessIndex[id] ?? 0.5) * 100) +
                "% wild · " +
                pretty((eras.civilizationIndex[id] ?? 0.5) * 100) +
                "% civ",
            }
          : {}),
        "Thermal anomaly":
          (cellSurf.temperatureAnomalyC >= 0 ? "+" : "") +
          pretty(cellSurf.temperatureAnomalyC) +
          " °C",
        "Hydro & pressure":
          pretty(sm?.surfacePressureHPa?.[id] ?? cellSurf.surfacePressureHPa) +
          " hPa · Snowline " +
          pretty(sm?.snowlineElevM?.[id] ?? 0) +
          " m",
        "Snow / GW / Lake":
          pretty(sm?.snowDepthM?.[id] ?? cellSurf.iceThicknessMeters) +
          " m · GW " +
          pretty(sm?.groundwaterM?.[id] ?? 0) +
          " m · Lake " +
          pretty(sm?.lakeDepthM?.[id] ?? cellSurf.lakeDepthMeters) +
          " m",
        "Ocean current":
          cellSurf.waterDepthMeters > 0
            ? pretty(ocSpeed) +
              " m/s · Ψ " +
              pretty(cellSurf.oceanStreamfunction) +
              " Sv"
            : "Land (Ψ = 0)",
        "Vertical air": pretty(wShow * 1000) + " mm/s",
      }),
    );
  }
  if (tab === "strata") {
    panel.innerHTML = "<h3>" + o.stack + " · Newest first</h3>";
    if (!stack.length) {
      panel.innerHTML += "<p>No material at this step.</p>";
      return;
    }
    const list = stack.slice().reverse();
    panel.innerHTML +=
      '<div class="stack">' +
      list
        .map(
          (l, i) =>
            '<i style="width:' +
            (100 * sum(l.kg)) / a.total +
            "%;background:hsl(" +
            ((175 + i * 47) % 360) +
            ' 44% 59%)"></i>',
        )
        .join("") +
      "</div><small>Mass share · Select a layer for provenance</small>";
    let cards = "";
    list.forEach((l, i) => {
      const event = run.byId.get(l.origin);
      const c = composition(run, [l], o.element);
      cards +=
        '<button class="item" data-origin="' +
        l.origin +
        '" style="border-left:3px solid hsl(' +
        ((175 + i * 47) % 360) +
        ' 44% 59%)"><div class="row"><b>' +
        (event?.process ?? "Initial rock") +
        "</b><span>" +
        pretty(l.time_myr) +
        " Myr</span></div><small>#" +
        l.origin +
        (fixed ? " · Parcel #" + l.sourceParcel : "") +
        " · " +
        pretty(c.total) +
        " kg</small><small>" +
        symbol +
        " " +
        (Number.isFinite(c.ppm)
          ? pretty(c.ppm) + " ppm"
          : "Incomplete coverage") +
        "</small></button>";
    });
    panel.insertAdjacentHTML("beforeend", cards);
  } else if (tab === "local" && fixed) {
    const baseLocal = run.subdivideCell(id, 4);
    const cellSurf = run.surface().cells[id];
    const evolvedView: LocalLandscapeView | undefined = evolveLocal
      ? evolveLocalLandscape(baseLocal, {
          steps: 16,
          dtMyr: 0.05,
          diffusivityKm2Myr: 0.15,
          streamPowerMyr: 0.3,
          upliftMetersMyr: 150,
          precipitationMetersYr: cellSurf.precipitationMetersYr,
        })
      : undefined;
    const local = evolvedView ? evolvedView.chunk : baseLocal;
    subcell = Math.min(subcell, Math.max(0, local.subcells.length - 1));
    const localField = ["precipitation", "temperature", "discharge"].includes(
      o.field,
    )
      ? { ...o, field: "thickness" as Field }
      : o;
    const tileValues = values(
      run,
      local.subcells.map((s) => s.parcel),
      step,
      localField,
      local.subcells.map((s) => s.areaM2),
    );
    const allPts = local.subcells.flatMap((s) => s.polygonKm);
    const minX = Math.min(...allPts.map((p) => p[0])),
      maxX = Math.max(...allPts.map((p) => p[0])),
      minY = Math.min(...allPts.map((p) => -p[1])),
      maxY = Math.max(...allPts.map((p) => -p[1]));
    const span = Math.max(maxX - minX, maxY - minY, 1);
    const pad = span * 0.06;
    const viewBox = [minX - pad, minY - pad, span + 2 * pad, span + 2 * pad]
      .map((n) => n.toFixed(2))
      .join(" ");
    const boundaries = local.subcells.filter((s) => s.plateBoundary).length;
    const active = local.subcells[subcell];
    const activeMetric = evolvedView?.metrics[subcell];
    const diffCount = active.strata.filter((s) => s.layer.elements_kg).length;

    const slice = local.subcells
      .map((s, q) => ({ s, q, m: evolvedView?.metrics[q] }))
      .filter(({ s }) => s.northIndex === active.northIndex)
      .sort((a, b) => a.s.eastIndex - b.s.eastIndex);
    const colWidths = slice.map(({ s }) => Math.sqrt(s.areaM2) / 1000);
    const colLefts = slice.map(({ s }, k) => s.eastKm - 0.5 * colWidths[k]);
    const colRights = slice.map(({ s }, k) => s.eastKm + 0.5 * colWidths[k]);
    const secMinX = Math.min(...colLefts),
      secMaxX = Math.max(...colRights),
      secSpanX = Math.max(secMaxX - secMinX, 1);
    const secMinZ = Math.min(
        ...slice.map(({ s, m }) =>
          m ? m.baseElevationKm : s.surfaceKm - s.thicknessKm,
        ),
      ),
      secMaxZ = Math.max(...slice.map(({ s }) => s.surfaceKm)),
      secSpanZ = Math.max(secMaxZ - secMinZ, 1);
    const mapX = (xKm: number) => 8 + ((xKm - secMinX) / secSpanX) * 264;
    const mapY = (zKm: number) => 112 - ((zKm - secMinZ) / secSpanZ) * 100;
    const layerColor = (st: (typeof active.strata)[number]) => {
      if (st.layer.elements_kg) return "#e3c977";
      const [ucc, lcc, nmorb] = st.layer.kg;
      return ucc >= lcc && ucc >= nmorb
        ? "#d69257"
        : lcc >= nmorb
          ? "#809dd9"
          : "#278ba0";
    };
    const sectionSvg = slice
      .map(({ s, q }, k) => {
        const x = mapX(colLefts[k]);
        const w = Math.max(2, mapX(colRights[k]) - x);
        const topY = mapY(s.surfaceKm);
        const bottomY = mapY(s.surfaceKm - s.thicknessKm);
        const rects = s.strata
          .map((st) => {
            const zTop = s.surfaceKm - st.topDepthKm;
            const zBot = s.surfaceKm - st.bottomDepthKm;
            const y = mapY(zTop);
            const h = Math.max(0.8, mapY(zBot) - y);
            return (
              '<rect x="' +
              x.toFixed(2) +
              '" y="' +
              y.toFixed(2) +
              '" width="' +
              w.toFixed(2) +
              '" height="' +
              h.toFixed(2) +
              '" fill="' +
              layerColor(st) +
              '"></rect>'
            );
          })
          .join("");
        const outline =
          '<rect class="col-outline" x="' +
          x.toFixed(2) +
          '" y="' +
          topY.toFixed(2) +
          '" width="' +
          w.toFixed(2) +
          '" height="' +
          Math.max(1, bottomY - topY).toFixed(2) +
          '" fill="none" stroke="#08131c" stroke-width="0.8"></rect>';
        return (
          '<g data-subcell="' +
          q +
          '"' +
          (q === subcell ? ' class="selected"' : "") +
          ">" +
          rects +
          outline +
          "</g>"
        );
      })
      .join("");

    panel.innerHTML =
      "<h3>Local tangent grid · 4 × 4</h3>" +
      '<label class="toggle"><input type="checkbox" id="localEvolve"' +
      (evolveLocal ? " checked" : "") +
      " /> Local relief &amp; outcrops</label>" +
      stats(
        evolvedView
          ? {
              Subcells: String(local.subcells.length),
              "Surface relief":
                pretty(local.minSurfaceKm) +
                " – " +
                pretty(local.maxSurfaceKm) +
                " km",
              "Transported mass":
                pretty(evolvedView.totalTransportedKg) + " kg",
              "Exposed outcrops": String(evolvedView.exposedOutcropCount),
            }
          : {
              Subcells: String(local.subcells.length),
              "Surface relief":
                pretty(local.minSurfaceKm) +
                " – " +
                pretty(local.maxSurfaceKm) +
                " km",
              "Boundary tiles": String(boundaries),
              "Diff. in tile": String(diffCount),
            },
      ) +
      '<svg class="local-map" viewBox="' +
      viewBox +
      '" aria-label="Subcell layout">' +
      local.subcells
        .map((s, q) => {
          const pts = s.polygonKm
            .map(([x, y]) => x.toFixed(2) + "," + (-y).toFixed(2))
            .join(" ");
          const cls = [
            s.plateBoundary ? "boundary" : "",
            q === subcell ? "selected" : "",
          ]
            .filter(Boolean)
            .join(" ");
          return (
            '<polygon data-subcell="' +
            q +
            '" points="' +
            pts +
            '" fill="' +
            tileValues.colors[q] +
            '"' +
            (cls ? ' class="' + cls + '"' : "") +
            "></polygon>"
          );
        })
        .join("") +
      '</svg><small class="local-caption">N ↑ · E → · Dashed border marks plate contact</small>' +
      "<h3>West–East section · Row " +
      active.northIndex +
      "</h3>" +
      '<svg class="cross-section" viewBox="0 0 280 124" aria-label="West-East stratigraphic cross-section">' +
      sectionSvg +
      '</svg><small class="local-caption">W → E · ' +
      pretty(secMinZ) +
      " to " +
      pretty(secMaxZ) +
      " km · Gold = differentiated</small>" +
      "<h3>Tile (" +
      active.eastIndex +
      ", " +
      active.northIndex +
      ") · " +
      pretty(Math.abs(active.eastKm)) +
      " km " +
      (active.eastKm < 0 ? "W" : "E") +
      ", " +
      pretty(Math.abs(active.northKm)) +
      " km " +
      (active.northKm < 0 ? "S" : "N") +
      "</h3>" +
      stats(
        activeMetric
          ? {
              "Dominant plate":
                "Plate " +
                active.dominantPlate +
                " (#" +
                active.dominantParcel +
                ")",
              "Thickness Δ":
                (activeMetric.netThicknessChangeKm >= 0 ? "+" : "") +
                pretty(activeMetric.netThicknessChangeKm * 1000) +
                " m",
              "Surface elevation": pretty(active.surfaceKm) + " km",
              "Drainage area":
                pretty(activeMetric.drainageAreaM2 / 1e6) + " km²",
            }
          : {
              "Dominant plate":
                "Plate " +
                active.dominantPlate +
                " (#" +
                active.dominantParcel +
                ")",
              Setting: active.plateBoundary
                ? "Plate contact"
                : "Plate interior",
              "Surface elevation": pretty(active.surfaceKm) + " km",
              "Crust thickness": pretty(active.thicknessKm) + " km",
            },
      );
    const list = active.strata.slice().reverse();
    const core = sampleDrillCore(
      active,
      fixed ? run.surface().cells[id].temperatureC : 15,
      run,
    );
    let cards = "";
    list.forEach((st, idx) => {
      const event = run.byId.get(st.layer.origin);
      const c = composition(run, [st.layer], o.element);
      const cv = core[idx];
      const tags = [
        idx === 0 ? "Outcrop" : "",
        st.layer.elements_kg ? "Differentiated" : "",
      ]
        .filter(Boolean)
        .join(" · ");
      cards +=
        '<button class="item" data-origin="' +
        st.layer.origin +
        '" style="border-left:3px solid hsl(' +
        ((175 + idx * 47) % 360) +
        ' 44% 59%)"><div class="row"><b>' +
        (event?.process ?? "Initial rock") +
        "</b><span>" +
        pretty(st.topDepthKm) +
        "–" +
        pretty(st.bottomDepthKm) +
        " km</span></div><small>#" +
        st.layer.origin +
        " · Parcel #" +
        st.parcel +
        " (Plate " +
        st.plate +
        ")" +
        (tags ? " · " + tags : "") +
        "</small><small>" +
        (cv
          ? cv.rockName +
            " · " +
            cv.facies +
            " (" +
            pretty(cv.temperatureC) +
            " °C, " +
            pretty(cv.pressureGPa) +
            " GPa)" +
            (cv.minerals.length
              ? " · " + cv.minerals.slice(0, 3).join(", ")
              : "") +
            (cv.deposit !== "UnenrichedHost"
              ? " · " +
                cv.depositName +
                " (" +
                cv.oreMinerals.slice(0, 2).join(", ") +
                ")"
              : "")
          : "") +
        "</small><small>" +
        pretty(c.total) +
        " kg · " +
        symbol +
        " " +
        (Number.isFinite(c.ppm)
          ? pretty(c.ppm) + " ppm"
          : "Incomplete coverage") +
        "</small></button>";
    });
    panel.insertAdjacentHTML("beforeend", cards);
    $<HTMLInputElement>("localEvolve").onchange = () => {
      evolveLocal = $<HTMLInputElement>("localEvolve").checked;
      inspect();
    };
  } else if (tab === "terrain" && fixed) {
    const terrain = buildLowPolyTerrain(run, id, 16, evolveLocal);
    const subsurface = buildSubsurfacePreview(run, id);
    const exagLabel = terrainExag + "×";
    panel.innerHTML =
      "<h3>Hierarchical Low-Poly Terrain</h3>" +
      '<label class="toggle"><input type="checkbox" id="localEvolve"' +
      (evolveLocal ? " checked" : "") +
      " /> Local relief &amp; outcrops</label>" +
      '<div class="terrain-controls">' +
      '<select id="terrainColor" aria-label="Terrain color mode">' +
      '<option value="elevation"' +
      (terrainMode === "elevation" ? " selected" : "") +
      ">Elevation &amp; ice</option>" +
      '<option value="biome"' +
      (terrainMode === "biome" ? " selected" : "") +
      ">Biomes &amp; coast</option>" +
      '<option value="lithology"' +
      (terrainMode === "lithology" ? " selected" : "") +
      ">Rock lithology</option>" +
      '<option value="ore"' +
      (terrainMode === "ore" ? " selected" : "") +
      ">Metallogenic deposits</option>" +
      "</select>" +
      '<button id="exportObj" type="button">Export OBJ</button>' +
      "</div>" +
      '<label>Vertical scale (<span id="exagVal">' +
      exagLabel +
      '</span>)<input id="terrainExag" type="range" min="1" max="8" step="0.5" value="' +
      terrainExag +
      '" /></label>' +
      '<canvas id="terrainCanvas" class="terrain-canvas" aria-label="Interactive 3D low-poly terrain"></canvas>' +
      '<small class="local-caption">Drag to orbit · Scroll to zoom · Perimeter stitched</small>' +
      stats({
        Triangles: number(terrain.triangles.length),
        "Dominant rock": terrain.dominantRock,
        Elevation:
          pretty(terrain.minElevationMeters) +
          " – " +
          pretty(terrain.maxElevationMeters) +
          " m",
        "Fluvial / coast":
          terrain.riverCount + " rivers · " + terrain.coastalCount + " coast",
        "Mean slope": pretty((terrain.meanSlopeRadians * 180) / Math.PI) + "°",
      }) +
      "<h3>Subsurface Caves &amp; Ore</h3>" +
      stats({
        "Karst chambers": String(subsurface.caveChamberCount),
        "Ore / vein bodies": String(subsurface.oreBodyCount),
      }) +
      '<button id="exportSubsurfaceObj" type="button">Export Caves &amp; Ore OBJ</button>';
    const view3d = new LowPolyView($<HTMLCanvasElement>("terrainCanvas"));
    view3d.setData(terrain, terrainMode, terrainExag);
    $<HTMLInputElement>("localEvolve").onchange = () => {
      evolveLocal = $<HTMLInputElement>("localEvolve").checked;
      inspect();
    };
    $<HTMLSelectElement>("terrainColor").onchange = () => {
      terrainMode = $<HTMLSelectElement>("terrainColor")
        .value as TerrainColorMode;
      view3d.setData(terrain, terrainMode, terrainExag);
    };
    $<HTMLInputElement>("terrainExag").oninput = () => {
      terrainExag = +$<HTMLInputElement>("terrainExag").value;
      $("exagVal").textContent = terrainExag + "×";
      view3d.setData(terrain, terrainMode, terrainExag);
    };
    $("exportObj").onclick = () => {
      const blob = new Blob([exportLowPolyOBJ(terrain)], {
        type: "text/plain",
      });
      const url = URL.createObjectURL(blob);
      const a = document.createElement("a");
      a.href = url;
      a.download = "cell-" + id + "-terrain.obj";
      a.click();
      URL.revokeObjectURL(url);
    };
    $("exportSubsurfaceObj").onclick = () => {
      const blob = new Blob([exportSubsurfaceOBJ(subsurface)], {
        type: "text/plain",
      });
      const url = URL.createObjectURL(blob);
      const a = document.createElement("a");
      a.href = url;
      a.download = "cell-" + id + "-subsurface.obj";
      a.click();
      URL.revokeObjectURL(url);
    };
  } else if (tab === "eras" && fixed && run.data.eras) {
    const eras = run.eras();
    const dipRows = eras.diplomacy.slice(0, eras.factions.length);
    const activeMoIdx =
      o.seasonMonth != null &&
      o.seasonMonth >= 0 &&
      o.seasonMonth < eras.finalYear.length
        ? o.seasonMonth
        : 0;
    const activeSeason = eras.finalYear[activeMoIdx];
    let orbitSvg = "";
    if (activeSeason) {
      const ow = 260,
        oh = 104;
      const pAng = activeSeason.orbitalAngleRad;
      const pr =
        34 * Math.max(0.75, Math.min(1.25, activeSeason.orbitalRadiusAU));
      const px = 64 + pr * Math.cos(pAng);
      const py = 52 - pr * Math.sin(pAng);
      const mx = 196 + 32 * Math.cos(activeSeason.moonPhaseRad);
      const my = 52 - 32 * Math.sin(activeSeason.moonPhaseRad);
      orbitSvg =
        `<svg class="orbit-diagram" viewBox="0 0 ${ow} ${oh}" role="img" aria-label="Heliocentric planet orbit and lunar orbit">` +
        `<circle cx="64" cy="52" r="34" fill="none" stroke="#29485c" stroke-dasharray="3 2" />` +
        `<circle cx="64" cy="52" r="7" fill="#ffd26e" />` +
        `<line x1="64" y1="52" x2="${px.toFixed(1)}" y2="${py.toFixed(1)}" stroke="#ffd26e55" />` +
        `<circle cx="${px.toFixed(1)}" cy="${py.toFixed(1)}" r="4.5" fill="#57b4ac" />` +
        `<text x="64" y="13" text-anchor="middle" fill="#9fb5c3" font-size="8">Heliocentric (${pretty(activeSeason.orbitalRadiusAU)} AU)</text>` +
        `<circle cx="196" cy="52" r="32" fill="none" stroke="#29485c" stroke-dasharray="3 2" />` +
        `<circle cx="196" cy="52" r="6" fill="#57b4ac" />` +
        `<line x1="196" y1="52" x2="${mx.toFixed(1)}" y2="${my.toFixed(1)}" stroke="#9fb5c355" />` +
        `<circle cx="${mx.toFixed(1)}" cy="${my.toFixed(1)}" r="3.8" fill="#dde8f2" />` +
        `<text x="196" y="13" text-anchor="middle" fill="#9fb5c3" font-size="8">Lunar Tide (${pretty(activeSeason.tidalFactor)}×)</text>` +
        `<text x="130" y="99" text-anchor="middle" fill="#f6da84" font-size="8">${MONTH_NAMES[activeMoIdx]} · δ ${activeSeason.solarDeclinationDeg >= 0 ? "+" : ""}${activeSeason.solarDeclinationDeg.toFixed(1)}° · ITCZ ${activeSeason.itczShiftDeg >= 0 ? "+" : ""}${activeSeason.itczShiftDeg.toFixed(1)}°</text>` +
        `</svg>`;
    }
    const eq = eras.equilibriumMonthly;
    let eqSvg = "";
    if (eq.length >= 2) {
      const w = 260,
        h = 92;
      const temps = eq.map((m) => m.meanTempC);
      const econs = eq.map((m) => m.economicBalance);
      const minT = Math.min(...temps),
        maxT = Math.max(...temps, minT + 0.1);
      const minE = Math.min(...econs),
        maxE = Math.max(...econs, minE + 0.1);
      const tPts = eq
        .map((m, idx) => {
          const x = 6 + ((w - 12) * idx) / (eq.length - 1);
          const y = h - 8 - ((h - 16) * (m.meanTempC - minT)) / (maxT - minT);
          return `${x.toFixed(1)},${y.toFixed(1)}`;
        })
        .join(" ");
      const ePts = eq
        .map((m, idx) => {
          const x = 6 + ((w - 12) * idx) / (eq.length - 1);
          const y =
            h - 8 - ((h - 16) * (m.economicBalance - minE)) / (maxE - minE);
          return `${x.toFixed(1)},${y.toFixed(1)}`;
        })
        .join(" ");
      const markerIdx = Math.max(0, eq.length - 12 + activeMoIdx);
      const mxPos = 6 + ((w - 12) * markerIdx) / (eq.length - 1);
      const markerLine =
        o.seasonMonth != null && o.seasonMonth >= 0
          ? `<line x1="${mxPos.toFixed(1)}" y1="4" x2="${mxPos.toFixed(1)}" y2="${h - 4}" stroke="#e06d53" stroke-width="1.4" />`
          : "";
      eqSvg =
        `<svg class="eq-chart" viewBox="0 0 ${w} ${h}" role="img" aria-label="10-year equilibrium time series">` +
        `<polyline fill="none" stroke="#f6da84" stroke-width="1.6" points="${tPts}" />` +
        `<polyline fill="none" stroke="#57b4ac" stroke-width="1.4" points="${ePts}" />` +
        markerLine +
        `</svg><small class="local-caption">Gold: Mean T (${pretty(minT)}–${pretty(maxT)} °C) · Teal: Econ balance</small>`;
    }
    const filteredEvents = eras.eraEvents.filter(
      (ev) => eraEventFilter === "all" || ev.era === eraEventFilter,
    );
    const histList = eras.civHistory;
    const activeHistIdx =
      o.civHistoryIndex != null &&
      o.civHistoryIndex >= 0 &&
      o.civHistoryIndex < histList.length
        ? o.civHistoryIndex
        : histList.length - 1;
    const activeHist = histList.length ? histList[activeHistIdx] : undefined;
    const civScrubberHtml = histList.length
      ? `<h3>Civilization History</h3>` +
        `<div class="row" style="gap:6px;align-items:center">` +
        `<input id="civHistorySlider" type="range" min="0" max="${histList.length - 1}" step="1" value="${activeHistIdx}" style="flex:1" aria-label="Civilization history step" />` +
        `<button id="civHistoryReset" type="button">Final</button>` +
        `</div>` +
        `<small id="civHistoryLabel" class="local-caption">${
          o.civHistoryIndex != null && o.civHistoryIndex >= 0 && activeHist
            ? `Year ${Math.round(activeHist.year)} · Settled ${pretty(activeHist.settledLandFraction * 100)}% · ${activeHist.settlementCount} settlements · ${activeHist.roadCount} links`
            : `Final state (${histList.length} keyframes · ${pretty(eras.settledLandFraction * 100)}% settled)`
        }</small>`
      : "";
    panel.innerHTML =
      `<span class="era-badge">C++ Multi-Era Engine</span>` +
      stats({
        Obliquity: pretty(eras.planet.obliquityDeg) + "°",
        Solar: pretty(eras.planet.solarConstantWM2) + " W/m²",
        "Tidal / regime":
          pretty(eras.planet.tidalFactor) + " · " + eras.planet.regimeState,
        "Equilibrium drift":
          pretty(eras.maxYearDriftC) +
          " °C (" +
          (eras.isBoundedStable ? "Stable" : "Drifting") +
          ")",
      }) +
      (activeSeason
        ? "<h3>Planet &amp; Lunar Orbits (" +
          MONTH_NAMES[activeMoIdx] +
          ")</h3>" +
          orbitSvg +
          stats({
            "Mean T / Precip":
              pretty(activeSeason.meanTempC) +
              " °C · " +
              pretty(activeSeason.meanPrecipMYr) +
              " m/yr",
            "Soil moist (all/land)":
              pretty(activeSeason.meanSoilMoisture * 100) +
              "% / " +
              pretty(
                (activeSeason.meanLandSoilMoisture ??
                  activeSeason.meanSoilMoisture) * 100,
              ) +
              "%",
            "Global runoff": pretty(activeSeason.globalRunoffM3S) + " m³/s",
          })
        : "") +
      (eras.chunkStore
        ? "<h3>Spatial Chunk Database</h3>" +
          stats({
            Chunks: `${eras.chunkStore.chunkCount} (res ${eras.chunkStore.resolution})`,
            "Stored bytes": number(eras.chunkStore.totalBytes) + " B",
            Deltas: String(eras.chunkStore.deltaCount),
          })
        : "") +
      civScrubberHtml +
      "<h3>Polities &amp; Diplomacy</h3>" +
      '<table class="era-table"><thead><tr><th>Polity</th><th>Scale</th><th>Era</th><th>Techs</th><th>Det / Surv / Rum</th><th>Pop</th></tr></thead><tbody>' +
      eras.factions
        .map(
          (f) =>
            `<tr><td>${f.name}</td><td>${f.scaleId ?? "—"}</td><td>${f.eraId}</td><td>${f.discoveredTechs?.length ?? 0}</td><td>${f.detailedCount ?? "—"} / ${f.surveyedCount ?? "—"} / ${f.rumoredCount ?? "—"}</td><td>${number(Math.round(f.population))}</td></tr>`,
        )
        .join("") +
      "</tbody></table>" +
      (dipRows.length
        ? `<div class="dip-grid" style="grid-template-columns:repeat(${dipRows.length},1fr)">` +
          dipRows
            .flatMap((row, rIdx) =>
              row.slice(0, dipRows.length).map((rel, cIdx) => {
                const ch = rIdx === cIdx ? "—" : rel[0] || "U";
                return `<span class="dip-cell dip-${rel}" title="${eras.factions[rIdx]?.name} ↔ ${eras.factions[cIdx]?.name}: ${rel}">${ch}</span>`;
              }),
            )
            .join("") +
          "</div>"
        : "") +
      "<h3>10-Year Equilibrium Series</h3>" +
      eqSvg +
      "<h3>Era &amp; Custom Events</h3>" +
      '<select id="eraEventFilter" class="era-filter" aria-label="Filter era events">' +
      '<option value="all">All eras &amp; custom rules</option>' +
      '<option value="biosphere">Biosphere</option>' +
      '<option value="civilization">Civilization</option>' +
      '<option value="discovery">Discoveries</option>' +
      '<option value="equilibrium">Equilibrium</option>' +
      '<option value="custom">Custom rules</option>' +
      "</select>" +
      filteredEvents
        .slice(0, 40)
        .map(
          (ev) =>
            `<button class="item" data-locate-cell="${ev.cell}"><div class="row"><b>${ev.category}</b><span>${ev.timeLabel}</span></div><small>${ev.era} · Cell #${ev.cell}</small><small>${ev.summary}</small></button>`,
        )
        .join("");
    if (histList.length) {
      const slider = $<HTMLInputElement>("civHistorySlider");
      slider.oninput = () => {
        o.civHistoryIndex = +slider.value;
        o.field = "civ";
        const h = histList[o.civHistoryIndex];
        set(
          "civHistoryLabel",
          `Year ${Math.round(h.year)} · Settled ${pretty(h.settledLandFraction * 100)}% · ${h.settlementCount} settlements · ${h.roadCount} links`,
        );
        paint();
      };
      $("civHistoryReset").onclick = () => {
        o.civHistoryIndex = -1;
        set(
          "civHistoryLabel",
          `Final state (${histList.length} keyframes · ${pretty(eras.settledLandFraction * 100)}% settled)`,
        );
        paint();
      };
    }
    const filterSelect = $<HTMLSelectElement>("eraEventFilter");
    filterSelect.value = eraEventFilter;
    filterSelect.onchange = () => {
      eraEventFilter = filterSelect.value;
      inspect();
    };
  } else if (tab === "events") {
    const events = run.activity[id]
      .filter(
        (e) =>
          Math.round(e.time_myr / run.data.configuration.step_myr) <= step &&
          (!o.process || e.process === o.process),
      )
      .reverse();
    panel.innerHTML =
      "<h3>" +
      events.length +
      " events through this step</h3>" +
      events.map((e) => eventCard(e, false)).join("");
  } else {
    if (!origin) {
      panel.innerHTML = "<p>No layer in this reservoir.</p>";
      return;
    }
    const chain = run.trace(origin);
    panel.innerHTML =
      "<h3>Provenance · #" +
      origin +
      "</h3><p>Newest to oldest. Select a record to locate its destination at the displayed step.</p>" +
      chain.map((e) => eventCard(e, true)).join("");
    const root = chain.at(-1)?.parent ?? origin;
    if (root)
      panel.innerHTML +=
        '<div class="item">Initial layer #' +
        root +
        "<small>0 Myr</small></div>";
  }
}
function eventCard(e: Movement, trace: boolean) {
  const route =
    e.process === "relocation"
      ? "Cell " + e.target_cell
      : e.source + " #" + e.from + " → " + e.destination + " #" + e.to;
  return (
    '<button class="item" ' +
    (trace ? 'data-locate="' + e.to + '"' : 'data-origin="' + e.id + '"') +
    '><div class="row"><b>' +
    e.process +
    "</b><span>" +
    pretty(e.time_myr) +
    " Myr</span></div><small>" +
    route +
    "</small><small>#" +
    e.id +
    " · " +
    (e.parent ? pretty(sum(e.kg)) + " kg" : pretty(e.speed_cm_yr) + " cm/yr") +
    "</small></button>"
  );
}
function paint() {
  const end = run.data.configuration.steps;
  if (step < end && o.field === "magnetic") o.field = "thickness";
  layers = values(run, frame, step, o);
  map.colors = layers.colors;
  map.request();
  if (viewMode === "lowpoly3d" && run.data.mesh) {
    const reqDetail: 0 | 1 = planetDetail ? 1 : 0;
    if (
      !planetMesh ||
      planetMeshFixed !== fixed ||
      planetMeshDetail !== reqDetail
    ) {
      planetMesh = buildPlanetLowPoly(run, reqDetail);
      planetMeshFixed = fixed;
      planetMeshDetail = reqDetail;
      planetView.setMesh(planetMesh);
    }
    const oceanStyled = [
      "elevation",
      "thickness",
      "biome",
      "temperature",
      "precipitation",
      "ocean_current",
      "civ",
    ].includes(o.field);
    let sunDeclDeg = 14;
    let cityCells: number[] = [];
    if (fixed && run.data.eras) {
      const eras = run.eras();
      cityCells = eras.settlements.map((s) => s.cell);
      if (
        o.seasonMonth != null &&
        o.seasonMonth >= 0 &&
        o.seasonMonth < eras.finalYear.length
      ) {
        sunDeclDeg = eras.finalYear[o.seasonMonth].solarDeclinationDeg;
      } else {
        sunDeclDeg = eras.planet.obliquityDeg * 0.6;
      }
    }
    planetView.setAppearance(
      layers.colors,
      planetExag,
      planetOcean,
      oceanStyled,
      id,
      {
        dayNight: planetDayNight,
        showAxis: planetAxis,
        sunDeclinationDeg: sunDeclDeg,
        cityCells,
      },
    );
  }
  for (const b of $("fields").querySelectorAll("button")) {
    const fieldName = b.dataset.field!;
    const surfaceOnly = surfaceFields.includes(fieldName);
    const erasOnly = erasOnlyFields.includes(fieldName);
    b.setAttribute("aria-pressed", String(fieldName === o.field));
    b.disabled =
      (fieldName === "magnetic" && step !== end) ||
      (surfaceOnly && (!fixed || !run.data.surface)) ||
      (erasOnly && !run.data.eras) ||
      (fixed && ["activity", "rate", "magnetic"].includes(fieldName));
    if (fieldName === "magnetic")
      b.title = "Available on the final snapshot only";
    else if (erasOnly && !run.data.eras)
      b.title = "Run DeriviaSim with --eras to enable this layer";
    else if (surfaceOnly) b.title = "Enable Remap to fixed cells";
  }
  const suffix =
    o.field === "chemistry"
      ? run.data.element_order[o.element] + " · " + o.stack
      : ["layers", "inventory"].includes(o.field)
        ? o.stack
        : o.field === "activity"
          ? o.process || "All processes"
          : "";
  set("title", labels[o.field]);
  set(
    "subtitle",
    [
      suffix,
      step === end ? "Final snapshot" : "Reconstructed",
      number(frame.length) + (fixed ? " fixed cells" : " moving parcels"),
    ]
      .filter(Boolean)
      .join(" · "),
  );
  const { min, max, unit, palette, missing } = layers;
  $("legend").innerHTML =
    o.field === "plate"
      ? new Set(frame.map((p) => p.plate)).size + " plates · categorical"
      : o.field === "biome"
        ? "12 Whittaker & marine biomes · categorical"
        : o.field === "civ"
          ? "Polities & settlements · pre-1930s frontier"
          : o.field === "exploration"
            ? "Unknown · Rumored · Surveyed · Detailed"
            : missing === frame.length
              ? "No measured values in this reservoir"
              : pretty(min) +
                '<span class="ramp" style="background:linear-gradient(90deg,' +
                palette.join(",") +
                ')"></span>' +
                pretty(max) +
                " " +
                unit +
                (missing ? " · " + number(missing) + " unavailable" : "");
  inspect();
}
function at(i: number, reuse = false) {
  const end = run.data.configuration.steps;
  step = Math.max(0, Math.min(i, end));
  const toggle = input("remap");
  toggle.disabled = step !== end || !run.data.mesh?.overlaps;
  if (toggle.disabled) toggle.checked = false;
  const keepPoint =
    !reuse && fixed !== toggle.checked ? map.sites[id] : undefined;
  fixed = toggle.checked;
  set("inspector", fixed ? "Cell inspector" : "Parcel inspector");
  select("process").disabled = fixed;
  document.querySelector<HTMLButtonElement>('[data-tab="local"]')!.disabled =
    !fixed;
  document.querySelector<HTMLButtonElement>('[data-tab="terrain"]')!.disabled =
    !fixed;
  document.querySelector<HTMLButtonElement>('[data-tab="eras"]')!.disabled =
    !fixed || !run.data.eras;
  document.querySelector<HTMLButtonElement>('[data-tab="events"]')!.disabled =
    fixed;
  if (fixed && ["activity", "rate", "magnetic"].includes(o.field))
    o.field = "thickness";
  if ((!fixed || !run.data.surface) && surfaceFields.includes(o.field))
    o.field = "thickness";
  if (!run.data.eras && erasOnlyFields.includes(o.field)) o.field = "thickness";
  input("vectors").disabled = !fixed || !run.data.surface;
  input("roads").disabled = !fixed || !run.data.eras;
  $("seasonBar").hidden = !fixed || !run.data.eras;
  if (!fixed) {
    stopSeason();
    o.seasonMonth = -1;
    input("seasonToggle").checked = false;
    button("seasonPlay").disabled = true;
    input("seasonMonth").disabled = true;
    set("seasonClock", "Annual mean");
    input("vectors").checked = map.showVectors = false;
    map.vectors = undefined;
    input("roads").checked = map.showRoads = false;
    map.roads = undefined;
    map.cities = undefined;
  } else if (run.data.surface) {
    if (run.data.eras) {
      const eras = run.eras();
      map.roads = eras.roads;
      map.cities = eras.settlements.map((s) => ({
        site: s.site,
        tier: s.tier,
      }));
    } else {
      map.roads = undefined;
      map.cities = undefined;
      input("roads").checked = map.showRoads = false;
    }
    updateVectorsForSeason();
  }
  if (fixed && tab === "events") tab = "strata";
  if (
    (!fixed && (tab === "local" || tab === "terrain" || tab === "eras")) ||
    (tab === "eras" && !run.data.eras)
  )
    tab = "strata";
  frame = fixed ? run.fixedFrame() : run.frame(step);
  if (!reuse) map.setFrame(frame);
  if (keepPoint && map.mesh) {
    id = map.selected = map.mesh.find(...keepPoint);
    subcell = 0;
  }
  if (tab === "trace") tab = "strata";
  input("step").value = String(step);
  button("prev").disabled = step === 0;
  button("next").disabled = step === end;
  set(
    "clock",
    pretty(step * run.data.configuration.step_myr) +
      " Myr · " +
      step +
      " / " +
      end,
  );
  set("eventCount", number(run.byStep[step].length) + " events this step");
  $("bars")
    .querySelectorAll("i")
    .forEach((b, n) => b.classList.toggle("on", n === step));
  paint();
}
function stopSeason() {
  clearInterval(seasonTimer);
  seasonTimer = 0;
  set("seasonPlay", "Play Year");
}
function updateVectorsForSeason() {
  if (!fixed || !run?.data.surface) return;
  const surf = run.surface();
  const eras = run.data.eras ? run.eras() : undefined;
  const sm =
    eras &&
    o.seasonMonth != null &&
    o.seasonMonth >= 0 &&
    o.seasonMonth < eras.finalYear.length
      ? eras.finalYear[o.seasonMonth]
      : undefined;
  if (sm) {
    set(
      "seasonClock",
      `${MONTH_NAMES[sm.monthOfYear]} · δ ${sm.solarDeclinationDeg >= 0 ? "+" : ""}${sm.solarDeclinationDeg.toFixed(1)}° · Tide ${sm.tidalFactor.toFixed(2)}×`,
    );
  } else {
    set("seasonClock", "Annual mean");
  }
  map.vectors = surf.cells.map((cell, cellIdx) => {
    const isOcean = cell.waterDepthMeters > 0;
    const center = run.data.mesh!.centers[cellIdx];
    let v: [number, number, number];
    if (sm && isOcean && sm.oceanEastMS && sm.oceanNorthMS) {
      const f = localFrame(center);
      const e = sm.oceanEastMS[cellIdx] ?? 0;
      const nn = sm.oceanNorthMS[cellIdx] ?? 0;
      v = [
        f.east[0] * e + f.north[0] * nn,
        f.east[1] * e + f.north[1] * nn,
        f.east[2] * e + f.north[2] * nn,
      ];
    } else if (sm && !isOcean && sm.windEastMS && sm.windNorthMS) {
      const f = localFrame(center);
      const e = sm.windEastMS[cellIdx] ?? 0;
      const nn = sm.windNorthMS[cellIdx] ?? 0;
      v = [
        f.east[0] * e + f.north[0] * nn,
        f.east[1] * e + f.north[1] * nn,
        f.east[2] * e + f.north[2] * nn,
      ];
    } else {
      const rawV = isOcean ? cell.oceanCurrentMS : cell.surfaceWindMS;
      const scale = sm
        ? isOcean
          ? sm.oceanCurrentScale[cellIdx]
          : sm.windScale[cellIdx]
        : 1;
      v = [rawV[0] * scale, rawV[1] * scale, rawV[2] * scale];
    }
    const spd = Math.hypot(...v);
    const arc =
      spd > 0 ? 0.048 * Math.min(1.5, spd / (isOcean ? 0.35 : 10)) : 0;
    const tipRaw =
      spd > 0
        ? ([
            center[0] + (arc * v[0]) / spd,
            center[1] + (arc * v[1]) / spd,
            center[2] + (arc * v[2]) / spd,
          ] as [number, number, number])
        : center;
    const norm = Math.hypot(...tipRaw) || 1;
    return {
      site: coordinates(center),
      tip: coordinates([tipRaw[0] / norm, tipRaw[1] / norm, tipRaw[2] / norm]),
      isOcean,
    };
  });
}
function stop() {
  stopSeason();
  clearInterval(timer);
  timer = 0;
  set("play", "Play");
}
function view(mode: "globe" | "flat" | "lowpoly3d") {
  viewMode = mode;
  map.flat = mode === "flat";
  for (const name of ["globe", "flat", "lowpoly3d"] as const)
    button(name).setAttribute("aria-pressed", String(name === mode));
  const is3d = mode === "lowpoly3d";
  $("d3canvas").hidden = is3d;
  $("planet3d").hidden = !is3d;
  $("planetBar").hidden = !is3d;
  button("plus").disabled = button("minus").disabled = mode === "flat";
  if (is3d && run?.data.mesh?.overlaps && !fixed && !input("remap").disabled) {
    input("remap").checked = true;
    at(step);
    return;
  }
  if (is3d) paint();
  else map.request();
}
function load(data: unknown) {
  stop();
  const next = new Run(data as import("./model.ts").Snapshot);
  planetMesh = undefined;
  planetMeshFixed = undefined;
  planetMeshDetail = undefined;
  map.setFrame(next.data.parcels);
  input("remap").checked = false;
  run = next;
  const geometry = run.data.mesh;
  button("lowpoly3d").disabled = !geometry;
  if (!geometry && viewMode === "lowpoly3d") view("globe");
  map.reference = geometry
    ? {
        type: "MultiLineString",
        coordinates: geometry.edges.map(([, , a, b]) => [
          coordinates(a),
          coordinates(b),
        ]),
      }
    : undefined;
  input("reference").disabled = !geometry;
  input("reference").checked = map.showReference = false;
  input("vectors").disabled = !geometry?.overlaps;
  input("vectors").checked = map.showVectors = false;
  map.vectors = undefined;
  input("roads").disabled = !geometry?.overlaps;
  input("roads").checked = map.showRoads = false;
  map.roads = undefined;
  map.cities = undefined;
  document.querySelector(".badge")!.textContent = geometry
    ? "ICO L" + run.data.configuration.mesh_level
    : "V2";
  const { steps, seed, step_myr } = run.data.configuration;
  const names = run.data.element_order;
  options("element", names);
  o.element = Math.max(0, names.indexOf("Cu"));
  select("element").selectedIndex = o.element;
  options("process", ["", ...new Set(run.data.events.map((e) => e.process))]);
  o.process = "";
  o.stack = "crust";
  o.field = "thickness";
  o.civHistoryIndex = -1;
  tab = "strata";
  select("stack").value = o.stack;
  input("step").max = String(steps);
  input("parcel").max = String(run.data.parcels.length - 1);
  const peak = run.byStep.reduce((v, list) => Math.max(list.length, v), 1);
  $("bars").innerHTML = run.byStep
    .map(
      (list) =>
        '<i style="width:' +
        Math.min(5, 70 / (steps + 1)) +
        "%;height:" +
        Math.max(4, (100 * list.length) / peak) +
        '%"></i>',
    )
    .join("");
  set("end", pretty(steps * step_myr) + " Myr");
  set(
    "meta",
    "SEED " + seed + "  /  " + number(run.data.events.length) + " EVENTS",
  );
  $("welcome").hidden = true;
  document.querySelector("main")!.hidden = false;
  button("details").disabled = false;
  button("play").disabled = !steps;
  frame = run.data.parcels;
  const candidate = frame.findIndex(
    (p) => p.crust.some((l) => l.time_myr > 0) && Math.abs(p.normal[2]) < 0.4,
  );
  id = map.selected = Math.max(0, candidate);
  subcell = 0;
  evolveLocal = false;
  map.zoom = 1;
  map.focus(id);
  at(steps, true);
}
async function openFile(file?: File) {
  if (!file) return;
  stop();
  $("status").hidden = false;
  set("status", "Reading " + file.name + "…");
  try {
    load(JSON.parse(await file.text()));
    $("status").hidden = true;
  } catch (error) {
    set("status", error instanceof Error ? error.message : "Cannot open file.");
  }
  input("file").value = "";
}
$("status").onclick = () => {
  $("status").hidden = true;
};
options("stack", [...stacks]);
for (const [key, label] of Object.entries(labels)) {
  const b = document.createElement("button");
  b.dataset.field = key;
  b.textContent = label;
  b.onclick = () => {
    o.field = key as Field;
    paint();
  };
  $("fields").append(b);
}
select("element").onchange = () => {
  o.element = select("element").selectedIndex;
  o.field = "chemistry";
  paint();
};
select("stack").onchange = () => {
  o.stack = select("stack").value as Stack;
  tab = "strata";
  if (!["chemistry", "inventory", "layers"].includes(o.field))
    o.field = "inventory";
  paint();
};
select("process").onchange = () => {
  o.process = select("process").value;
  tab = "events";
  o.field = "activity";
  paint();
};
$("grid").onchange = () => {
  map.grid = input("grid").checked;
  map.request();
};
$("remap").onchange = () => {
  stop();
  at(step);
};
$("reference").onchange = () => {
  map.showReference = input("reference").checked;
  map.request();
};
$("edges").onchange = () => {
  map.edges = input("edges").checked;
  map.request();
};
$("vectors").onchange = () => {
  map.showVectors = input("vectors").checked;
  map.request();
};
$("roads").onchange = () => {
  map.showRoads = input("roads").checked;
  map.request();
};
$("globe").onclick = () => view("globe");
$("flat").onclick = () => view("flat");
$("lowpoly3d").onclick = () => view("lowpoly3d");
$("plus").onclick = () =>
  viewMode === "lowpoly3d" ? planetView.magnify(1.3) : map.magnify(1.3);
$("minus").onclick = () =>
  viewMode === "lowpoly3d" ? planetView.magnify(1 / 1.3) : map.magnify(1 / 1.3);
$("focus").onclick = () =>
  viewMode === "lowpoly3d" ? planetView.focus(id) : map.focus(id);
input("planetExag").oninput = () => {
  planetExag = +input("planetExag").value;
  set("planetExagVal", planetExag + "×");
  paint();
};
$("planetOcean").onchange = () => {
  planetOcean = input("planetOcean").checked;
  paint();
};
$("planetDetail").onchange = () => {
  planetDetail = input("planetDetail").checked;
  paint();
};
$("planetDayNight").onchange = () => {
  planetDayNight = input("planetDayNight").checked;
  paint();
};
$("planetAxis").onchange = () => {
  planetAxis = input("planetAxis").checked;
  paint();
};
$("exportPlanetObj").onclick = () => {
  if (!run.data.mesh) return;
  const mesh = planetMesh ?? buildPlanetLowPoly(run, planetDetail ? 1 : 0);
  const blob = new Blob(
    [exportPlanetLowPolyOBJ(mesh, planetExag, planetOcean)],
    { type: "text/plain" },
  );
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = "derivia-planet-lowpoly.obj";
  a.click();
  URL.revokeObjectURL(url);
};
$("prev").onclick = () => {
  stop();
  at(step - 1);
};
$("next").onclick = () => {
  stop();
  at(step + 1);
};
input("step").oninput = () => {
  stop();
  at(+input("step").value);
};
$("play").onclick = () => {
  if (timer) {
    stop();
    return;
  }
  if (step === run.data.configuration.steps) at(0);
  set("play", "Pause");
  timer = window.setInterval(() => {
    at(step + 1);
    if (step === run.data.configuration.steps) stop();
  }, 800);
};
const applySeasonChange = () => {
  updateVectorsForSeason();
  paint();
};
$("seasonToggle").onchange = () => {
  const on = input("seasonToggle").checked;
  button("seasonPlay").disabled = !on;
  input("seasonMonth").disabled = !on;
  if (!on) stopSeason();
  o.seasonMonth = on ? +input("seasonMonth").value : -1;
  applySeasonChange();
};
input("seasonMonth").oninput = () => {
  if (!input("seasonToggle").checked) return;
  o.seasonMonth = +input("seasonMonth").value;
  applySeasonChange();
};
$("seasonPlay").onclick = () => {
  if (!input("seasonToggle").checked) return;
  if (seasonTimer) {
    stopSeason();
    return;
  }
  set("seasonPlay", "Pause Year");
  seasonTimer = window.setInterval(() => {
    const nextM = ((o.seasonMonth ?? 0) + 1) % 12;
    o.seasonMonth = nextM;
    input("seasonMonth").value = String(nextM);
    applySeasonChange();
  }, 450);
};
$("tabs").onclick = (e) => {
  const t = (e.target as HTMLElement).dataset.tab;
  if (!t) return;
  tab = t;
  if (t === "trace") origin = frame[id][o.stack].at(-1)?.origin ?? 0;
  inspect();
};
$("panel").onclick = (e) => {
  const poly = (e.target as Element).closest<SVGElement>("[data-subcell]");
  if (poly) {
    subcell = +poly.dataset.subcell!;
    inspect();
    return;
  }
  const b = (e.target as HTMLElement).closest("button");
  if (!b) return;
  if (b.dataset.origin) {
    tab = "trace";
    origin = +b.dataset.origin;
    inspect();
  } else if (b.dataset.locateCell) {
    id = map.selected = +b.dataset.locateCell;
    subcell = 0;
    map.focus(id);
    inspect();
  } else if (b.dataset.locate) {
    if (fixed) {
      input("remap").checked = false;
      at(step);
    }
    id = map.selected = +b.dataset.locate;
    subcell = 0;
    map.focus(id);
    inspect();
  }
};
$("search").onsubmit = (e) => {
  e.preventDefault();
  pick(+input("parcel").value);
};
$("details").onclick = () => {
  const rows = Object.values(run.data.elements);
  const symbol = run.data.element_order[o.element],
    entry = run.data.elements[symbol];
  const residual = Math.max(
    ...rows.map(
      (e) => Math.abs(e.initial_kg - e.final_kg) / Math.max(e.initial_kg, 1),
    ),
  );
  const surfStats = run.data.surface
    ? (() => {
        const s = run.surface();
        const e = run.data.eras ? run.eras() : undefined;
        return (
          "<h3>Planetary surface</h3>" +
          stats({
            "Sea level": pretty(s.seaLevelMeters) + " m",
            "Land fraction": pretty(s.landFraction * 100) + "%",
            "Bimodal sep.": pretty(s.bimodalSeparationMeters) + " m",
            "Mean precip": pretty(s.meanPrecipitationMetersYr) + " m/yr",
            "Ocean volume": pretty(s.oceanVolumeM3) + " m³",
            "Land ice volume": pretty(s.iceVolumeM3) + " m³",
          }) +
          (e
            ? "<h3>Multi-Era &amp; Equilibrium</h3>" +
              stats({
                "Data source": "C++ Engine",
                "Biomes active": String(e.distinctBiomes),
                Polities: String(e.factions.length),
                Settlements:
                  String(e.settlements.length) +
                  " (" +
                  pretty(e.settledLandFraction * 100) +
                  "% land)",
                "Roads & links": String(e.roads.length),
                "10-yr equilibrium": e.isBoundedStable
                  ? "Bounded stable"
                  : "Drifting",
                "Year 9–10 drift": pretty(e.maxYearDriftC) + " °C",
                "Econ supply/demand": pretty(e.meanEconBalance),
                ...(e.chunkStore
                  ? {
                      "Chunk database":
                        e.chunkStore.chunkCount +
                        " chunks · " +
                        number(e.chunkStore.totalBytes) +
                        " B",
                    }
                  : {}),
              })
            : "")
        );
      })()
    : "";
  $("diagnostics").innerHTML =
    stats({
      Events: number(run.data.events.length),
      Elements: String(rows.length),
      "Partial coverage": String(
        rows.filter((e) => e.coverage < 1 - 1e-10).length,
      ),
      "Reported drift": pretty(residual),
    }) +
    surfStats +
    "<h3>" +
    symbol +
    " · Global ledger</h3>" +
    stats({
      "Initial inventory": pretty(entry.initial_kg) + " kg",
      "Final inventory": pretty(entry.final_kg) + " kg",
      "Source coverage": pretty(entry.coverage * 100) + "%",
      "Net change": pretty(entry.final_kg - entry.initial_kg) + " kg",
    }) +
    "<h3>Effective configuration</h3><pre></pre>";
  document.querySelector("pre")!.textContent = JSON.stringify(
    run.data.configuration,
    null,
    2,
  );
  document.querySelector("dialog")!.showModal();
};
$("close").onclick = () => document.querySelector("dialog")!.close();
input("file").onchange = () => openFile(input("file").files?.[0]);
document.ondragover = (e) => e.preventDefault();
document.ondrop = (e) => {
  e.preventDefault();
  openFile(e.dataTransfer?.files[0]);
};
const embedded = JSON.parse($("embedded").textContent!);
if (embedded) load(embedded);
