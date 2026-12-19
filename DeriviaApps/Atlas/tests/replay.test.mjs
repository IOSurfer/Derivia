import { after, test } from "node:test";
import { strict as assert } from "node:assert";
import { execFileSync } from "node:child_process";
import {
  mkdtempSync,
  readFileSync,
  writeFileSync,
  rmSync,
  mkdirSync,
} from "node:fs";
import { resolve, join } from "node:path";
import { geoArea } from "d3-geo";
import { geoVoronoi } from "d3-geo-voronoi";
import {
  Run,
  buildLowPolyTerrain,
  buildPlanetLowPoly,
  buildSubsurfacePreview,
  evolveLocalLandscape,
  exportLowPolyOBJ,
  exportPlanetLowPolyOBJ,
  exportSubsurfaceOBJ,
  sampleDrillCore,
  stacks,
  coordinates,
} from "../src/model.ts";
import { composition, values } from "../src/fields.ts";
const root = resolve("../..");
const exe =
  process.env.DERIVIA_SIM ||
  resolve(
    root,
    "build/world/Geoscience/DeriviaSim" +
      (process.platform === "win32" ? ".exe" : ""),
  );
const workspace = join(root, "Workspace");
mkdirSync(workspace, { recursive: true });
const temp = mkdtempSync(join(workspace, "atlas-test-"));
after(() => rmSync(temp, { recursive: true, force: true }));
function generate(steps, extraArgs = []) {
  const patch = join(temp, "options.json"),
    output = join(temp, "snapshot.json");
  writeFileSync(
    patch,
    JSON.stringify({
      steps,
      mesh_level: 2,
      processes: { diffusion_km2_myr: 12 },
      plate_speed_cm_yr: 24,
      plate_count: 6,
      log_level: "quiet",
    }),
  );
  execFileSync(
    exe,
    [
      "--config",
      "Data/example.json",
      "--override",
      patch,
      "--output",
      output,
      ...extraArgs,
    ],
    { cwd: root },
  );
  return JSON.parse(readFileSync(output));
}
test("Reconstructed history matches independent stops in the C++ engine", () => {
  const data = generate(6),
    run = new Run(data);
  assert.ok(data.events.some((e) => e.process === "relocation"));
  assert.ok(data.events.some((e) => e.process === "diffusion"));
  const polygons = geoVoronoi(data.mesh.centers.map(coordinates)).polygons()
    .features;
  polygons.forEach((polygon, i) =>
    assert.ok(Math.abs(geoArea(polygon) - data.mesh.solid_angles[i]) < 1e-12),
  );
  const remapped = run.fixedFrame();
  const sourceAreas = new Float64Array(data.parcels.length);
  for (const row of data.mesh.overlaps)
    for (const [j, a] of row) sourceAreas[j] += a;
  const moving = geoVoronoi(
    data.parcels.map((p) => coordinates(p.normal)),
  ).polygons().features;
  moving.forEach((f, i) =>
    assert.ok(Math.abs(geoArea(f) - sourceAreas[i]) < 1e-11),
  );
  for (const key of stacks) {
    const totals = (frame, i) =>
      frame.reduce(
        (s, p) => s + p[key].reduce((m, l) => m + run.amount(l, i), 0),
        0,
      );
    data.element_order.forEach((name, i) => {
      const before = totals(data.parcels, i);
      assert.ok(
        Math.abs(totals(remapped, i) - before) <= 1e-10 * Math.max(1, before),
        name,
      );
    });
  }
  const badWeight = structuredClone(data);
  badWeight.mesh.overlaps[0][0][2] *= 0.5;
  assert.throws(() => new Run(badWeight));
  const badMesh = structuredClone(data);
  badMesh.mesh.edges[0] = badMesh.mesh.edges[1];
  assert.throws(() => new Run(badMesh));
  assert.ok(data.events.some((e) => e.elements_kg));
  for (const step of [0, 1, 3, 5]) {
    const frame = run.frame(step),
      reference = generate(step);
    for (const [i, parcel] of frame.entries()) {
      const expected = reference.parcels[i];
      assert.ok(
        parcel.normal.every((x, k) => Math.abs(x - expected.normal[k]) < 1e-12),
      );
      for (const stack of stacks) {
        const layers = parcel[stack];
        assert.deepEqual(
          layers.map((l) => l.origin),
          expected[stack].map((l) => l.origin),
        );
        layers.forEach((l, k) => {
          const actual = expected[stack][k];
          assert.equal(l.time_myr, actual.time_myr);
          for (let j = 0; j < data.element_order.length; j++) {
            const kg = run.amount(actual, j);
            assert.ok(Math.abs(run.amount(l, j) - kg) < 1e-9 * Math.max(1, kg));
          }
        });
      }
    }
  }
  const au = data.element_order.indexOf("Au");
  assert.ok(Number.isNaN(composition(run, run.frame(0)[0].mantle, au).ppm));
  const event = data.events.find((e) => run.trace(e.id).length > 1);
  assert.equal(run.trace(event.id)[1].id, event.parent);
  const field = values(run, run.frame(0), 0, {
    stack: "crust",
    field: "magnetic",
    element: 0,
    process: "",
  });
  assert.equal(field.missing, data.parcels.length);
  assert.throws(() => run.frame(7));
  assert.throws(() => new Run({ ...data, format: "derivia.crust.v1" }));
  const broken = structuredClone(data);
  broken.events[0].parent = broken.events[0].id;
  assert.throws(() => new Run(broken));
});

test("Local cell subdivision in Atlas conserves areas, stratigraphy and element budgets", () => {
  const data = generate(6),
    run = new Run(data);
  const subTotals = new Map(
    stacks.map((k) => [k, new Float64Array(data.element_order.length)]),
  );
  let foundBoundary = false;

  for (let cell = 0; cell < data.parcels.length; cell++) {
    const one = run.subdivideCell(cell, 1);
    assert.equal(one.subcells.length, 1);
    assert.ok(Math.abs(one.subcells[0].areaM2 / run.areas[cell] - 1) < 1e-10);

    const local = run.subdivideCell(cell, 4);
    assert.ok(local.subcells.length >= 4);
    let area = 0;
    for (const s of local.subcells) {
      area += s.areaM2;
      foundBoundary ||= s.plateBoundary;
      assert.ok(s.polygonKm.length >= 3);
      assert.ok(s.surfaceKm >= local.minSurfaceKm - 1e-9);
      assert.ok(s.surfaceKm <= local.maxSurfaceKm + 1e-9);
      if (s.strata.length > 0) {
        let depth = 0;
        for (let k = s.strata.length - 1; k >= 0; k--) {
          const st = s.strata[k];
          assert.ok(Math.abs(st.topDepthKm - depth) < 1e-10);
          depth += st.thicknessKm;
          assert.ok(Math.abs(st.bottomDepthKm - depth) < 1e-10);
        }
        assert.ok(Math.abs(depth - s.thicknessKm) < 1e-10);
      }
      for (const key of stacks) {
        const totals = subTotals.get(key);
        for (const l of s.parcel[key])
          for (let j = 0; j < data.element_order.length; j++)
            totals[j] += run.amount(l, j);
      }
    }
    assert.ok(Math.abs(area / run.areas[cell] - 1) < 1e-9);
  }
  assert.ok(foundBoundary);
  for (const key of stacks) {
    const actual = subTotals.get(key);
    data.element_order.forEach((name, i) => {
      const expected = data.parcels.reduce(
        (s, p) => s + p[key].reduce((m, l) => m + run.amount(l, i), 0),
        0,
      );
      assert.ok(
        Math.abs(actual[i] - expected) <= 1e-10 * Math.max(1, expected),
        `${key}:${name}`,
      );
    });
  }
  assert.throws(() => run.subdivideCell(-1, 4));
  assert.throws(() => run.subdivideCell(0, 0));
});

test("Local landscape evolution in Atlas conserves strata channels and element totals", () => {
  const data = generate(6),
    run = new Run(data);
  let targetCell = 0;
  for (let cell = 0; cell < data.parcels.length; cell++) {
    const local = run.subdivideCell(cell, 4);
    if (new Set(local.subcells.map((s) => s.dominantPlate)).size > 1) {
      targetCell = cell;
      break;
    }
  }
  const initial = run.subdivideCell(targetCell, 4);
  const expectedElems = new Float64Array(data.element_order.length);
  for (const s of initial.subcells)
    for (const st of s.strata)
      for (let j = 0; j < data.element_order.length; j++)
        expectedElems[j] += run.amount(st.layer, j);

  const evolved = evolveLocalLandscape(initial, {
    steps: 16,
    dtMyr: 0.05,
    diffusivityKm2Myr: 0.25,
    streamPowerMyr: 0.35,
    upliftMetersMyr: 200,
  });
  assert.ok(evolved.totalTransportedKg > 0);
  const actualElems = new Float64Array(data.element_order.length);
  for (const s of evolved.chunk.subcells) {
    let depth = 0;
    for (let k = s.strata.length - 1; k >= 0; k--) {
      const st = s.strata[k];
      assert.ok(Math.abs(st.topDepthKm - depth) < 1e-10);
      depth += st.thicknessKm;
      assert.ok(Math.abs(st.bottomDepthKm - depth) < 1e-10);
      if (st.layer.time_myr > 0)
        assert.ok(run.trace(st.layer.origin).length >= 1);
      for (let j = 0; j < data.element_order.length; j++)
        actualElems[j] += run.amount(st.layer, j);
    }
    assert.ok(Math.abs(depth - s.thicknessKm) < 1e-10);
  }
  data.element_order.forEach((name, j) => {
    assert.ok(
      Math.abs(actualElems[j] - expectedElems[j]) <=
        1e-10 * Math.max(1, expectedElems[j]),
      name,
    );
  });
});

test("Planetary surface computes water balance, bimodal hypsometry and acyclic Priority-Flood in Atlas", () => {
  const data = generate(6),
    run = new Run(data);
  const surf = run.surface();
  const radiusM = data.configuration.radius_km * 1000;
  const totalArea = 4 * Math.PI * radiusM * radiusM;
  const waterEquiv = surf.oceanVolumeM3 + (surf.iceVolumeM3 * 917) / 1030;
  const targetWater = 2686 * totalArea;
  assert.ok(Math.abs(waterEquiv - targetWater) <= 1e-9 * targetWater);
  assert.ok(surf.landFraction > 0.1 && surf.landFraction < 0.9);
  assert.ok(surf.bimodalSeparationMeters > 2000);

  let expectedDischarge = 0,
    oceanInflow = 0,
    omegaWeighted = 0,
    omegaScale = 0,
    maxPsi = 0,
    warmAnomaly = 0,
    coldAnomaly = 0;
  surf.cells.forEach((cell, i) => {
    omegaWeighted += run.areas[i] * cell.verticalWindMS;
    omegaScale += 0.02 * run.areas[i];
    assert.ok(cell.filledElevationMeters >= cell.elevationMeters - 1e-12);
    assert.ok(cell.lakeDepthMeters >= 0);
    assert.ok(
      Math.abs(
        cell.temperatureAnomalyC - (cell.temperatureC - cell.radiativeTempC),
      ) < 1e-12,
    );
    if (cell.waterDepthMeters > 0) {
      assert.equal(cell.downstreamCell, -1);
      oceanInflow += cell.dischargeM3S;
      maxPsi = Math.max(maxPsi, Math.abs(cell.oceanStreamfunction));
      warmAnomaly = Math.max(warmAnomaly, cell.temperatureAnomalyC);
      coldAnomaly = Math.min(coldAnomaly, cell.temperatureAnomalyC);
    } else {
      assert.equal(cell.oceanStreamfunction, 0);
      assert.equal(Math.hypot(...cell.oceanCurrentMS), 0);
      expectedDischarge +=
        (run.areas[i] * cell.precipitationMetersYr) / 31557600;
      let cur = i,
        hops = 0;
      while (
        cur >= 0 &&
        surf.cells[cur].waterDepthMeters === 0 &&
        hops < surf.cells.length
      ) {
        cur = surf.cells[cur].downstreamCell;
        hops++;
      }
      assert.ok(hops < surf.cells.length && cur >= 0);
      assert.ok(surf.cells[cur].waterDepthMeters > 0);
    }
  });
  assert.ok(Math.abs(omegaWeighted) <= 1e-11 * omegaScale);
  assert.ok(maxPsi > 1);
  assert.ok(warmAnomaly > 0.2 && coldAnomaly < -0.2);
  assert.ok(
    Math.abs(oceanInflow - expectedDischarge) <=
      1e-9 * Math.max(1, expectedDischarge),
  );

  const subWithStrata = run
    .subdivideCell(0, 4)
    .subcells.find((s) => s.strata.length > 0);
  assert.ok(subWithStrata);
  const core = sampleDrillCore(subWithStrata, surf.cells[0].temperatureC, run);
  assert.equal(core.length, subWithStrata.strata.length);
  for (let k = 0; k < core.length; k++) {
    assert.ok(core[k].rockName.length > 0);
    assert.ok(core[k].minerals.length > 0);
    if (k > 0) {
      assert.ok(core[k].pressureGPa > core[k - 1].pressureGPa);
      assert.ok(core[k].temperatureC >= core[k - 1].temperatureC);
    }
  }

  const terrain = buildLowPolyTerrain(run, 0, 10, false, 3);
  assert.equal(terrain.vertices.length, 11 * 11);
  assert.equal(terrain.triangles.length, 10 * 10 * 2);
  for (const tri of terrain.triangles) assert.ok(tri.normal[2] > 0);
  const obj = exportLowPolyOBJ(terrain);
  assert.ok(
    obj.includes("\nv ") && obj.includes("\nvn ") && obj.includes("\nf "),
  );

  const planetMesh = buildPlanetLowPoly(run, 0);
  assert.equal(planetMesh.triangles.length, 2 * data.parcels.length - 4);
  const finePlanet = buildPlanetLowPoly(run, 1);
  assert.equal(finePlanet.triangles.length, 4 * (2 * data.parcels.length - 4));
  assert.equal(finePlanet.parentCell.length, finePlanet.centers.length);
  const planetObj = exportPlanetLowPolyOBJ(finePlanet, 18, true);
  assert.ok(planetObj.includes("g land") && planetObj.includes("g ocean"));

  assert.throws(() => run.eras(), /--eras/);

  const subVol = buildSubsurfacePreview(run, 0);
  assert.ok(subVol.caveChamberCount > 0 || subVol.oreBodyCount > 0);
  const subObj = exportSubsurfaceOBJ(subVol);
  assert.ok(
    subObj.includes("g karst_caves") && subObj.includes("g ore_bodies"),
  );
});

test("Atlas hydrates C++ --eras and --store payloads directly", () => {
  const storeDir = join(temp, "store");
  const data = generate(4, [
    "--eras",
    "--store",
    storeDir,
    "--chunk-resolution",
    "2",
    "--chunk-limit",
    "8",
  ]);
  const run = new Run(data);
  const eras = run.eras();
  assert.equal(eras.source, "cpp");
  assert.ok(eras.distinctBiomes >= 3);
  assert.ok(eras.factions.length >= 1);
  assert.equal(eras.diplomacy.length, eras.factions.length);
  assert.equal(eras.equilibriumMonthly.length, 120);
  assert.equal(eras.finalYear.length, 12);
  assert.ok(eras.finalYear[3].solarDeclinationDeg > 10);
  assert.ok(eras.finalYear[9].solarDeclinationDeg < -10);
  assert.ok(eras.eraEvents.length >= 1);
  assert.equal(eras.chunkStore?.chunkCount, 8);
  assert.equal(eras.chunkStore?.resolution, 2);
  assert.ok(eras.civHistory.length >= 1);
  assert.ok(eras.factions[0].scaleId);
  assert.ok(eras.factions[0].detailedCount >= 1);
  assert.equal(
    eras.factions[0].detailedCount +
      eras.factions[0].surveyedCount +
      eras.factions[0].rumoredCount,
    eras.factions[0].exploredCount,
  );
  assert.ok(eras.maxExplorationTier.length === data.mesh.centers.length);
  const surf = run.surface();
  assert.ok(surf.cells.some((c) => Math.hypot(...c.surfaceWindMS) > 0.5));
  assert.ok(
    surf.cells.some(
      (c) => c.waterDepthMeters > 0 && Math.hypot(...c.oceanCurrentMS) > 0.01,
    ),
  );
  const expVals = values(run, run.fixedFrame(), data.configuration.steps, {
    field: "exploration",
    stack: "crust",
    element: 0,
    process: "",
  });
  assert.ok(expVals.min >= 0 && expVals.max <= 3 && expVals.max >= 2);
  assert.ok(eras.finalYear[0].windEastMS?.length === data.mesh.centers.length);
  assert.ok(
    eras.finalYear[0].surfacePressureHPa?.length === data.mesh.centers.length,
  );
  assert.ok(eras.finalYear[0].snowDepthM?.length === data.mesh.centers.length);
  assert.ok(
    eras.finalYear[0].groundwaterM?.length === data.mesh.centers.length,
  );
  assert.ok(eras.finalYear[0].meanLandSoilMoisture != null);

  const pVals = values(run, run.fixedFrame(), data.configuration.steps, {
    field: "pressure",
    stack: "crust",
    element: 0,
    process: "",
    seasonMonth: 0,
  });
  assert.ok(pVals.min > 300 && pVals.max < 1100);
  const gwVals = values(run, run.fixedFrame(), data.configuration.steps, {
    field: "groundwater",
    stack: "crust",
    element: 0,
    process: "",
    seasonMonth: 0,
  });
  assert.ok(gwVals.min >= 0 && gwVals.max > 0);

  const nppVals = values(run, run.fixedFrame(), data.configuration.steps, {
    field: "npp",
    stack: "crust",
    element: 0,
    process: "",
  });
  assert.ok(nppVals.max > 0);
  const wildVals = values(run, run.fixedFrame(), data.configuration.steps, {
    field: "wildness",
    stack: "crust",
    element: 0,
    process: "",
  });
  assert.ok(wildVals.min >= 0 && wildVals.max <= 1);
  const moistJul = values(run, run.fixedFrame(), data.configuration.steps, {
    field: "moisture",
    stack: "crust",
    element: 0,
    process: "",
    seasonMonth: 6,
  });
  assert.ok(moistJul.max <= 1 && moistJul.min >= 0);
});
